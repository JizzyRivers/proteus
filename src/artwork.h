/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ARTWORK.H: which pack of Rocky5's artwork server (xbmc4gamers.co.uk) is for which game, n
putting one next to it. What is there already is never touched. Nothing in here knows about
the Xbox or the net: artist.h gets the files for it. */

#ifndef ARTWORK_H
#define ARTWORK_H

#include <stdint.h>

#define ARTWORK_SITE "https://www.xbmc4gamers.co.uk/xbox/artwork/"
enum { ARTWORK_ROWS = 4000, ARTWORK_TITLE = 41 };

typedef struct
{
	int count;
	char *text;			/* freed by artwork_free */
	struct { uint32_t id; const char *name; } row[ARTWORK_ROWS];	/* ntsc\halo - combat evolved */
} artwork;

/* its list. 0: that is not one. The text is its own after this, either way */
int artwork_read(artwork *all, char *text);
void artwork_free(artwork *all);
/* who an xbe says that it is. 0 if it is none */
int artwork_who(const char *xbe, uint32_t *id, char title[ARTWORK_TITLE]);
/* the row for it, -1 when there is none or nobody can be sure */
int artwork_find(const artwork *all, uint32_t id, const char *folder, const char *title);
/* the link of its pack */
int artwork_link(const artwork *all, int row, char *link, int size);
/* 1 when there is no art of this kind next to the game yet */
int artwork_missing(const char *folder);
/* the pack goes next to the game, all of it or nothing. 0 or why not */
const char *artwork_put(const char *zip, const char *folder);

#endif
