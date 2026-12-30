/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SKIN.C: see skin.h */

#include "skin.h"
#include "pottery.h"

#include <ctype.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

skin dress;

static const char *const shelf_words[SHELVES] = { "recent", "favourites", "everything", "games", "emulators", "homebrew", "openbor", "apps" };
static const char *const border_words[BORDERS] = { "waves", "leaves", "rays", "meander", "tongues", "dots", "teeth", "lotus" };
static const char *const pot_words[POTS] = { "amphora", "cup", "jug", "mixer", "oil" };
static const struct { const char *word; size_t place; } colors[] =
{
	{ "glaze", offsetof(skin, glaze) }, { "clay", offsetof(skin, clay) }, { "foot", offsetof(skin, foot) },
	{ "light", offsetof(skin, light) }, { "shade", offsetof(skin, shade) }, { "ink", offsetof(skin, ink) },
	{ "pick", offsetof(skin, pick) }, { "red", offsetof(skin, red) }, { "quiet", offsetof(skin, quiet) },
	{ "clay_red", offsetof(skin, clay_red) }, { "clay_quiet", offsetof(skin, clay_quiet) },
	{ "clay_words", offsetof(skin, clay_words) }, { "foot_words", offsetof(skin, foot_words) }, { "eye", offsetof(skin, eye) }
};
static const struct { const char *word; size_t place; } switches[] =
{
	{ "flip", offsetof(skin, flip) }, { "grain", offsetof(skin, grain) }, { "lines", offsetof(skin, lines) }, { "vine", offsetof(skin, vine) }
};
#define COUNT(list) ((int)(sizeof(list) / sizeof((list)[0])))

int next_pair(char **at, char **key, char **value, int *line)
{
	while (**at)
	{
		char *start = *at, *end = start + strcspn(start, "\r\n"), *is;

		*at = end;
		if (**at == '\r')
			*(*at)++ = 0;
		if (**at == '\n')
			*(*at)++ = 0;
		++*line;
		while (*start == ' ' || *start == '\t')
			start++;
		if (!*start || *start == '#' || start >= end)
			continue;
		*key = start;
		if ((is = strchr(start, '=')))
			*is++ = 0;
		else
			is = end;
		for (end = start + strlen(start); end > start && isspace((unsigned char)end[-1]); )
			*--end = 0;
		while (*is == ' ' || *is == '\t')
			is++;
		for (end = is + strlen(is); end > is && isspace((unsigned char)end[-1]); )
			*--end = 0;
		*value = is;
		return 1;
	}
	return 0;
}

void skin_plain(skin *out)
{
	static const skin clay =
	{
		.name = "clay", .by = "pharos",
		.glaze = 0x1D1512, .clay = 0xC8723F, .foot = 0x120C0A, .light = 0xF1E4CB, .shade = 0xC9AE8E, .ink = 0x1E1512,
		.pick = 0xE58B4E, .red = 0x8E2F1F, .quiet = 0xA88B76, .clay_red = 0x5E1A10, .clay_quiet = 0x4A2A1A,
		.clay_words = 0x1E1512, .foot_words = 0xF1E4CB, .eye = 0xF1E4CB,
		.borders = { BORDER_WAVES, BORDER_LEAVES, BORDER_RAYS, BORDER_MEANDER, BORDER_TONGUES, BORDER_DOTS, BORDER_TEETH, BORDER_LOTUS },
		.pots = { POT_AMPHORA, POT_CUP, POT_JUG, POT_MIXER, POT_OIL },
		.grain = 1, .lines = 1, .vine = 1
	};
	int i;

	*out = clay;
	for (i = 0; i < SHELVES; i++)
		strcpy(out->words[i], shelf_words[i]);
}

/* which of these it is, -1 for none */
static int one_of(const char *word, const char *const *list, int count)
{
	int i;

	for (i = 0; i < count && strcmp(word, list[i]); i++)
		;
	return i < count ? i : -1;
}

