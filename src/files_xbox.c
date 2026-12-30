/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "files.h"
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

static file made(HANDLE handle) { return handle == INVALID_HANDLE_VALUE ? 0 : handle; }

file file_open(const char *path)
{
	return made(CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL));
}

file file_create(const char *path)
{
	return made(CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL));
}

file file_change(const char *path)
{
	return made(CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL, NULL));
}

int file_read(file handle, void *data, uint32_t length)
{
	DWORD done = 0;

	return !length || (ReadFile(handle, data, length, &done, NULL) && done == length);
}

int file_write(file handle, const void *data, uint32_t length)
{
	DWORD done = 0;

	return WriteFile(handle, data, length, &done, NULL) && done == length;
}

int file_seek(file handle, uint64_t at)
{
	LARGE_INTEGER place;

	place.QuadPart = at;
	return SetFilePointerEx(handle, place, NULL, FILE_BEGIN);
}

int file_flush(file handle)
{
	IO_STATUS_BLOCK status;

	return NT_SUCCESS(NtFlushBuffersFile(handle, &status));
}

int file_cut(file handle, uint32_t size)
{
	return file_seek(handle, size) && SetEndOfFile(handle);
}

uint32_t file_size(file handle)
{
	DWORD size = GetFileSize(handle, NULL);

	return size == INVALID_FILE_SIZE ? 0 : size;
}

int file_close(file handle)
{
	/* starting a game restarts the console: it has to be on the drive by then.
	(A file that was only read says no to this, and nobody asks) */
	int flushed = file_flush(handle);

	return CloseHandle(handle) && flushed;
}

int file_exists(const char *path)
{
	DWORD attributes = GetFileAttributesA(path);

	return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
}

int file_delete(const char *path) { return DeleteFileA(path); }

int file_move(const char *from, const char *to)
{
	if (file_exists(to) && !DeleteFileA(to))
		return 0;
	return MoveFileA(from, to);
}

int folder_next(void **state, const char *path, int files, char *name, int size)
{
	WIN32_FIND_DATAA found;
	char pattern[PATH_SIZE + 4];
	BOOL more;

	if (!*state)
	{
		HANDLE handle;

		snprintf(pattern, sizeof(pattern), "%s\\*", path);
		handle = FindFirstFileA(pattern, &found);
		if (handle == INVALID_HANDLE_VALUE)
			return 0;
		*state = handle;
		more = TRUE;
	}
	else
		more = FindNextFileA(*state, &found);
	for (; more; more = FindNextFileA(*state, &found))
	{
		if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == !!files
			&& found.cFileName[0] != '.')
		{
			snprintf(name, size, "%s", found.cFileName);
			return 1;
		}
	}
	folder_stop(state);
	return 0;
}

void folder_stop(void **state)
{
	if (*state)
		FindClose(*state);
	*state = 0;
}

int folder_make(const char *path)
{
	/* "G:" is always there */
	return strlen(path) < 4 || CreateDirectoryA(path, NULL) || GetLastError() == ERROR_ALREADY_EXISTS;
}

int folder_remove(const char *path) { return RemoveDirectoryA(path); }

uint64_t drive_room(const char *path)
{
	char root[4] = "E:\\";
	ULARGE_INTEGER room;

	root[0] = path[0];
	return GetDiskFreeSpaceExA(root, &room, NULL, NULL) ? room.QuadPart : 0;
}

/* the kernel puts xbdm.dll here, n a normal Xbox has nothing in this place */
int monitor_there(void)
{
	uint32_t page;

	for (page = 0xB0000000; page < 0xB0100000; page += 0x1000)
		if (MmIsAddressValid((void *)page) && !memcmp((void *)page, "MZ", 2))
			return 1;
	return 0;
}

uint64_t drive_size(char letter, uint64_t *free_)
{
	char root[4] = { letter, ':', '\\', 0 };
	ULARGE_INTEGER room, all;

	if (!GetDiskFreeSpaceExA(root, &room, &all, NULL))
		return 0;
	*free_ = room.QuadPart;
	return all.QuadPart;
}

int folder_look(void **state, const char *path, char *name, int size, int *folder, uint32_t *bytes)
{
	WIN32_FIND_DATAA found;
	char pattern[PATH_SIZE + 4];
	int more;

	if (!*state)
	{
		HANDLE handle;

		snprintf(pattern, sizeof(pattern), "%s\\*", path);
		handle = FindFirstFileA(pattern, &found);
		if (handle == INVALID_HANDLE_VALUE)
			return 0;
		*state = handle;
		more = 1;
	}
	else
		more = FindNextFileA(*state, &found);
	while (more && (!strcmp(found.cFileName, ".") || !strcmp(found.cFileName, "..")))
		more = FindNextFileA(*state, &found);
	if (!more)
	{
		folder_stop(state);
		return 0;
	}
	snprintf(name, size, "%s", found.cFileName);
	*folder = !!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY);
	*bytes = found.nFileSizeLow;
	return 1;
}

int what_is(const char *path)
{
	DWORD attributes = GetFileAttributesA(path);

	return attributes == INVALID_FILE_ATTRIBUTES ? 0 : attributes & FILE_ATTRIBUTE_DIRECTORY ? 2 : 1;
}

int file_leave(file handle) { return CloseHandle(handle); }

uint32_t file_stamp(const char *path)
{
	HANDLE handle = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	IO_STATUS_BLOCK status;
	FILE_NETWORK_OPEN_INFORMATION info;
	uint32_t stamp = 0;

	if (handle == INVALID_HANDLE_VALUE)
		return 0;
	if (NT_SUCCESS(NtQueryInformationFile(handle, &status, &info, sizeof(info), FileNetworkOpenInformation)))
		stamp = info.LastWriteTime.LowPart / 10000000 * 31 + info.LastWriteTime.HighPart + info.EndOfFile.LowPart * 7 + 1;
	CloseHandle(handle);
	return stamp;
}
