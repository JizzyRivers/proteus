/* SPDX-License-Identifier: LGPL-2.1-or-later

TRANSFORM.C: 8x8 numbers into 8x8 dots, to the last bit like FFmpeg's wmv2dsp.c */

#include "inside.h"

enum { W0 = 2048, W1 = 2841, W2 = 2676, W3 = 2408, W5 = 1609, W6 = 1108, W7 = 565 };

static inline void row(int16_t *b)
{
	int a0, a1, a2, a3, a4, a5, a6, a7, s1, s2;

	if (!(b[1] | b[2] | b[3] | b[4] | b[5] | b[6] | b[7]))
	{
		b[0] = b[1] = b[2] = b[3] = b[4] = b[5] = b[6] = b[7] = (int16_t)(b[0] * 8);
		return;
	}
	a1 = W1 * b[1] + W7 * b[7];
	a7 = W7 * b[1] - W1 * b[7];
	a5 = W5 * b[5] + W3 * b[3];
	a3 = W3 * b[5] - W5 * b[3];
	a2 = W2 * b[2] + W6 * b[6];
	a6 = W6 * b[2] - W2 * b[6];
	a0 = W0 * b[0] + W0 * b[4];
	a4 = W0 * b[0] - W0 * b[4];
	s1 = (int)(181U * (a1 - a5 + a7 - a3) + 128) >> 8;
	s2 = (int)(181U * (a1 - a5 - a7 + a3) + 128) >> 8;
	b[0] = (a0 + a2 + a1 + a5 + 128) >> 8;
	b[1] = (a4 + a6 + s1 + 128) >> 8;
	b[2] = (a4 - a6 + s2 + 128) >> 8;
	b[3] = (a0 - a2 + a7 + a3 + 128) >> 8;
	b[4] = (a0 - a2 - a7 - a3 + 128) >> 8;
	b[5] = (a4 - a6 - s2 + 128) >> 8;
	b[6] = (a4 + a6 - s1 + 128) >> 8;
	b[7] = (a0 + a2 - a1 - a5 + 128) >> 8;
}

static inline void column(const int16_t *b, int out[8])
{
	int a0, a1, a2, a3, a4, a5, a6, a7, s1, s2;

	a1 = (W1 * b[8] + W7 * b[56] + 4) >> 3;
	a7 = (W7 * b[8] - W1 * b[56] + 4) >> 3;
	a5 = (W5 * b[40] + W3 * b[24] + 4) >> 3;
	a3 = (W3 * b[40] - W5 * b[24] + 4) >> 3;
	a2 = (W2 * b[16] + W6 * b[48] + 4) >> 3;
	a6 = (W6 * b[16] - W2 * b[48] + 4) >> 3;
	a0 = (W0 * b[0] + W0 * b[32]) >> 3;
	a4 = (W0 * b[0] - W0 * b[32]) >> 3;
	s1 = (int)(181U * (a1 - a5 + a7 - a3) + 128) >> 8;
	s2 = (int)(181U * (a1 - a5 - a7 + a3) + 128) >> 8;
	out[0] = (a0 + a2 + a1 + a5 + 8192) >> 14;
	out[1] = (a4 + a6 + s1 + 8192) >> 14;
	out[2] = (a4 - a6 + s2 + 8192) >> 14;
	out[3] = (a0 - a2 + a7 + a3 + 8192) >> 14;
	out[4] = (a0 - a2 - a7 - a3 + 8192) >> 14;
	out[5] = (a4 - a6 - s2 + 8192) >> 14;
	out[6] = (a4 + a6 - s1 + 8192) >> 14;
	out[7] = (a0 + a2 - a1 - a5 + 8192) >> 14;
}

/* only the first number, the one for how bright all of it is: most blocks are like that */
static inline int is_flat(const int16_t *b, unsigned rows)
{
	return rows <= 1 && !(b[1] | b[2] | b[3] | b[4] | b[5] | b[6] | b[7]);
}

void transform_add(uint8_t *to, int stride, int16_t *block, unsigned rows)
{
	int out[8], i, k;

	if (is_flat(block, rows))
	{
		int all = (block[0] + 4) >> 3;

		for (i = 0; i < 8 && all; i++, to += stride)
			for (k = 0; k < 8; k++)
				to[k] = clip(to[k] + all);
		return;
	}
	for (i = 0; i < 8; i++)
		if (rows >> i & 1)
			row(block + i * 8);
	for (i = 0; i < 8; i++)
	{
		column(block + i, out);
		for (k = 0; k < 8; k++)
			to[i + k * stride] = clip(to[i + k * stride] + out[k]);
	}
}

void transform_put(uint8_t *to, int stride, int16_t *block, unsigned rows)
{
	int out[8], i, k;

	if (is_flat(block, rows))
	{
		uint32_t all = clip((block[0] + 4) >> 3) * 0x01010101u;

		for (i = 0; i < 8; i++, to += stride)
			memcpy(to, &all, 4), memcpy(to + 4, &all, 4);
		return;
	}
	for (i = 0; i < 8; i++)
		if (rows >> i & 1)
			row(block + i * 8);
	for (i = 0; i < 8; i++)
	{
		column(block + i, out);
		for (k = 0; k < 8; k++)
			to[i + k * stride] = clip(out[k]);
	}
}
