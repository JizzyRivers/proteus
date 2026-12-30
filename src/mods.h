/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MODS.H: what can be put in a game, for the mods menu of Pharos: DX n other versions out of
the recomps folder, patches, n trainers. patches.h does it all, here it gets a thread of its
own, so the screen goes on. One thing at a time: while mods.busy nobody else touches mods_sheet. */

#ifndef MODS_H
#define MODS_H

#include "patches.h"

#define MODS_RECOMPS "D:\\recomps"
#define MODS_PATCHES "D:\\patches"
#define MODS_TRAINERS "D:\\trainers"

enum { MODS_OPEN, MODS_APPLY, MODS_JAY, MODS_NEWER };

typedef struct
{
	volatile int busy;		/* its thread is at work */
	volatile int done;		/* it is through: words, n was it good. Whoever saw it makes it 0 */
	volatile long stop;
	int what, can_stop, percent;		/* -1: no idea how far */
	const char *step;		/* what it is doing */
	char name[60];			/* n with what */
	int good;
	char words[100];		/* "": nothing to say */
	int count;				/* how many patches there are in all */
	int update;				/* the game has a title update on the drive, that can be patched too */
} mods_state;

extern mods_state mods;
extern patch_sheet mods_sheet;

/* folder, name: the game, for MODS_OPEN. update: not the game but its title update. 0: it is busy */
int mods_go(int what, const char *folder, const char *name, int update);
/* are the switches something else than what is in the game now? */
int mods_changed(void);
/* with every button: for the random numbers https needs */
void mods_stir(void);

#endif
