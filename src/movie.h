/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MOVIE.H: plays one video over n over, in a thread of its own. Whoever paints asks for
the picture of this moment n never waits for it. */

#ifndef MOVIE_H
#define MOVIE_H

#include <stdint.h>

enum { MOVIE_WIDE = 480, MOVIE_HIGH = 350 };	/* never bigger than this */

/* this one from now on, in the shape it has, as big as fits. The same again changes nothing, "" is none */
void movie_want(const char *path, int most_wide, int most_high, int loud);
/* what it shows now: 0 when theres nothing (yet). Good till it is asked again */
const uint32_t *movie_picture(int *wide, int *high);
/* before something else starts: no drive n no sound after it */
void movie_end(void);
/* it has a file open */
extern volatile int movie_busy;

#endif
