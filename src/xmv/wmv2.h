/* SPDX-License-Identifier: LGPL-2.1-or-later

WMV2.H: Windows Media Video 8 the way it is in the xmv files of the Xbox: words
of 32 bits the other way round, n its settings in front of the first picture. */

#ifndef XMV_WMV2_H
#define XMV_WMV2_H

#include <stdint.h>

enum { WMV2_SPARE = 4096 };	/* bytes of 0 that have to be behind a picture's own */

typedef struct wmv2 wmv2;

/* 0: out of memory, or nothing that big */
wmv2 *wmv2_open(int wide, int high);
void wmv2_close(wmv2 *it);
/* the 4 bytes in front of a picture that can have any */
void wmv2_setup(wmv2 *it, uint32_t settings);
/* can it begin with this one? */
int wmv2_is_whole(const uint32_t *data);
/* the next one. 0 if it was broken: it shows what there was of it */
int wmv2_picture(wmv2 *it, const uint32_t *data, uint32_t size);
/* what there is now: brightness, n the two colors at half the size */
const uint8_t *wmv2_plane(const wmv2 *it, int which, int *stride);

#endif
