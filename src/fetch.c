/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "fetch.h"
#include "files.h"
#include "online/http.h"
#include "secure.h"
#include <time.h>

/* a connection. lock: the s in https, 0 without */
typedef struct wire { int line; secure *lock; const volatile long *stop; const char *wrong; } wire;

enum { PIECE = 16 * 1024, HEAD = PIECE, SILENCE = 15, HOPS = 4, BIGGEST = 512 * 1024 * 1024 };

static const char PAGE[] = "thats a web page, not a file. get it on a pc";

static int same(const char *one, const char *two, int length)
{
	for (; length; length--, one++, two++)
		if ((*one >= 'A' && *one <= 'Z' ? *one | 32 : *one) != (*two >= 'A' && *two <= 'Z' ? *two | 32 : *two) || !*one)
			return 0;
	return 1;
}

int fetch_split(const char *link, int *safe, char *host, int host_size, int *port, char *path, int path_size)
{
	const char *hex = "0123456789ABCDEF";
	int length, at = 0;

	*safe = same(link, "https://", 8);
	if (!*safe && !same(link, "http://", 7))
		return 0;
	*port = *safe ? 443 : 80;
	link += *safe ? 8 : 7;
	length = (int)strcspn(link, "/:?#");
	if (!length || length >= host_size)
		return 0;
	memcpy(host, link, (size_t)length);
	host[length] = 0;
	if (strspn(host, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != (size_t)length)
		return 0;
	link += length;
	if (*link == ':')
	{
		*port = atoi(link + 1);
		link += 1 + strspn(link + 1, "0123456789");
		if (*port < 1 || *port > 65535)
			return 0;
	}
	if (*link && *link != '/')
		return 0;
	path[at++] = '/';
	for (link += *link == '/'; *link && *link != '#'; link++)
	{
		if (at + 4 > path_size)
			return 0;
		/* (nothing in it may end the line it goes in) */
		if ((unsigned char)*link <= ' ' || (unsigned char)*link > 126)
		{
			path[at++] = '%';
			path[at++] = hex[(unsigned char)*link >> 4];
			path[at++] = hex[*link & 15];
		}
		else
			path[at++] = *link;
	}
	path[at] = 0;
	return 1;
}

/* the value of a line of the head */
static int line_of(const char *head, const char *name, char *to, int size)
{
	int length = (int)strlen(name), i;

	for (head = strstr(head, "\r\n"); head && head[2]; head = strstr(head + 2, "\r\n"))
	{
		if (!same(head + 2, name, length) || head[2 + length] != ':')
			continue;
		head += 3 + length;
		head += strspn(head, " \t");
		for (i = 0; i < size - 1 && head[i] && head[i] != '\r'; i++)
			to[i] = head[i];
		to[i] = 0;
		return head[i] == '\r';
	}
	return 0;
}

static int wait_for(int line, int writing, const volatile long *stop)
{
	int i;

	for (i = 0; i < SILENCE && !*stop; i++)
		if (http_wait(line, writing, http_seconds() + 1))
			return 1;
	return 0;
}

static int send_all(wire *to, const char *data, int size)
{
	int got;

	for (; size > 0; data += got, size -= got)
		if (!wait_for(to->line, 1, to->stop) || (got = (int)send(to->line, data, (size_t)size, 0)) <= 0)
			return 0;
	return 1;
}

/* one step for the lock: send what it wants to send, or else get what it waits for */
static int turn(wire *with)
{
	unsigned char *part;
	size_t size;
	int got;

	if ((part = secure_out(with->lock, &size)))
	{
		if (!send_all(with, (const char *)part, (int)size))
			return 0;
		secure_sent(with->lock, size);
		return 1;
	}
	if (!(part = secure_in(with->lock, &size)) || !wait_for(with->line, 0, with->stop)
		|| (got = (int)recv(with->line, (char *)part, size, 0)) <= 0)
		return 0;
	secure_came(with->lock, (size_t)got);
	return 1;
}

static int say(wire *to, const char *data, int size)
{
	unsigned char *room;
	size_t most;

	if (!to->lock)
		return send_all(to, data, size);
	while (size)
	{
		if ((room = secure_room(to->lock, &most)))
		{
			if (most > (size_t)size)
				most = (size_t)size;
			memcpy(room, data, most);
			secure_say(to->lock, most);
			data += most;
			size -= (int)most;
		}
		else if (!turn(to))
			return 0;
	}
	/* (what is left of it goes out before anything is read) */
	return 1;
}

/* how much came. 0: the other side says that was all, -1: it broke. Only with
a lock is it sure that it was all of it */
static int hear(wire *from, char *data, int size)
{
	unsigned char *part;
	size_t most;

	if (!from->lock)
		return wait_for(from->line, 0, from->stop) ? (int)recv(from->line, data, (size_t)size, 0) : -1;
	while (!(part = secure_heard(from->lock, &most)))
		if (secure_over(from->lock) || !turn(from))
			return secure_over(from->lock) == 1 ? 0 : -1;
	if (most > (size_t)size)
		most = (size_t)size;
	memcpy(data, part, most);
	secure_used(from->lock, most);
	return (int)most;
}

static void hang_up(wire *with)
{
	if (with->line >= 0)
		HTTP_CLOSE(with->line);
	if (with->lock)
		secure_end(with->lock);
	with->line = -1;
	with->lock = 0;
}

static int call(wire *with, int safe, const unsigned char address[4], int port, const char *host, const char *path, fetch_luck luck)
{
	struct sockaddr_in to;
	char head[2400];
	unsigned char random[32];
	int wrong = 0, all;
	socklen_t size = sizeof(wrong);

	all = snprintf(head, sizeof(head), "GET %s HTTP/1.1\r\nHost: %s\r\nUser-Agent: proteus\r\nAccept-Encoding: identity\r\nConnection: close\r\n\r\n",
		path, host);
	if (all >= (int)sizeof(head) || (with->line = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return 0;
	memset(&to, 0, sizeof(to));
	to.sin_family = AF_INET;
	to.sin_port = htons((unsigned short)port);
	memcpy(&to.sin_addr, address, 4);
	HTTP_FLAGS(with->line);
	connect(with->line, (struct sockaddr *)&to, sizeof(to));
	if (!wait_for(with->line, 1, with->stop) || getsockopt(with->line, SOL_SOCKET, SO_ERROR, &wrong, &size) || wrong)
		return 0;
	if (safe)
	{
		luck(random, sizeof(random));
		if (!(with->lock = secure_start(host, random, (unsigned long long)time(0))))
		{
			with->wrong = "out of memory";
			return 0;
		}
	}
	if (say(with, head, all))
		return 1;
	if (with->lock && secure_over(with->lock) < 0)
		with->wrong = secure_wrong(with->lock);
	return 0;
}

/* "chunked": it comes in parts with their size in front, and one of size 0 at
the end. (github cuts what has no size short for who does not know this, and
ends the line as if that was all) */
enum { NOT_IN_PARTS, PART_SIZE, REST_OF_LINE, PART, BEHIND_PART, LAST_PART, BAD_PART };
typedef struct parts { int at, digits; uint32_t left; } parts;

/* leaves only what is in the parts, and says how much that is */
static int in_parts(parts *with, char *data, int have)
{
	int i, got = 0, digit;
	uint32_t size;

	for (i = 0; i < have && with->at != LAST_PART && with->at != BAD_PART; )
	{
		if (with->at == PART)
		{
			size = (uint32_t)(have - i) < with->left ? (uint32_t)(have - i) : with->left;
			memmove(data + got, data + i, size);
			got += (int)size;
			i += (int)size;
			if (!(with->left -= size))
				with->at = BEHIND_PART;
			continue;
		}
		digit = (unsigned char)data[i++];
		if (with->at == BEHIND_PART)
		{
			if (digit == '\n')
				with->at = PART_SIZE;
			else if (digit != '\r')
				with->at = BAD_PART;
			continue;
		}
		if (digit == '\n')
		{
			with->at = !with->digits ? BAD_PART : with->left ? PART : LAST_PART;
			with->digits = 0;
			continue;
		}
		if (with->at == REST_OF_LINE)
			continue;
		digit = digit >= '0' && digit <= '9' ? digit - '0' : (digit | 32) >= 'a' && (digit | 32) <= 'f' ? (digit | 32) - 'a' + 10 : -1;
		if (digit < 0)
			with->at = with->digits ? REST_OF_LINE : BAD_PART;
		else if (++with->digits > 8)
			with->at = BAD_PART;
		else
			with->left = with->left << 4 | (uint32_t)digit;
	}
	return got;
}

/* what is behind the head is in data already. size 0: till the last part, or
without parts till the other side says that was all */
static const char *save(wire *from, char *data, int have, uint32_t size, uint32_t biggest, int chunked, const char *path, volatile int *percent)
{
	parts part = { chunked ? PART_SIZE : NOT_IN_PARTS, 0, 0 };
	file to = file_create(path);
	uint32_t done = 0, most = size ? size : biggest;
	const char *wrong = 0;
	int over = 0;

	if (!to)
		return "could not write it to the drive";
	while (!wrong && !over && (!size || done < size))
	{
		if (!have && (have = hear(from, data, PIECE)) <= 0)
		{
			over = !have && !size && !chunked && done;
			if (!over)
				wrong = *from->stop ? "stopped" : "it broke off halfway. try again";
			continue;
		}
		if (chunked)
		{
			have = in_parts(&part, data, have);
			over = part.at == LAST_PART;
			if (part.at == BAD_PART || (over && !done && !have))
				wrong = "it broke off halfway. try again";
		}
		if (wrong || !have)
			continue;
		if (!done && have > 4 && data[0] == '<' && (data[1] == '!' || same(data + 1, "htm", 3)))
			wrong = PAGE;
		else
		{
			if (!size && (uint32_t)have > most - done)
				wrong = "thats too big for in here. get it on a pc";
			if ((uint32_t)have > most - done)
				have = (int)(most - done);
			if (!wrong && !file_write(to, data, (uint32_t)have))
				wrong = "could not write it. is the drive full?";
			done += (uint32_t)have;
			have = 0;
			if (size)
				*percent = (int)((uint64_t)done * 100 / size);
		}
	}
	if (!file_close(to) && !wrong)
		wrong = "could not write it. is the drive full?";
	if (wrong)
		file_delete(path);
	return wrong;
}

const char *fetch_file(const char *link, const char *path, fetch_find find, fetch_luck luck, volatile int *percent, const volatile long *stop)
{
	return fetch_most(link, path, BIGGEST, find, luck, percent, stop);
}

const char *fetch_most(const char *link, const char *path, uint32_t most, fetch_find find, fetch_luck luck, volatile int *percent, const volatile long *stop)
{
	char host[100], where[2000], next[2000], from[2000], text[24], *data = malloc(PIECE + 1), *end = 0;
	unsigned char address[4];
	const char *wrong = "it keeps sending u somewhere else";
	wire with = { -1, 0, stop, 0 };
	int hop, port, have, got, status, safe, chunked, was_safe = 0;
	uint32_t size;

	(void)http_ask;
	if (!data)
		return "out of memory";
	*percent = -1;
	snprintf(next, sizeof(next), "%s", link);
	for (hop = 0; hop < HOPS; hop++)
	{
		if (!fetch_split(next, &safe, host, sizeof(host), &port, where, sizeof(where)))
		{
			wrong = "thats not a link it can use";
			break;
		}
		if (was_safe && !safe)
		{
			wrong = "it wants to go on without https. get it on a pc";
			break;
		}
		was_safe = safe;
		if (!find(host, port, address))
		{
			wrong = "could not find that site. is there internet?";
			break;
		}
		got = call(&with, safe, address, port, host, where, luck);
		for (have = 0, end = 0; got > 0 && !end && have < HEAD; )
		{
			if ((got = hear(&with, data + have, HEAD - have)) <= 0)
				break;
			have += got;
			data[have] = 0;
			end = strstr(data, "\r\n\r\n");
		}
		if (!end && !with.wrong && with.lock && secure_over(with.lock) < 0)
			with.wrong = secure_wrong(with.lock);
		status = end && !strncmp(data, "HTTP/1.", 7) ? atoi(data + 9) : 0;
		wrong = *stop ? "stopped" : with.wrong ? with.wrong : !status ? "that site does not answer. try again later" : 0;
		if (!wrong && status >= 301 && status <= 308)
		{
			end[2] = 0;
			got = line_of(data, "location", next, sizeof(next));
			hang_up(&with);
			wrong = "it sends u nowhere";
			/* (a place on the same host) */
			if (got > 0 && next[0] == '/' && next[1] != '/')
			{
				snprintf(from, sizeof(from), "%s", next);
				if (snprintf(next, sizeof(next), "%s://%s:%d%s", safe ? "https" : "http", host, port, from) >= (int)sizeof(next))
					break;
			}
			if (got <= 0)
				break;
			wrong = "it keeps sending u somewhere else";
			continue;
		}
		if (!wrong && status != 200)
			wrong = status == 404 || status == 410 ? "its gone from that site" : "that site says no";
		if (!wrong)
		{
			end[2] = 0;
			size = 0;
			if (line_of(data, "content-type", from, sizeof(from)) && same(from, "text/html", 9))
			{
				wrong = PAGE;
				break;
			}
			got = line_of(data, "content-length", text, sizeof(text));
			if (got && strspn(text, "0123456789") == strlen(text) && strlen(text) < 11)
			{
				unsigned long long all = strtoull(text, 0, 10);

				size = all > 0xFFFFFFFE ? 0xFFFFFFFF : (uint32_t)all;
			}
			/* (without it only the parts or https know if all of it came) */
			chunked = line_of(data, "transfer-encoding", from, sizeof(from));
			if (chunked)
				size = 0;
			if (chunked && (strlen(from) != 7 || !same(from, "chunked", 7)))
				wrong = "that site does not say how big it is";
			else if (!chunked && !size && (got || !safe))
				wrong = "that site does not say how big it is";
			else if (size > most)
				wrong = "thats too big for in here. get it on a pc";
			else
			{
				have -= (int)(end + 4 - data);
				memmove(data, end + 4, (size_t)have);
				wrong = save(&with, data, have, size, most, chunked, path, percent);
			}
		}
		break;
	}
	hang_up(&with);
	free(data);
	return wrong;
}
