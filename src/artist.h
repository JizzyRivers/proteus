/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ARTIST.H: gets the pictures of games that have none, by itself, one after another
behind everything else. artwork.h knows what belongs to what. */

#ifndef ARTIST_H
#define ARTIST_H

#include "files.h"

typedef struct
{
	volatile int busy;		/* the thread is there */
	volatile int pause;		/* not now: something else needs the net or the drive */
	volatile int got, looked;	/* games that have pictures now, n how many it went over */
	volatile int news;		/* goes up when folder has got some */
	char folder[PATH_SIZE];
	const char *volatile trouble;	/* why it gave up, 0: it did not */
} artist_state;

extern artist_state artist;

/* these folders, one after another with a 0 behind each n one more at the end. It frees them. 0: it does that already */
int artist_go(char *folders);
/* this one before all the others. "": none */
void artist_first(const char *folder);
/* it ends soon, wait till busy is 0. for_good: it does not begin again either */
void artist_stop(int for_good);

#endif
