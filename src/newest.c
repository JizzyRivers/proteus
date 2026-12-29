/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

NEWEST.C: see newest.h */

#include "newest.h"

#include <string.h>

/* digits with single dots between them: 10, 0.5, 1.2.3. How long it is, 0 for anything else */
static int version_length(const char *text)
{
	int i, digits = 0;

	for (i = 0; i < NEWEST_VERSION; i++)
	{
		if (text[i] >= '0' && text[i] <= '9')
		{
			/* (more digits would not fit in a number) */
			if (++digits > 6)
				return 0;
		}
		else if (text[i] == '.' && digits)
			digits = 0;
		else
			break;
	}
	return digits && i < NEWEST_VERSION ? i : 0;
}

/* the next number of a version, 0 when there are no more: 1.0 is 1 */
static int next_number(const char **text, const char *end)
{
	int number = 0;

	for (; *text < end && **text != '.'; ++*text)
		number = number * 10 + **text - '0';
	if (*text < end)
		++*text;
	return number;
}

static int is_newer(const char *one, int one_length, const char *two, int two_length)
{
	const char *one_end = one + one_length, *two_end = two + two_length;

	while (one < one_end || two < two_end)
	{
		int a = next_number(&one, one_end), b = next_number(&two, two_end);

		if (a != b)
			return a > b;
	}
	return 0;
}

int newest_find(const char *answer, const char *name, const char *mine, char version[NEWEST_VERSION])
{
	size_t length = strlen(name);
	int its, my = version_length(mine);
	const char *line, *end;

	version[0] = 0;
	/* (somebody's own version 3b: nothing to compare it with) */
	if (!length || !my || mine[my])
		return 0;
	for (line = answer; line; line = end ? end + 1 : 0)
	{
		end = strchr(line, '\n');
		if (strncmp(line, name, length) || line[length] != '\t')
			continue;
		line += length + 1;
		its = version_length(line);
		/* (a line that is cut off has no end) */
		if (!end || !its || !strchr("\t\r\n", line[its]) || !is_newer(line, its, mine, my))
			return 0;
		memcpy(version, line, (size_t)its);
		version[its] = 0;
		return 1;
	}
	return 0;
}

int newest_newer(const char *one, const char *two)
{
	int first = version_length(one), second = version_length(two);

	return first && !one[first] && is_newer(one, first, two, two[second] ? 0 : second);
}
