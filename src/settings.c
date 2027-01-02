/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SETTINGS.C: see settings.h */

#include "settings.h"
#include "skin.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const light_words[LIGHTS] = { "auto", "green", "orange", "red", "off" };
const char *const film_words[FILM_WAYS] = { "off", "no sound", "on" };

static const struct { const char *word; size_t place; int least, most; } numbers[] =
{
	{ "ftp", offsetof(settings, ftp), 0, 1 }, { "open_c", offsetof(settings, open_c), 0, 1 },
	{ "art", offsetof(settings, art), 0, 1 }, { "get_art", offsetof(settings, get_art), 0, 1 }, { "videos", offsetof(settings, film), 0, FILM_WAYS - 1 },
	{ "saver", offsetof(settings, saver), 0, 60 }, { "fan", offsetof(settings, fan), 0, 100 },
	{ "light", offsetof(settings, light), 0, LIGHTS - 1 }, { "net_clock", offsetof(settings, net_clock), 0, 1 }, { "update", offsetof(settings, update), 0, 1 },
	{ "zone", offsetof(settings, zone), -12 * 60, ZONE_OF_XBOX }
};
enum { NUMBERS = sizeof(numbers) / sizeof(numbers[0]) };

void settings_plain(settings *out)
{
	memset(out, 0, sizeof(*out));
	strcpy(out->password, "xbox");
	out->ftp = out->net_clock = out->art = out->update = 1;
	out->film = FILM_LOUD;
	out->saver = 5;
	out->zone = ZONE_OF_XBOX;
}

void settings_read(settings *out, char *text)
{
	char *key, *value, *end;
	int line = 0, i;

	while (next_pair(&text, &key, &value, &line))
	{
		if (!strcmp(key, "skin") && strlen(value) < sizeof(out->skin) && !strpbrk(value, "\\/:"))
			strcpy(out->skin, value);
		else if (!strcmp(key, "password") && *value && strlen(value) < sizeof(out->password))
			strcpy(out->password, value);
		for (i = 0; i < NUMBERS; i++)
			if (!strcmp(key, numbers[i].word))
			{
				long number = strtol(value, &end, 10);

				if (*value && !*end && number >= numbers[i].least && number <= numbers[i].most)
					*(int *)((char *)out + numbers[i].place) = number;
			}
	}
	/* (slower than this it gets too hot, n the clock has no zones past these) */
	if (out->fan && out->fan < 20)
		out->fan = 20;
	if (out->zone > 14 * 60)
		out->zone = ZONE_OF_XBOX;
}

int settings_write(const settings *from, char *text, int size)
{
	int at = snprintf(text, size, "skin = %s\r\npassword = %s\r\n", from->skin, from->password), i;

	for (i = 0; i < NUMBERS && at < size; i++)
		at += snprintf(text + at, size - at, "%s = %d\r\n", numbers[i].word, *(const int *)((const char *)from + numbers[i].place));
	return at;
}
