/* SPDX-License-Identifier: LGPL-2.1-or-later

XMV.H: the videos of the Xbox. Pictures n sound, a packet at a time; what shows
them n when is somebody else's. Nothing in here knows about the Xbox. */

#ifndef XMV_H
#define XMV_H

#include <stdint.h>

typedef struct xmv xmv;

/* so many bytes from this place of the file, 0 when it could not */
typedef int (*xmv_read)(void *with, uint32_t at, void *to, uint32_t size);

/* 0: why says why not */
xmv *xmv_open(xmv_read read, void *with, uint32_t size, const char **why);
void xmv_close(xmv *it);
void xmv_size(const xmv *it, int *wide, int *high);
/* samples a second, 0: it has no sound that we know. block: the bytes of 64 samples */
int xmv_sound(const xmv *it, int *block);

/* the next packet. 0: that was the last one, -1: it is broken */
int xmv_packet(xmv *it);
/* its sound. Good till the next packet */
const uint8_t *xmv_packet_sound(const xmv *it, uint32_t *size);
/* the next picture in the packet: 0 when there are no more. time: when it is to be seen, in ms. whole: the video can
begin with this one. It is not worked out yet: xmv_work does that, n all of them have to be, from a whole one on */
int xmv_picture(xmv *it, uint32_t *time, int *whole);
int xmv_work(xmv *it);
/* from the beginning again */
void xmv_again(xmv *it);

/* the picture there is now, as big as this. out: 0xFFRRGGBB */
void xmv_show(const xmv *it, uint32_t *out, int wide, int high);

/* a block of sound out of these bytes: how many samples came out, left n right. 64, less at the end of some packets */
int xmv_samples(const xmv *it, const uint8_t *block, uint32_t size, int16_t out[128]);

#endif
