/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FTP.C: see ftp.h. A thread for everybody that is connected. Clients differ a lot
in what they send, so it takes "/F/Games", "/F:/Games" and "F:\Games". */

#include "ftp.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef FTP_PC
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef int socklen;
#define NAME_LIMIT 42
#else
#include <lwip/sockets.h>
#include <lwip/tcp.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>
typedef socklen_t socklen;
#define NAME_LIMIT 42

/* (nxdk does not have it) */
static int FlushFileBuffers(HANDLE file)
{
	IO_STATUS_BLOCK status;

	return NT_SUCCESS(NtFlushBuffersFile(file, &status));
}
#endif

/* half a buffer goes to the drive at a time. SECTOR: without the cache in between
the drive only takes whole ones */
enum { PATHS = 260, WORDS = 600, HALF = 128 * 1024, SECTOR = 4096, PATIENCE = 60, IDLE = 15 * 60 };

typedef struct
{
	int used, line, door, data, logged_in, port_mode;
	struct sockaddr_in mine, there, where;
	char user[FTP_WORD];
	char here[PATHS];		/* "/" or "/F/Games", never with a / at the end */
	char from[PATHS];		/* RNFR */
	int have_from;
	uint32_t restart;
	char in[WORDS];
	int in_length, too_long;
	char loose[PATHS];		/* the last small file: the drive may still have it in its own memory */
} person;

static ftp_settings set;
static person people[FTP_PEOPLE];
static volatile int running, sending, getting, closed;
static volatile uint32_t moved;
static char last_file[64];
static volatile int wish;
static char wish_path[PATHS];
static CRITICAL_SECTION lock;

/* ---------- words over the line */

static int ready(int socket_, int seconds, int to_write)
{
	fd_set set_, bad;
	struct timeval time = { seconds, 0 };

	FD_ZERO(&set_);
	FD_ZERO(&bad);
	FD_SET(socket_, &set_);
	FD_SET(socket_, &bad);
	return select(socket_ + 1, to_write ? 0 : &set_, to_write ? &set_ : 0, &bad, &time) > 0;
}

static int send_all(int to, const char *data, int length)
{
	while (length > 0)
	{
		int done = ready(to, PATIENCE, 1) ? send(to, data, length, 0) : -1;

		if (done <= 0)
			return 0;
		data += done;
		length -= done;
	}
	return 1;
}

static int say(person *who, const char *words, ...)
{
	char line[WORDS + PATHS];
	va_list list;
	int length;

	va_start(list, words);
	length = vsnprintf(line, sizeof(line) - 2, words, list);
	va_end(list);
	if (length > (int)sizeof(line) - 3)
		length = sizeof(line) - 3;
	memcpy(line + length, "\r\n", 3);
	return send_all(who->line, line, length + 2);
}

