/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

POTTERY.H: what the painters in athens put on their pots, for pharos: borders,
tendrils n the pots themselves. Every kind of thing in the dash has its own of
each, all from the same brush. The big eyes were on real cups too. */

#ifndef POTTERY_H
#define POTTERY_H

#include "draw.h"

enum { BORDER_WAVES, BORDER_LEAVES, BORDER_RAYS, BORDER_MEANDER, BORDER_TONGUES, BORDER_DOTS, BORDER_TEETH, BORDER_LOTUS, BORDERS };
/* from the left to the right, y is its top. phase moves it, in pixels */
void border(int kind, int left, int right, int y, int high, float phase, uint32_t color);

enum { POT_AMPHORA, POT_CUP, POT_JUG, POT_MIXER, POT_OIL, POTS };
/* x, y: the middle of its foot. high: how tall. The eye on it looks at things */
void pot(int kind, float x, float y, float high, uint32_t glaze, uint32_t clay);

/* one that curls up. angle: where it goes first (0 is right, down is plus), bend
minus is to the left. grown: 0 to 1, how much of it is there already */
void tendril(float x, float y, float angle, float length, float bend, float wide, float grown, uint32_t color);
/* an eye over the top of a window, n what grows out of it all the way round */
void window(int left, int top, int right, int bottom, float grown, uint32_t color);

#endif
