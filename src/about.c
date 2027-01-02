/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ABOUT.C: see about.h */

#include "about.h"
#include "files.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* <name>this</name>, with every row of blanks as one */
static void part(const char *page, const char *name, char *out, int size)
{
	static const struct { const char *code; char is; } codes[] =
		{ { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' }, { "&#39;", '\'' } };
	char open[40], close[40];
	const char *at, *end;
	int length = 0;
	unsigned i;

	out[0] = 0;
	snprintf(open, sizeof(open), "<%s>", name);
	snprintf(close, sizeof(close), "</%s>", name);
	if (!(at = strstr(page, open)) || !(end = strstr(at, close)))
		return;
	for (at += strlen(open); at < end && length < size - 1; at++)
	{
		char c = isspace((unsigned char)*at) ? ' ' : *at;

		if (c == ' ' && (!length || out[length - 1] == ' '))
			continue;
		if (c == '&')
			for (i = 0; i < sizeof(codes) / sizeof(codes[0]); i++)
				if (!strncmp(at, codes[i].code, strlen(codes[i].code)))
				{
					c = codes[i].is;
					at += strlen(codes[i].code) - 1;
					break;
				}
		out[length++] = c;
	}
	while (length && out[length - 1] == ' ')
		length--;
	out[length] = 0;
	if (!strcmp(out, "N/A"))
		out[0] = 0;
}

/* a number with maybe one digit behind the dot, times 10. 0 if there is none (the Xbox has no strtod) */
static int times_ten(const char **at)
{
	int value = 0, any = 0;

	for (; isdigit((unsigned char)**at); (*at)++, any = 1)
		value = value < 10000 ? value * 10 + **at - '0' : value;
	value *= 10;
	if (any && (**at == '.' || **at == ',') && isdigit((unsigned char)(*at)[1]))
	{
		value += (*at)[1] - '0';
		for (++*at; isdigit((unsigned char)**at); ++*at)
			;
	}
	return value;
}

/* "8.3 / 10", "4/5" or "83" in tenths of 10 */
static int tenths(const char *words)
{
	int value = times_ten(&words), most;

	words += strspn(words, " ");
	if (*words == '/')
	{
		words += 1 + strspn(words + 1, " ");
		most = times_ten(&words);
	}
	else
		most = value > 100 ? 1000 : 100;
	return most && value <= most ? (value * 100 + most / 2) / most : 0;
}

int about_any(const about *it)
{
	return it->words[0] || it->genre[0] || it->maker[0] || it->seller[0] || it->year[0] || it->age[0] || it->rating;
}

void about_read(about *it, const char *page)
{
	char words[40];
	int length;

	memset(it, 0, sizeof(*it));
	part(page, "title", it->title, sizeof(it->title));
	part(page, "developer", it->maker, sizeof(it->maker));
	part(page, "genre", it->genre, sizeof(it->genre));
	part(page, "overview", it->words, sizeof(it->words));
	part(page, "titleid", words, sizeof(words));
	if (strlen(words) == 8)
		it->title_id = (uint32_t)strtoul(words, 0, 16);
	/* 22 Apr 2002 */
	part(page, "publisher", it->seller, sizeof(it->seller));
	part(page, "features_general", it->features, sizeof(it->features));
	part(page, "features_online", it->online, sizeof(it->online));
	part(page, "esrb", it->age, sizeof(it->age));
	part(page, "esrb_descriptors", it->age_why, sizeof(it->age_why));
	part(page, "platform", it->platform, sizeof(it->platform));
	part(page, "exclusive", it->only, sizeof(it->only));
	part(page, "rating", words, sizeof(words));
	it->rating = tenths(words);
	part(page, "release_date", words, sizeof(words));
	snprintf(it->date, sizeof(it->date), "%.23s", words);
	length = (int)strlen(words);
	if (length >= 4 && isdigit((unsigned char)words[length - 4]) && isdigit((unsigned char)words[length - 1]))
		snprintf(it->year, sizeof(it->year), "%s", words + length - 4);
	if (!it->year[0])
		part(page, "year", it->year, sizeof(it->year));
}

/* the start of a file, 0 if there is none. To be freed */
static char *read_page(const char *path)
{
	enum { MOST = 16 * 1024 };
	uint32_t size;
	char *page;
	file from;

	if (!file_exists(path) || !(from = file_open(path)))
		return 0;
	size = file_size(from);
	size = size > MOST ? MOST : size;
	if ((page = malloc(size + 1)))
	{
		if (file_read(from, page, size))
			page[size] = 0;
		else
		{
			free(page);
			page = 0;
		}
	}
	file_close(from);
	return page;
}

void about_load(about *it, const char *folder)
{
	char path[PATH_SIZE + 40], *page;

	memset(it, 0, sizeof(*it));
	snprintf(path, sizeof(path), "%s" SLASH "_resources" SLASH "default.xml", folder);
	if ((page = read_page(path)))
		about_read(it, page);
	free(page);
}

/* what stands from here on up to end, with every row of blanks as one */
static void copy(char *out, int size, const char *at, const char *end)
{
	int length = 0;

	for (; at < end && length < size - 1; at++)
	{
		char c = isspace((unsigned char)*at) ? ' ' : *at;

		if (c != ' ' || (length && out[length - 1] != ' '))
			out[length++] = c;
	}
	while (length && out[length - 1] == ' ')
		length--;
	out[length] = 0;
}

void about_read_synopsis(about *it, const char *page)
{
	const struct { const char *key; char *out; int size; } keys[] = { { "Genre:", it->genre, sizeof(it->genre) },
		{ "Release Year:", it->year, sizeof(it->year) }, { "Developer:", it->maker, sizeof(it->maker) } };
	const char *at = page, *end;
	unsigned i;

	memset(it, 0, sizeof(*it));
	for (; *at; at = *end ? end + 1 : end)
	{
		end = at + strcspn(at, "\n");
		if (!strncmp(at, "____", 4))
		{
			copy(it->words, sizeof(it->words), end, end + strlen(end));
			return;
		}
		if (at == page)
			copy(it->title, sizeof(it->title), at, end);
		for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			if (!strncmp(at, keys[i].key, strlen(keys[i].key)))
				copy(keys[i].out, keys[i].size, at + strlen(keys[i].key), end);
	}
	/* (no line: it is not one of these) */
	memset(it, 0, sizeof(*it));
}

void about_load_synopsis(about *it, const char *path)
{
	char *page = read_page(path);

	memset(it, 0, sizeof(*it));
	if (page)
		about_read_synopsis(it, page);
	free(page);
}