/* what came is really on the drive after this, also when they pull the plug */
static void settle(person *who)
{
	HANDLE file;

	if (!who->loose[0])
		return;
	file = CreateFileA(who->loose, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	who->loose[0] = 0;
	if (file == INVALID_HANDLE_VALUE)
		return;
	FlushFileBuffers(file);
	CloseHandle(file);
}

/* the next line somebody sent, 0 when they are gone. Two of them can come at once */
static int hear(person *who, char *line)
{
	int i;

	for (;;)
	{
		for (i = 0; i < who->in_length; i++)
			if (who->in[i] == '\n')
			{
				int length = i, skip = who->too_long;

				while (length && (who->in[length - 1] == '\r'))
					length--;
				memcpy(line, who->in, length);
				line[length] = 0;
				who->in_length -= i + 1;
				memmove(who->in, who->in + i + 1, who->in_length);
				who->too_long = 0;
				if (!skip)
					return 1;
				if (!say(who, "500 that line is too long"))
					return 0;
				i = -1;
			}
		if (who->in_length == sizeof(who->in))
		{
			who->in_length = 0;
			who->too_long = 1;
		}
		if (who->loose[0] && !ready(who->line, 1, 0))
			settle(who);
		if (!ready(who->line, IDLE, 0))
		{
			say(who, "421 nothing happened for 15 minutes, bye");
			return 0;
		}
		i = recv(who->line, who->in + who->in_length, sizeof(who->in) - who->in_length, 0);
		if (i <= 0)
			return 0;
		who->in_length += i;
	}
}

/* ---------- places: "/F/Games/x" on the line, "F:\Games\x" on the drive */

/* what they sent, from the folder they are in: without . and .. in it */
static int whole_path(const person *who, const char *sent, char *path)
{
	char all[PATHS * 2 + 2];
	int length = 0;
	char *c, *part;

	if (strlen(sent) >= PATHS)
		return 0;
	if (sent[0] == '/' || sent[0] == '\\' || (isalpha((unsigned char)sent[0]) && sent[1] == ':'))
		snprintf(all, sizeof(all), "%s", sent);
	else
		snprintf(all, sizeof(all), "%s/%s", who->here, sent);
	path[0] = 0;
	for (part = all; *part; part = c)
	{
		while (*part == '/' || *part == '\\')
			part++;
		for (c = part; *c && *c != '/' && *c != '\\'; c++)
			;
		if (c == part || (c - part == 1 && part[0] == '.'))
			continue;
		if (c - part == 2 && part[0] == '.' && part[1] == '.')
		{
			while (length && path[--length] != '/')
				;
			path[length] = 0;
			continue;
		}
		/* the drive: "F" or "F:" */
		if (!length && c - part == 2 && part[1] == ':')
			length += snprintf(path, PATHS, "/%c", toupper((unsigned char)part[0]));
		else if (!length && c - part == 1)
			length += snprintf(path, PATHS, "/%c", toupper((unsigned char)part[0]));
		else
		{
			if (length + (c - part) + 2 > PATHS)
				return 0;
			path[length++] = '/';
			memcpy(path + length, part, c - part);
			length += (int)(c - part);
			path[length] = 0;
		}
	}
	if (!length)
		strcpy(path, "/");
	return 1;
}

static int is_root(const char *path) { return !path[1]; }

/* 0 for "/" and for drives that are not there */
static int on_drive(const char *path, char *drive)
{
	char *c;

	if (is_root(path) || (path[2] && path[2] != '/') || !strchr(set.drives, path[1]))
		return 0;
#ifdef FTP_PC
	snprintf(drive, PATHS + 40, "%s\\%s", getenv("FTP_ROOT"), path + 1);
#else
	snprintf(drive, PATHS + 40, "%c:\\%s", path[1], path[2] ? path + 3 : "");
#endif
	for (c = drive; *c; c++)
		if (*c == '/')
			*c = '\\';
	return 1;
}

static uint32_t kind_of(const char *drive)
{
	int length = (int)strlen(drive);

	/* ("F:\" is a folder, whatever the kernel thinks of it) */
	if (length == 3 && drive[1] == ':')
		return FILE_ATTRIBUTE_DIRECTORY;
	return GetFileAttributesA(drive);
}

static int is_folder(const char *drive)
{
	uint32_t kind = kind_of(drive);

	return kind != INVALID_FILE_ATTRIBUTES && (kind & FILE_ATTRIBUTE_DIRECTORY);
}

static int is_file(const char *drive)
{
	uint32_t kind = kind_of(drive);

	return kind != INVALID_FILE_ATTRIBUTES && !(kind & FILE_ATTRIBUTE_DIRECTORY);
}

/* says why, when a thing with this name cannot be made or changed */
static int may_change(person *who, const char *path, int is_new)
{
	const char *name = strrchr(path, '/') + 1, *c;

	if (is_root(path) || !path[2])
	{
		say(who, "553 that is a whole drive");
		return 0;
	}
	if (strchr(set.locked, path[1]))
	{
		say(who, "550 %c: is locked, the settings of pharos open it", path[1]);
		return 0;
	}
	if (!is_new)
		return 1;
	if (strlen(name) > NAME_LIMIT)
	{
		say(who, "553 the xbox takes %d letters in a name, that one has %d", NAME_LIMIT, (int)strlen(name));
		return 0;
	}
	for (c = name; *c; c++)
		if ((unsigned char)*c < 32 || strchr("<>:\"|?*=+;,/\\", *c))
		{
			/* (the kernel only minds these. ; , = + are fine with it) */
			if (strchr("=+;,", *c))
				continue;
			say(who, "553 the xbox does not take \"%c\" in a name", (unsigned char)*c < 32 ? '?' : *c);
			return 0;
		}
	return 1;
}

/* ---------- lists */

static void time_words(const FILETIME *time, int how, char *words, int size)
{
	static const char *const months[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
	SYSTEMTIME t, now;

	if (!FileTimeToSystemTime(time, &t) || t.wMonth < 1 || t.wMonth > 12)
		memset(&t, 0, sizeof(t)), t.wYear = 2001, t.wMonth = 11, t.wDay = 15;
	GetSystemTime(&now);
	if (how == 'M')
		snprintf(words, size, "%04d%02d%02d%02d%02d%02d", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
	/* (the hour, or for old ones the year) */
	else if ((now.wYear * 12 + now.wMonth) - (t.wYear * 12 + t.wMonth) >= 0 && (now.wYear * 12 + now.wMonth) - (t.wYear * 12 + t.wMonth) < 6)
		snprintf(words, size, "%s %2d %02d:%02d", months[t.wMonth - 1], t.wDay, t.wHour, t.wMinute);
	else
		snprintf(words, size, "%s %2d  %04d", months[t.wMonth - 1], t.wDay, t.wYear);
}

/* how: L like ls -l, N only names, M for machines */
static int entry(char *line, int size, int how, const WIN32_FIND_DATAA *found, int locked)
{
	int folder = (found->dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	char time[24];

	if (how == 'N')
		return snprintf(line, size, "%s\r\n", found->cFileName);
	time_words(&found->ftLastWriteTime, how, time, sizeof(time));
	if (how == 'M')
		return folder ? snprintf(line, size, "type=dir;modify=%s;perm=%s; %s\r\n", time, locked ? "el" : "cdeflmp", found->cFileName)
			: snprintf(line, size, "type=file;size=%lu;modify=%s;perm=%s; %s\r\n", (unsigned long)found->nFileSizeLow, time, locked ? "r" : "adfrw", found->cFileName);
	return snprintf(line, size, "%crw%crw%crw%c 1 xbox xbox %10lu %s %s\r\n", folder ? 'd' : '-', folder ? 'x' : '-', folder ? 'x' : '-', folder ? 'x' : '-',
		folder ? 0ul : (unsigned long)found->nFileSizeLow, time, found->cFileName);
}

/* to is a socket. A buffer full at a time: one small packet for every name is slow */
static int send_list(int to, const char *path, int how)
{
	enum { ROOM = 8192, ONE = 400 };
	char *list = malloc(ROOM), drive[PATHS + 40];
	int length = 0, good = list != 0;
	WIN32_FIND_DATAA found;
	HANDLE next;

	if (!good)
		return 0;
	if (is_root(path))
	{
		const char *c;

		memset(&found, 0, sizeof(found));
		found.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
		for (c = set.drives; *c; c++)
		{
			snprintf(found.cFileName, sizeof(found.cFileName), "%c", *c);
			length += entry(list + length, ROOM - length, how, &found, 1);
		}
	}
	else if (on_drive(path, drive))
	{
		if (is_folder(drive))
			strcat(drive, drive[strlen(drive) - 1] == '\\' ? "*" : "\\*");
		next = FindFirstFileA(drive, &found);
		if (next != INVALID_HANDLE_VALUE)
		{
			do
			{
				if (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, ".."))
					continue;
				length += entry(list + length, ROOM - length, how, &found, strchr(set.locked, path[1]) != 0);
				if (length > ROOM - ONE)
				{
					good = send_all(to, list, length);
					length = 0;
				}
			}
			while (good && FindNextFileA(next, &found));
			FindClose(next);
		}
	}
	good = good && (!length || send_all(to, list, length));
	free(list);
	return good;
}

/* ---------- the second connection, for the files */

static void hang_up(int *which)
{
	if (*which >= 0)
		closesocket(*which);
	*which = -1;
}

static int open_door(person *who)
{
	struct sockaddr_in at = who->mine;
	socklen size = sizeof(at);

	hang_up(&who->door);
	hang_up(&who->data);
	who->port_mode = 0;
	at.sin_port = 0;
	who->door = socket(AF_INET, SOCK_STREAM, 0);
	if (who->door < 0 || bind(who->door, (struct sockaddr *)&at, sizeof(at)) || listen(who->door, 1)
		|| getsockname(who->door, (struct sockaddr *)&at, &size))
	{
		hang_up(&who->door);
		say(who, "425 no more connections left");
		return 0;
	}
	return ntohs(at.sin_port);
}

/* 1 when there is a connection, or else it said why not */
static int connect_data(person *who)
{
	struct sockaddr_in from;
	socklen size = sizeof(from);
	int one = 1;

	if (who->door >= 0)
	{
		if (ready(who->door, 20, 0))
			who->data = accept(who->door, (struct sockaddr *)&from, &size);
		hang_up(&who->door);
		/* (somebody else on the network could be faster) */
		if (who->data >= 0 && from.sin_addr.s_addr != who->there.sin_addr.s_addr)
			hang_up(&who->data);
	}
	else if (who->port_mode)
	{
		who->port_mode = 0;
		who->data = socket(AF_INET, SOCK_STREAM, 0);
		if (who->data >= 0 && connect(who->data, (struct sockaddr *)&who->where, sizeof(who->where)))
			hang_up(&who->data);
	}
	else
	{
		say(who, "425 PASV or PORT first");
		return 0;
	}
	if (who->data < 0)
	{
		say(who, "425 the second connection did not work");
		return 0;
	}
	setsockopt(who->data, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
	return 1;
}

/* did they send ABOR while a file is on its way? Everything else waits in the line */
static int gave_up(person *who)
{
	int i;

	if (!ready(who->line, 0, 0))
		return 0;
	if (who->in_length < (int)sizeof(who->in))
	{
		i = recv(who->line, who->in + who->in_length, sizeof(who->in) - who->in_length, 0);
		if (i <= 0)
			return 1;
		who->in_length += i;
	}
	for (i = 0; i + 4 <= who->in_length; i++)
		if (!_strnicmp(who->in + i, "ABOR", 4))
			return 1;
	return 0;
}

static void remember(const char *path)
{
	EnterCriticalSection(&lock);
	snprintf(last_file, sizeof(last_file), "%s", strrchr(path, '/') + 1);
	LeaveCriticalSection(&lock);
}

static void count(volatile int *which, int by)
{
	EnterCriticalSection(&lock);
	*which += by;
	LeaveCriticalSection(&lock);
}

static void add_moved(uint32_t by)
{
	EnterCriticalSection(&lock);
	moved += by;
	LeaveCriticalSection(&lock);
}

static HANDLE open_file(const char *drive, int writing, int how, int whole_sectors)
{
	return CreateFileA(drive, writing ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ, writing ? 0 : FILE_SHARE_READ, NULL, how,
		FILE_ATTRIBUTE_NORMAL | (whole_sectors ? FILE_FLAG_NO_BUFFERING : FILE_FLAG_SEQUENTIAL_SCAN), NULL);
}

static char *aligned(char *buffer) { return (char *)(((uintptr_t)buffer + SECTOR - 1) & ~(uintptr_t)(SECTOR - 1)); }

static void send_file(person *who, const char *path, const char *drive)
{
	uint32_t at = who->restart, size;
	/* past the cache: only from the start of a sector */
	int direct = !(at % SECTOR), good = 1, quit = 0;
	HANDLE file = open_file(drive, 0, OPEN_EXISTING, direct);
	char *room = malloc(HALF + SECTOR), *buffer;
	LARGE_INTEGER place;
	DWORD got;

	who->restart = 0;
	if (file == INVALID_HANDLE_VALUE || !room)
	{
		if (file != INVALID_HANDLE_VALUE)
			CloseHandle(file);
		free(room);
		say(who, "550 could not open it");
		return;
	}
	buffer = aligned(room);
	size = GetFileSize(file, NULL);
	place.QuadPart = at;
	if (at > size || !SetFilePointerEx(file, place, NULL, FILE_BEGIN))
	{
		say(who, "551 it is not that long");
		CloseHandle(file);
		free(room);
		return;
	}
	if (say(who, "150 here it comes, %lu bytes", (unsigned long)(size - at)) && connect_data(who))
	{
		count(&sending, 1);
		remember(path);
		while (good && at < size && !(quit = gave_up(who)))
		{
			good = ReadFile(file, buffer, HALF, &got, NULL) && got;
			if (good)
				quit = !send_all(who->data, buffer, got);
			if (quit)
				break;
			at += got;
			add_moved(got);
		}
		count(&sending, -1);
		hang_up(&who->data);
		say(who, quit ? "426 stopped" : good ? "226 all there" : "451 the drive could not read it");
	}
	hang_up(&who->data);
	CloseHandle(file);
	free(room);
}

/* how: STOR a new one, or from REST on. APPE at the end */
static void take_file(person *who, const char *path, const char *drive, int append)
{
	uint32_t at = who->restart, kept = 0;
	int direct = 0, good = 1, quit = 0, there = is_file(drive), end = 0, full = 0;
	HANDLE file;
	char *room = malloc(HALF + SECTOR), *buffer;
	LARGE_INTEGER place;
	DWORD done;

	who->restart = 0;
	if (!room)
	{
		say(who, "451 no memory left");
		return;
	}
	buffer = aligned(room);
	/* (first the connection: without one the file that is there stays) */
	if (!say(who, "150 send it") || !connect_data(who))
	{
		free(room);
		return;
	}
	file = open_file(drive, 1, there && (append || at) ? OPEN_EXISTING : CREATE_ALWAYS, 0);
	if (file == INVALID_HANDLE_VALUE)
	{
		hang_up(&who->data);
		free(room);
		say(who, "553 could not make it. is it open somewhere, or is the folder gone?");
		return;
	}
	if (append)
		at = GetFileSize(file, NULL);
	if (at > GetFileSize(file, NULL))
	{
		CloseHandle(file);
		hang_up(&who->data);
		free(room);
		say(who, "551 there is less than that of it");
		return;
	}
	place.QuadPart = at;
	good = good && SetFilePointerEx(file, place, NULL, FILE_BEGIN);
	if (good)
	{
		count(&getting, 1);
		remember(path);
		while (good && !end && !quit)
		{
			while (kept < HALF && !end && !quit)
			{
				int got = -1, waited;

				for (waited = 0; waited < PATIENCE && !ready(who->data, 1, 0); waited++)
					if ((quit = gave_up(who)))
						break;
				if (!quit && waited < PATIENCE)
					got = recv(who->data, buffer + kept, HALF - kept, 0);
				quit |= got < 0;
				end = !got;
				if (got > 0)
				{
					kept += got;
					add_moved(got);
				}
			}
			/* (what is over 4 GB has no place on the drive) */
			if (at + kept < at)
			{
				good = 0;
				full = 2;
				break;
			}
			/* a big one goes past the cache. A small one stays with the file that is open: to
			open it two more times takes longer than all the rest */
			if (!direct && !end && !quit && !(at % SECTOR))
			{
				CloseHandle(file);
				file = open_file(drive, 1, OPEN_EXISTING, 1);
				if (file == INVALID_HANDLE_VALUE || !SetFilePointerEx(file, place, NULL, FILE_BEGIN))
				{
					good = 0;
					break;
				}
				direct = 1;
			}
			if (kept)
			{
				uint32_t length = direct ? (kept + SECTOR - 1) & ~(uint32_t)(SECTOR - 1) : kept;

				memset(buffer + kept, 0, length - kept);
				good = WriteFile(file, buffer, length, &done, NULL) && done == length;
				full = !good;
				at += good ? kept : 0;
				place.QuadPart = at;
				kept = 0;
			}
		}
		count(&getting, -1);
	}
	/* what came stays, also when it stopped: they can go on from there */
	if (direct && file != INVALID_HANDLE_VALUE)
	{
		CloseHandle(file);
		file = open_file(drive, 1, OPEN_EXISTING, 0);
	}
	if (file != INVALID_HANDLE_VALUE)
	{
		place.QuadPart = at;
		if (!SetFilePointerEx(file, place, NULL, FILE_BEGIN) || !SetEndOfFile(file))
			good = 0;
		/* (this takes the drive 40 ms, so many small ones get it once: settle()) */
		if (direct && !FlushFileBuffers(file))
			good = 0;
		else if (!direct)
			snprintf(who->loose, sizeof(who->loose), "%s", drive);
		CloseHandle(file);
	}
	else
		good = 0;
	hang_up(&who->data);
	say(who, quit ? "426 stopped, what came is still there" : full == 2 ? "552 4 GB is as big as a file gets on the xbox"
		: full ? "452 the drive is full" : good ? "226 got it" : "451 the drive could not write it");
	free(room);
}

/* so a client can see that what arrived is what it sent */
static int checksum(const char *drive, uint32_t *sum)
{
	static uint32_t table[256];
	char *room = malloc(HALF + SECTOR), *buffer;
	HANDLE file = open_file(drive, 0, OPEN_EXISTING, 1);
	uint32_t value = 0xFFFFFFFF, i, k;
	DWORD got = 0;
	int good = room && file != INVALID_HANDLE_VALUE;

	if (!table[255])
		for (i = 0; i < 256; i++)
		{
			for (value = i, k = 0; k < 8; k++)
				value = value >> 1 ^ (value & 1 ? 0xEDB88320 : 0);
			table[i] = value;
		}
	value = 0xFFFFFFFF;
	buffer = aligned(room);
	if (good)
	{
		uint32_t left = GetFileSize(file, NULL);

		while (left && (good = ReadFile(file, buffer, HALF, &got, NULL) && got))
		{
			for (i = 0; i < got; i++)
				value = value >> 8 ^ table[(value ^ (uint8_t)buffer[i]) & 255];
			left -= got > left ? left : got;
		}
	}
	if (file != INVALID_HANDLE_VALUE)
		CloseHandle(file);
	free(room);
	*sum = ~value;
	return good;
}

/* ---------- what they can ask for */

/* "h1,h2,h3,h4,p1,p2" or "|1|h.h.h.h|p|". Only their own address */
static int where_to(person *who, const char *words, int extended)
{
	unsigned a, b, c, d, high, low;

	who->where = who->there;
	if (extended ? sscanf(words, "|1|%u.%u.%u.%u|%u|", &a, &b, &c, &d, &low) != 5
		: sscanf(words, "%u,%u,%u,%u,%u,%u", &a, &b, &c, &d, &high, &low) != 6)
		return 0;
	if (!extended)
		low |= high << 8;
	if (low < 1024 || low > 65535 || htonl(a << 24 | b << 16 | c << 8 | d) != who->there.sin_addr.s_addr)
		return 0;
	who->where.sin_port = htons((unsigned short)low);
	hang_up(&who->door);
	hang_up(&who->data);
	who->port_mode = 1;
	return 1;
}

static uint64_t room_on(const char *path)
{
	char drive[PATHS + 40], top[3] = { '/', path[1], 0 };
	ULARGE_INTEGER left;

	return !is_root(path) && on_drive(top, drive) && GetDiskFreeSpaceExA(drive, &left, NULL, NULL) ? left.QuadPart : 0;
}

static void list_command(person *who, const char *words, int how)
{
	char path[PATHS], drive[PATHS + 40];

	/* ("LIST -la": ls letters, not a folder) */
	while (how != 'M' && words[0] == '-')
	{
		while (*words && *words != ' ')
			words++;
		while (*words == ' ')
			words++;
	}
	if (!whole_path(who, words, path) || (!is_root(path) && (!on_drive(path, drive) || (!is_folder(drive) && (how == 'M' || !is_file(drive))))))
	{
		say(who, "550 there is no such folder");
		return;
	}
	if (!say(who, "150 here it comes") || !connect_data(who))
		return;
	if (send_list(who->data, path, how))
	{
		hang_up(&who->data);
		say(who, "226 thats all");
	}
	else
	{
		hang_up(&who->data);
		say(who, "426 stopped");
	}
}

static void make_wish(int what, const char *path)
{
	EnterCriticalSection(&lock);
	snprintf(wish_path, sizeof(wish_path), "%s", path);
	wish = what;
	LeaveCriticalSection(&lock);
}

static void site(person *who, char *words)
{
	char path[PATHS], drive[PATHS + 40], *rest = words;
	int length;

	settle(who);
	while (*rest && *rest != ' ' && *rest != '(')
		rest++;
	length = (int)(rest - words);
	while (*rest == ' ' || *rest == '(')
		rest++;
	if (length == 4 && !_strnicmp(words, "HELP", 4))
		say(who, "214 SITE EXEC path, REBOOT, SHUTDOWN, FREE");
	else if (length == 4 && !_strnicmp(words, "FREE", 4))
		say(who, "200 %lu MB free", (unsigned long)(room_on(who->here) >> 20));
	else if (length == 6 && !_strnicmp(words, "REBOOT", 6))
		say(who, "200 see u in a bit"), make_wish(FTP_RESTART, "");
	else if (length == 8 && !_strnicmp(words, "SHUTDOWN", 8))
		say(who, "200 good night"), make_wish(FTP_OFF, "");
	else if (length == 5 && !_strnicmp(words, "CHMOD", 5))
		say(who, "200 the xbox has no such thing");
	/* (RunXBE(path) is what xbmc calls it) */
	else if ((length == 4 && !_strnicmp(words, "EXEC", 4)) || (length == 6 && !_strnicmp(words, "RunXBE", 6)))
	{
		length = (int)strlen(rest);
		if (length && rest[length - 1] == ')')
			rest[length - 1] = 0;
		length = (int)strlen(rest);
		if (length < 4 || _strnicmp(rest + length - 4, ".xbe", 4) || !whole_path(who, rest, path) || !on_drive(path, drive) || !is_file(drive))
			say(who, "550 thats not an xbe thats there");
		else
			say(who, "200 there it goes"), make_wish(FTP_START, drive);
	}
	else
		say(who, "504 SITE HELP says what there is");
}

typedef enum { USER, PASS, QUIT, NOOP, SYST, FEAT, OPTS, HELP, TYPE, MODE_, STRU, ALLO, ACCT, PWD, CWD, CDUP, PASV, EPSV, PORT, EPRT, LIST,
	NLST, MLSD, MLST, STAT, LENGTH, MDTM, MFMT, RETR, STOR, APPE, REST, ABOR, DELE, MKD, RMD, RNFR, RNTO, XCRC, AVBL, SITE } command;

/* 1: needs to be logged in, 2: needs a path, 4: it changes that path, 8: and that can be a new one */
static const struct { char word[5]; uint8_t what, needs; } commands[] =
{
	{ "USER", USER, 0 }, { "PASS", PASS, 0 }, { "QUIT", QUIT, 0 }, { "NOOP", NOOP, 0 }, { "SYST", SYST, 0 }, { "FEAT", FEAT, 0 },
	{ "OPTS", OPTS, 0 }, { "HELP", HELP, 0 }, { "ACCT", ACCT, 0 }, { "TYPE", TYPE, 1 }, { "MODE", MODE_, 1 }, { "STRU", STRU, 1 }, { "ALLO", ALLO, 1 },
	{ "PWD", PWD, 1 }, { "XPWD", PWD, 1 }, { "CWD", CWD, 3 }, { "XCWD", CWD, 3 }, { "CDUP", CDUP, 1 }, { "XCUP", CDUP, 1 },
	{ "PASV", PASV, 1 }, { "EPSV", EPSV, 1 }, { "PORT", PORT, 1 }, { "EPRT", EPRT, 1 },
	{ "LIST", LIST, 1 }, { "NLST", NLST, 1 }, { "MLSD", MLSD, 1 }, { "MLST", MLST, 3 }, { "STAT", STAT, 1 },
	{ "SIZE", LENGTH, 3 }, { "MDTM", MDTM, 3 }, { "MFMT", MFMT, 1 }, { "RETR", RETR, 3 }, { "STOR", STOR, 15 }, { "APPE", APPE, 15 },
	{ "REST", REST, 1 }, { "ABOR", ABOR, 1 }, { "DELE", DELE, 7 }, { "MKD", MKD, 15 }, { "XMKD", MKD, 15 }, { "RMD", RMD, 7 }, { "XRMD", RMD, 7 },
	{ "RNFR", RNFR, 7 }, { "RNTO", RNTO, 15 }, { "XCRC", XCRC, 3 }, { "AVBL", AVBL, 1 }, { "SITE", SITE, 1 }
};

/* 0 when they want to go */
static int obey(person *who, char *line)
{
	char path[PATHS] = "/", drive[PATHS + 40] = "", old[PATHS + 40], *words = line, time[24], one[PATHS * 2];
	WIN32_FIND_DATAA found;
	HANDLE handle;
	uint32_t sum, address;
	unsigned long number;
	unsigned i;
	int port, there;

	/* (some send telnet signs before ABOR) */
	while ((unsigned char)*line >= 0xF0)
		line++;
	for (words = line; *words && *words != ' '; words++)
		;
	if (*words)
		*words++ = 0;
	for (i = 0; i < sizeof(commands) / sizeof(commands[0]) && _stricmp(line, commands[i].word); i++)
		;
	if (i == sizeof(commands) / sizeof(commands[0]))
		return say(who, "502 no idea what that is");
	if ((commands[i].needs & 1) && !who->logged_in)
		return say(who, "530 who are u? USER n PASS first");
	if (commands[i].needs & 2)
	{
		if (!*words)
			return say(who, "501 of what?");
		if (!whole_path(who, words, path))
			return say(who, "553 that path is too long");
		there = on_drive(path, drive);
		if (!there && !is_root(path))
			return say(who, "550 there is no such drive");
		if ((commands[i].needs & 4) && !may_change(who, path, commands[i].needs & 8))
			return 1;
	}
	if (commands[i].what != RNTO)
		who->have_from &= commands[i].what == NOOP;
	switch (commands[i].what)
	{
	case USER:
		who->logged_in = 0;
		snprintf(who->user, sizeof(who->user), "%s", words);
		return say(who, "331 n the password?");
	case PASS:
		if (_stricmp(who->user, set.user) || (set.password[0] && strcmp(words, set.password)))
		{
			/* (so nobody tries a million of them) */
			Sleep(1000);
			return say(who, "530 thats not it");
		}
		who->logged_in = 1;
		return say(who, "230 come in");
	case ACCT: return say(who, "202 not needed");
	case QUIT: say(who, "221 bye"); return 0;
	case NOOP: return say(who, "200 still here");
	case SYST: return say(who, "215 UNIX Type: L8");
	case FEAT:
		return say(who, "211-this is what it can do\r\n UTF8\r\n SIZE\r\n MDTM\r\n MFMT\r\n REST STREAM\r\n EPSV\r\n EPRT\r\n XCRC\r\n AVBL\r\n"
			" MLST type*;size*;modify*;perm*;\r\n211 end");
	case OPTS: return say(who, _strnicmp(words, "UTF8", 4) && _strnicmp(words, "MLST", 4) ? "501 no" : "200 ok");
	case HELP: return say(who, "214 its an xbox, every drive is a folder in /. SITE HELP has the rest");
	/* (text goes over as it is too: nobody wants broken files) */
	case TYPE: return say(who, strchr("AaIiLl", words[0]) && words[0] ? "200 ok" : "504 A or I");
	case MODE_: return say(who, words[0] == 'S' || words[0] == 's' ? "200 ok" : "504 only S");
	case STRU: return say(who, words[0] == 'F' || words[0] == 'f' ? "200 ok" : "504 only F");
	case ALLO: return say(who, "202 no need");
	case PWD: return say(who, "257 \"%s\"", who->here);
	case CDUP:
		whole_path(who, "..", path);
		strcpy(who->here, path);
		return say(who, "250 %s", path);
	case CWD:
		if (!is_root(path) && !is_folder(drive))
			return say(who, "550 there is no such folder");
		strcpy(who->here, path);
		return say(who, "250 %s", path);
	case PASV:
		if (!(port = open_door(who)))
			return 1;
		address = ntohl(who->mine.sin_addr.s_addr);
		return say(who, "227 over here (%d,%d,%d,%d,%d,%d)", (int)(address >> 24), (int)(address >> 16 & 255), (int)(address >> 8 & 255), (int)(address & 255), port >> 8, port & 255);
	case EPSV:
		if (!_strnicmp(words, "ALL", 3))
			return say(who, "200 ok");
		if (words[0] && words[0] != '1')
			return say(who, "522 only (1)");
		return !(port = open_door(who)) || say(who, "229 over here (|||%d|)", port);
	case PORT:
	case EPRT: return say(who, where_to(who, words, commands[i].what == EPRT) ? "200 ok" : "501 only to where u are");
	case LIST: list_command(who, words, 'L'); break;
	case NLST: list_command(who, words, 'N'); break;
	case MLSD: list_command(who, words, 'M'); break;
	case STAT:
		return say(who, "211-pharos\r\n u are %s in %s\r\n %d people, %lu MB free here\r\n211 end", who->user, who->here, FTP_PEOPLE, (unsigned long)(room_on(who->here) >> 20));
	case MLST:
	case MDTM:
	case LENGTH:
		memset(&found, 0, sizeof(found));
		found.dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
		if (!is_root(path) && path[2])
		{
			handle = FindFirstFileA(drive, &found);
			if (handle == INVALID_HANDLE_VALUE)
				return say(who, "550 its not there");
			FindClose(handle);
		}
		if (commands[i].what == LENGTH)
			return found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY ? say(who, "550 thats a folder") : say(who, "213 %lu", (unsigned long)found.nFileSizeLow);
		time_words(&found.ftLastWriteTime, 'M', time, sizeof(time));
		if (commands[i].what == MDTM)
			return say(who, "213 %s", time);
		snprintf(found.cFileName, sizeof(found.cFileName), "%s", path);
		entry(one, sizeof(one), 'M', &found, strchr(set.locked, path[1]) != 0);
		one[strcspn(one, "\r")] = 0;
		return say(who, "250-here\r\n %s\r\n250 end", one);
	case MFMT:
	{
		SYSTEMTIME t = { 0 };
		FILETIME file_time;
		unsigned year, month, day, hour, minute, second;
		int good = 0, skip = 0;

		if (sscanf(words, "%4u%2u%2u%2u%2u%2u%n", &year, &month, &day, &hour, &minute, &second, &skip) != 6 || words[skip] != ' ')
			return say(who, "501 YYYYMMDDHHMMSS n then the file");
		if (!whole_path(who, words + skip + 1, path) || !on_drive(path, drive) || !is_file(drive))
			return say(who, "550 its not there");
		if (!may_change(who, path, 0))
			return 1;
		t.wYear = year, t.wMonth = month, t.wDay = day, t.wHour = hour, t.wMinute = minute, t.wSecond = second;
		if (SystemTimeToFileTime(&t, &file_time) && (handle = open_file(drive, 1, OPEN_EXISTING, 0)) != INVALID_HANDLE_VALUE)
		{
			good = SetFileTime(handle, NULL, NULL, &file_time);
			CloseHandle(handle);
		}
		return good ? say(who, "213 Modify=%.14s; %s", words, path) : say(who, "550 that did not work");
	}
	case REST:
		number = strtoul(words, &words, 10);
		if (*words)
			return say(who, "501 a number");
		who->restart = number;
		return say(who, "350 from %lu on", number);
	case RETR:
		if (!is_file(drive))
			return say(who, "550 there is no such file");
		send_file(who, path, drive);
		break;
	case STOR:
	case APPE:
		if (is_folder(drive))
			return say(who, "553 thats a folder");
		take_file(who, path, drive, commands[i].what == APPE);
		break;
	case ABOR:
		hang_up(&who->door);
		hang_up(&who->data);
		return say(who, "226 ok");
	case DELE: return say(who, is_file(drive) && DeleteFileA(drive) ? "250 gone" : "550 that did not work, is it open or not there?");
	case MKD:
		if (kind_of(drive) != INVALID_FILE_ATTRIBUTES)
			return say(who, "550 its already there");
		return CreateDirectoryA(drive, NULL) ? say(who, "257 \"%s\" is there", path) : say(who, "550 that did not work");
	case RMD:
		return say(who, !is_folder(drive) ? "550 there is no such folder" : RemoveDirectoryA(drive) ? "250 gone" : "550 only empty ones");
	case RNFR:
		if (kind_of(drive) == INVALID_FILE_ATTRIBUTES)
			return say(who, "550 its not there");
		strcpy(who->from, path);
		who->have_from = 1;
		return say(who, "350 n the new name?");
	case RNTO:
		if (!who->have_from)
			return say(who, "503 RNFR first");
		who->have_from = 0;
		on_drive(who->from, old);
		if (who->from[1] != path[1])
			return say(who, "553 that only works on the same drive");
		if (_stricmp(old, drive) && kind_of(drive) != INVALID_FILE_ATTRIBUTES)
			return say(who, "553 there is one already");
		return say(who, MoveFileA(old, drive) ? "250 done" : "553 that did not work");
	case XCRC:
		if (!is_file(drive))
			return say(who, "550 there is no such file");
		return checksum(drive, &sum) ? say(who, "250 %08lX", (unsigned long)sum) : say(who, "451 the drive could not read it");
	case AVBL:
		if (!whole_path(who, words, path) || is_root(path) || !on_drive(path, drive))
			return say(who, "550 of which drive?");
		{
			/* (no %llu in here) */
			uint64_t left = room_on(path);
			char digits[24], *end = digits + sizeof(digits) - 1;

			for (*end = 0; left || !*end; left /= 10)
				*--end = '0' + left % 10;
			return say(who, "213 %s", end);
		}
	case SITE: site(who, words); break;
	}
	return 1;
}

static DWORD __stdcall talk(void *what)
{
	person *who = what;
	char line[WORDS + 1];

	if (say(who, "220 pharos, the lighthouse"))
		while (hear(who, line) && obey(who, line))
			;
	settle(who);
	hang_up(&who->door);
	hang_up(&who->data);
	hang_up(&who->line);
	who->used = 0;
	return 0;
}

static DWORD __stdcall doorman(void *what)
{
	int door = (int)(intptr_t)what, i, one = 1;

	for (;;)
	{
		struct sockaddr_in from;
		socklen size = sizeof(from);
		int line = accept(door, (struct sockaddr *)&from, &size);
		HANDLE thread;

		if (line < 0)
		{
			Sleep(200);
			continue;
		}
		if (closed)
		{
			closesocket(line);
			continue;
		}
		for (i = 0; i < FTP_PEOPLE && people[i].used; i++)
			;
		if (i == FTP_PEOPLE)
		{
			static const char full[] = "421 too many people in here already\r\n";

			send(line, full, sizeof(full) - 1, 0);
			closesocket(line);
			continue;
		}
		memset(&people[i], 0, sizeof(people[i]));
		people[i].line = line;
		people[i].door = people[i].data = -1;
		people[i].there = from;
		strcpy(people[i].here, "/");
		size = sizeof(people[i].mine);
		getsockname(line, (struct sockaddr *)&people[i].mine, &size);
		setsockopt(line, IPPROTO_TCP, TCP_NODELAY, (const char *)&one, sizeof(one));
		people[i].used = 1;
		thread = CreateThread(NULL, 64 * 1024, talk, &people[i], 0, NULL);
		if (thread)
			CloseHandle(thread);
		else
		{
			closesocket(line);
			people[i].used = 0;
		}
	}
	return 0;
}

int ftp_start(const ftp_settings *settings)
{
	struct sockaddr_in at;
	HANDLE thread;
	int door;

	if (running)
		return 1;
	set = *settings;
	InitializeCriticalSection(&lock);
	memset(&at, 0, sizeof(at));
	at.sin_family = AF_INET;
	at.sin_port = htons((unsigned short)set.port);
	door = socket(AF_INET, SOCK_STREAM, 0);
	if (door < 0)
		return 0;
	if (bind(door, (struct sockaddr *)&at, sizeof(at)) || listen(door, 4)
		|| !(thread = CreateThread(NULL, 32 * 1024, doorman, (void *)(intptr_t)door, 0, NULL)))
	{
		closesocket(door);
		return 0;
	}
	CloseHandle(thread);
	running = 1;
	return 1;
}

int ftp_still_in(void)
{
	int i, count = 0;

	for (i = 0; i < FTP_PEOPLE; i++)
		count += people[i].used != 0;
	return count;
}

void ftp_open(int open)
{
	int i;

	closed = !open;
	/* (their own threads notice n tidy up) */
	for (i = 0; closed && i < FTP_PEOPLE; i++)
		if (people[i].used)
		{
			if (people[i].data >= 0)
				shutdown(people[i].data, 2);
			shutdown(people[i].line, 2);
		}
}

void ftp_lock(const char *locked) { set.locked = locked; }
void ftp_password(const char *password) { snprintf(set.password, sizeof(set.password), "%s", password); }

void ftp_get(ftp_state *state)
{
	static DWORD since;
	static uint32_t before, speed;
	DWORD time = GetTickCount();
	int i;

	memset(state, 0, sizeof(*state));
	if (!running || closed)
		return;
	EnterCriticalSection(&lock);
	if (time - since >= 1000)
	{
		speed = (uint32_t)((uint64_t)(moved - before) * 1000 / (time - since));
		before = moved;
		since = time;
	}
	state->running = 1;
	state->sending = sending;
	state->getting = getting;
	state->speed = speed;
	strcpy(state->last, last_file);
	LeaveCriticalSection(&lock);
	for (i = 0; i < FTP_PEOPLE; i++)
		state->people += people[i].used;
}

int ftp_wish(char *path, int size)
{
	int what;

	if (!running || !wish)
		return FTP_NOTHING;
	EnterCriticalSection(&lock);
	what = wish;
	wish = FTP_NOTHING;
	snprintf(path, size, "%s", wish_path);
	LeaveCriticalSection(&lock);
	return what;
}
