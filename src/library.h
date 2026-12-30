/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LIBRARY.H: everything on the drives that can be started: games, emulators,
homebrew and so on. It finds them, keeps the list for the next start, and knows
the favourites and what was played last. Nothing in here knows about the Xbox. */

#ifndef LIBRARY_H
#define LIBRARY_H

#include "files.h"

#include <stdint.h>

enum { PROGRAMS = 4096, PROGRAM_LETTERS = 512 * 1024, RECENT = 24 };

enum { KIND_GAME, KIND_EMULATOR, KIND_HOMEBREW, KIND_OPENBOR, KIND_APP, KINDS };
/* what can be looked at: these, and then one for every kind */
enum { SHELF_RECENT, SHELF_FAVOURITES, SHELF_ALL, SHELF_KIND, SHELVES = SHELF_KIND + KINDS };

typedef struct
{
	const char *folder, *name;	/* F:\\Games\\That One (Usa), That One */
	uint8_t kind, favourite;
	uint8_t recent;			/* 1: the last one that was started, 0: not one of the last */
} program;

typedef struct
{
	program list[PROGRAMS];		/* by name */
	int count, full;
	/* the shelf that is looked at: numbers in list */
	uint16_t shown[PROGRAMS];
	int shown_count;
	uint32_t used;
	char letters[PROGRAM_LETTERS];
} library;

/* all of these folders on one drive, like "F:". stopped is set when progress said stop.
sure: only those with a default.xbe in it. That takes the drive 10 ms for each, so
without it every folder is in, and library_check and library_drop do the rest later */
void library_begin(library *all);
void library_look(library *all, const char *drive, int sure, progress_call progress, int *stopped);
/* one more, when it is not one of those: folder is what starts it */
void library_add(library *all, const char *folder, const char *name, int kind);
void library_finish(library *all);
/* is there something to start in it? It only reads, so another thread can ask */
int library_check(const library *all, int which);
/* takes out the ones that gone is not 0 for, a byte for each. How many. shown is
of no use after it, until library_show */
int library_drop(library *all, const uint8_t *gone);

/* the list of the last time: 0 if there is none that can be used */
int library_load(library *all, const char *path);
int library_save(const library *all, const char *path);

/* one file for both: the favourites, and the last ones played in that order */
void library_load_marks(library *all, const char *path);
int library_save_marks(const library *all, const char *path);
void library_played(library *all, int which);

/* fills shown. search: only names with this in it, "" for all */
void library_show(library *all, int shelf, const char *search);
/* the row of the next name with another letter, up (-1) or down (1) */
int library_letter(const library *all, int row, int way);

/* the name to show for the folder's own: no region, no Xbox_Xbrew_ */
void library_name(char *name, int size, const char *folder);

#endif
