/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

EXTRAS.H: files a patch needs next to it (a config file, a .zip with some): what
is in the .zip, where they can go, and putting them there. fetch.h gets them. */

#ifndef EXTRAS_H
#define EXTRAS_H

#include "recomp.h"

enum { PLACES = 512, PLACE_NAME = 44, GOT = 256, GOT_NAME = 160 };

/* a folder of the game, or of a drive */
typedef struct { char name[PLACE_NAME]; int folder; } place;

/* where the browser is. inside: in the game's image, path is "" for its main
folder. If not: a path like E:\Games, or "" for all the drives */
typedef struct
{
	const recomp_install *install;
	int inside;
	char path[PATH_SIZE];
	place row[PLACES];
	int rows, folders;		/* the folders come first */
} places;

/* starts in the folder where the game has a file with that name, else in its main one */
int places_start(places *at, const recomp_install *install, const char *name);
int places_look(places *at);
int places_open(places *at, int row);
/* 0 when there is nothing above it */
int places_up(places *at);

/* what was fetched: one file, or what is in a .zip */
typedef struct
{
	char path[PATH_SIZE];
	int zip, count, left_out;		/* left_out: names the console cannot have, or too many */
	struct { char name[GOT_NAME]; uint32_t size; } file[GOT];
} extras_got;

/* name: what the one file is called. 0 if it cannot be read */
int extras_open(extras_got *got, const char *path, const char *name);
/* the name at the end of a link, the way a file on the console can be called */
void extras_name(char *to, int size, const char *link);
/* the name to look for in the game: it goes where the game has one like it. "" if
a .zip has folders of its own */
const char *extras_like(const extras_got *got, int which);
/* which: one of them, or -1 for all but pictures and readmes. In an image it goes
in with the patches: until then it is in a folder next to it. A file that is
there gets .old behind its name */
int extras_put(const extras_got *got, int which, const places *at, progress_call progress);

#endif
