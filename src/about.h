/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ABOUT.H: what a game's _resources\\default.xml says about it. Many collections
have these; everything is "" or 0 when there is none. */

#ifndef ABOUT_H
#define ABOUT_H

#include <stdint.h>

typedef struct
{
	char title[64], maker[48], genre[64], year[8], words[1600];
	/* publisher, what it has alone n online, when it came out, E or T or M with why, what it ran on */
	char seller[48], features[120], online[120], date[24], age[8], age_why[120], platform[32], only[8];
	int rating;			/* 83: 8.3 of 10. 0: it does not say */
	uint32_t title_id;
} about;

void about_read(about *it, const char *page);
/* is there more than a title? */
int about_any(const about *it);
/* the one of a program in this folder */
void about_load(about *it, const char *folder);
/* the other kind, of a game in an emulator: a title, lines like "Genre: Arcade", ____ and the words */
void about_read_synopsis(about *it, const char *page);
void about_load_synopsis(about *it, const char *path);

#endif
