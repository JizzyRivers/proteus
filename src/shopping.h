/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHOPPING.H: the store in nomad n pharos: gets the list, one app of it, and puts that on
a drive, on a thread of its own so the screen goes on. One thing at a time: while shopping.busy nobody
else touches what is in here. */

#ifndef SHOPPING_H
#define SHOPPING_H

#include "shop.h"

enum { SHOPPING_LIST, SHOPPING_OPEN, SHOPPING_GET };
enum { SHOPPING_DRIVES = 10 };

typedef struct
{
	volatile int busy;		/* its thread is at work */
	volatile int done;		/* it is through: words, n was it good. Whoever saw it makes it 0 */
	volatile long stop;
	int what, can_stop;
	volatile int percent;	/* -1: no idea how far */
	const char *step;		/* what it is doing */
	char name[60];			/* n with what */
	int good;
	char words[120];
	shop *all;				/* 0 till there is a list */
	int chosen;				/* in all->list, for OPEN n GET */
	shop_version one;		/* of that one, after OPEN */
	char folder[PATH_SIZE];	/* where that one is, "" if it is not here */
	char cover[40];			/* a picture of it, "" if it did not come */
	/* the drives there are, n the one it goes on: the one that had the most room, unless somebody picked */
	int drives, drive;
	struct { char letter; uint32_t megabytes; } on[SHOPPING_DRIVES];
} shopping_state;

extern shopping_state shopping;

/* with_cover: get a picture of it too. 0: it is busy */
int shopping_go(int what, int chosen, int with_cover);
/* another drive for it: 1 the next one, -1 the one before */
void shopping_pick(int way);
/* stops it n waits for that: before another xbe starts */
void shopping_end(void);

#endif
