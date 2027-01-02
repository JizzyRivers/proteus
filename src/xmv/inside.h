/* SPDX-License-Identifier: LGPL-2.1-or-later

INSIDE.H: what the files in this folder share. Made after FFmpeg's wmv2dec.c,
msmpeg4dec.c and intrax8.c, see README.md */

#ifndef XMV_INSIDE_H
#define XMV_INSIDE_H

#include <stdint.h>
#include <string.h>

/* One place in a table of codes. length > 0: that was it, so many bits of this table. 0: there is no such code.
< 0: there are more bits, look with the next -length of them in the table that begins at what */
typedef struct { int16_t what; int8_t length; uint8_t run; } code;
typedef struct { uint32_t bits; int length; int what, run; } one_code;	/* bits: the first one is on top */

enum { FIRST_BITS = 9 };
/* makes a table at to, with room for size. How big it is, 0 if that is too small */
int codes_make(code *to, int size, const one_code *list, int count);

/* Bits, the first one on top, in words of 32 that are the way the Xbox has them. There have to be some
words of nothing behind the last one: it is only looked at now and then if they are over */
typedef struct { const uint32_t *word; uint32_t at, end; } bits;

static inline uint32_t bits_32(const bits *in)
{
	const uint32_t *word = in->word + (in->at >> 5);
	uint32_t by = in->at & 31;

	return by ? word[0] << by | word[1] >> (32 - by) : word[0];
}

/* 1 to 32 */
static inline uint32_t bits_get(bits *in, int count)
{
	uint32_t value = bits_32(in) >> (32 - count);

	in->at += count;
	return value;
}

static inline int bits_one(bits *in)
{
	int value = in->word[in->at >> 5] >> (31 - (in->at & 31)) & 1;

	in->at++;
	return value;
}

static inline int bits_left(const bits *in) { return (int)(in->end - in->at); }

/* 0, 10 or 11 */
static inline int bits_012(bits *in) { return bits_one(in) ? bits_one(in) + 1 : 0; }

static inline const code *bits_code(bits *in, const code *table)
{
	uint32_t next = bits_32(in);
	const code *it = &table[next >> (32 - FIRST_BITS)];
	int count = FIRST_BITS;

	while (it->length < 0)
	{
		next <<= count;
		in->at += count;
		count = -it->length;
		it = &table[it->what + (next >> (32 - count))];
	}
	in->at += it->length;
	return it;
}

static inline uint8_t clip(int value) { return (unsigned)value < 256 ? (uint8_t)value : value < 0 ? 0 : 255; }

/* block is not the same after it. rows: a bit for each one that is not only nothing */
void transform_add(uint8_t *to, int stride, int16_t *block, unsigned rows);
void transform_put(uint8_t *to, int stride, int16_t *block, unsigned rows);

/* the other kind of whole picture. quant: of the picture. 0 if it is broken */
typedef struct { uint8_t *plane[3]; int stride[3], across, down; } picture;	/* across, down: in pieces of 16 */
int x8_picture(const picture *to, bits *in, int quant, int smooth);

#endif
