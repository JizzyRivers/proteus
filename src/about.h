/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ABOUT.H: what a game's _resources\\default.xml says about it. Many collections
have these; everything is "" or 0 when there is none. */

#ifndef ABOUT_H
#define ABOUT_H

#include <stdint.h>

typedef struct
{
	char title[64], maker[48], genre[64], year[8], words[600];
	uint32_t title_id;
} about;

void about_read(about *it, const char *page);
/* the one of a program in this folder */
void about_load(about *it, const char *folder);
/* the other kind, of a game in an emulator: a title, lines like "Genre: Arcade", ____ and the words */
void about_read_synopsis(about *it, const char *page);
void about_load_synopsis(about *it, const char *path);

#endif
