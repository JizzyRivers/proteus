/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SKIN.H: how pharos looks. A skin is a folder with a skin.txt in it, n pictures if it
wants some. Everything it does not say stays like the clay one. docs/SKINS.md */

#ifndef SKIN_H
#define SKIN_H

#include "library.h"

#include <stdint.h>

enum { SKIN_WORD = 24, SKINS = 40 };

/* a picture w holes: 8 bits how solid, then r, g, b */
typedef struct { uint32_t *pixels; int wide, high; } sprite;

typedef struct
{
	char name[SKIN_WORD], by[SKIN_WORD];
	/* the colors */
	uint32_t glaze, clay, foot, light, shade, ink, pick, red, quiet, clay_words, clay_red, clay_quiet, foot_words, eye;
	int borders[SHELVES], pots[KINDS];
	char words[SHELVES][SKIN_WORD];
	int flip;			/* the list is on the right */
	int grain, lines, vine;		/* 0: without */
	/* the pictures, pixels 0 when there is none. They go by their file names */
	sprite back, backs[SHELVES], logo, row, frame, things[KINDS];
} skin;

extern skin dress;

/* gives malloc'd pixels, or 0. It says why in why */
typedef int (*sprite_load)(const char *path, sprite *out, char *why, int size);

/* folder 0: the clay one. what it did not understand is in wrong ("" if all is fine),
the rest of the skin counts anyway. 0: there is no skin.txt, then nothing changes */
int skin_load(const char *folder, sprite_load load, char *wrong, int size);
/* only the text of one, without the pictures (n not into dress) */
void skin_plain(skin *out);
void skin_read(skin *out, char *text, char *wrong, int size);

/* the lines "word = value" of a text, one at a time. It cuts the text up. # begins a
remark, only at the start of a line. line counts them. 0: that was the last one */
int next_pair(char **at, char **key, char **value, int *line);

#endif