/* what is wrong with it, or 0 */
static const char *take(skin *out, const char *key, const char *value)
{
	const char *dot = strchr(key, '.');
	int i, shelf, what;

	for (i = 0; i < COUNT(colors); i++)
		if (!strcmp(key, colors[i].word))
		{
			char *end;
			uint32_t color;

			value += *value == '#';
			color = strtoul(value, &end, 16);
			if (strlen(value) != 6 || *end)
				return "a color is 6 letters like C8723F";
			*(uint32_t *)((char *)out + colors[i].place) = color;
			return 0;
		}
	for (i = 0; i < COUNT(switches); i++)
		if (!strcmp(key, switches[i].word))
		{
			if (strcmp(value, "yes") && strcmp(value, "no"))
				return "thats yes or no";
			*(int *)((char *)out + switches[i].place) = value[0] == 'y';
			return 0;
		}
	if (!strcmp(key, "name") || !strcmp(key, "by"))
	{
		snprintf(key[0] == 'n' ? out->name : out->by, SKIN_WORD, "%s", value);
		return 0;
	}
	if (!dot)
		return "i dont know that word";
	shelf = one_of(dot + 1, shelf_words, SHELVES);
	if (shelf < 0)
		return "i dont know that shelf";
	if (!strncmp(key, "border.", 7))
	{
		if ((what = one_of(value, border_words, BORDERS)) < 0)
			return "i dont know that border";
		out->borders[shelf] = what;
	}
	else if (!strncmp(key, "words.", 6))
	{
		if (!*value)
			return "it needs some words";
		snprintf(out->words[shelf], SKIN_WORD, "%s", value);
	}
	else if (!strncmp(key, "pot.", 4))
	{
		if (shelf < SHELF_KIND)
			return "only games, emulators, homebrew, openbor n apps have a pot";
		if ((what = one_of(value, pot_words, POTS)) < 0)
			return "i dont know that pot";
		out->pots[shelf - SHELF_KIND] = what;
	}
	else
		return "i dont know that word";
	return 0;
}

void skin_read(skin *out, char *text, char *wrong, int size)
{
	char *key, *value;
	int line = 0;

	wrong[0] = 0;
	/* (the mark windows puts at the start of a text) */
	if (!strncmp(text, "\xEF\xBB\xBF", 3))
		text += 3;
	while (next_pair(&text, &key, &value, &line))
	{
		const char *why = take(out, key, value);

		/* the first one is enough, one at a time they get fixed */
		if (why && !wrong[0])
			snprintf(wrong, size, "line %d, %.16s: %s", line, key, why);
	}
}

static void drop_sprite(sprite *one)
{
	free(one->pixels);
	memset(one, 0, sizeof(*one));
}

static void drop_pictures(skin *of)
{
	int i;

	drop_sprite(&of->back);
	drop_sprite(&of->logo);
	drop_sprite(&of->row);
	drop_sprite(&of->frame);
	for (i = 0; i < SHELVES; i++)
		drop_sprite(&of->backs[i]);
	for (i = 0; i < KINDS; i++)
		drop_sprite(&of->things[i]);
}

int skin_load(const char *folder, sprite_load load, char *wrong, int size)
{
	static char text[8192];
	static skin next;
	char path[PATH_SIZE + 40];
	file in;
	uint32_t length;
	int i, k;

	wrong[0] = 0;
	skin_plain(&next);
	if (folder)
	{
		struct { const char *front, *shelf; sprite *to; int wide, high; } list[4 + SHELVES + KINDS] =
		{
			{ "back", 0, &next.back, 640, 480 }, { "logo", 0, &next.logo, 320, 64 },
			{ "row", 0, &next.row, 340, 27 }, { "frame", 0, &next.frame, 240, 330 }
		};

		snprintf(path, sizeof(path), "%s" SLASH "skin.txt", folder);
		if (!(in = file_open(path)))
			return 0;
		length = file_size(in);
		length = length < sizeof(text) ? length : sizeof(text) - 1;
		k = file_read(in, text, length);
		file_close(in);
		if (!k)
			return 0;
		text[length] = 0;
		skin_read(&next, text, wrong, size);
		for (i = 0; i < SHELVES; i++)
		{
			list[4 + i].front = "back_", list[4 + i].shelf = shelf_words[i], list[4 + i].to = &next.backs[i];
			list[4 + i].wide = 640, list[4 + i].high = 480;
		}
		for (i = 0; i < KINDS; i++)
		{
			list[4 + SHELVES + i].front = "pot_", list[4 + SHELVES + i].shelf = shelf_words[SHELF_KIND + i];
			list[4 + SHELVES + i].to = &next.things[i], list[4 + SHELVES + i].wide = 240, list[4 + SHELVES + i].high = 300;
		}
		for (i = 0; i < COUNT(list); i++)
		{
			char why[60] = "";

			snprintf(path, sizeof(path), "%s" SLASH "%s%s.png", folder, list[i].front, list[i].shelf ? list[i].shelf : "");
			if (!file_exists(path))
				continue;
			if (!load(path, list[i].to, why, sizeof(why)))
				memset(list[i].to, 0, sizeof(sprite));
			else if (list[i].to->wide > list[i].wide || list[i].to->high > list[i].high)
			{
				snprintf(why, sizeof(why), "its %dx%d, %dx%d is the most", list[i].to->wide, list[i].to->high, list[i].wide, list[i].high);
				drop_sprite(list[i].to);
			}
			if (why[0] && !wrong[0])
				snprintf(wrong, size, "%s%s.png: %s", list[i].front, list[i].shelf ? list[i].shelf : "", why);
		}
	}
	drop_pictures(&dress);
	dress = next;
	memset(&next, 0, sizeof(next));
	return 1;
}
