/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILMS.H: which video goes with which game. Next to the game itself, or in the folder of the
Dragon dashboard, that has a lot of them: a folder for each, w FolderArt.xmv n most of the time
a default.cfg that says what it starts. Nothing in here knows about the Xbox. */

#ifndef FILMS_H
#define FILMS_H

#include "files.h"
#include "library.h"

enum { FILMS = 6000, FILM_LETTERS = 768 * 1024 };

typedef struct
{
	const char *folder;	/* where the video is, n its file */
	const char *starts;	/* the folder of what it is for, "" when that is not known */
	const char *name;	/* only the letters n digits of it, small */
	uint8_t kind;		/* KIND_, or KINDS for no idea */
} film;

typedef struct
{
	film list[FILMS];
	int count, full;
	uint32_t used;
	char letters[FILM_LETTERS];
} films;

void films_begin(films *all);
/* everything in this folder n the ones in it, like "F:\\Apps\\Dragon\\- Dragon Media". It takes a while: a folder is 10 ms.
stopped is set when progress said stop */
void films_look(films *all, const char *root, progress_call progress, int *stopped);
/* the list of the last time: 0 if there is none that can be used */
int films_load(films *all, const char *path);
int films_save(const films *all, const char *path);
/* the one for this folder. all can be 0: only what is next to it. 0 if there is none */
int films_find(const films *all, const char *folder, int kind, char *path, int size);

#endif
