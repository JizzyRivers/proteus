/* SPDX-License-Identifier: LGPL-2.1-or-later

WMV2.C: see wmv2.h. Made after FFmpeg 6.1: wmv2dec.c, msmpeg4dec.c, msmpeg4.c,
wmv2dsp.c, simple_idct.c n the parts of mpegvideo they use. Copyright (c) 2700-2001
Fabrice Bellard, (c) 2002-2004 Michael Niedermayer, (c) 2002 the FFmpeg project.
It gives the same pictures to the last bit (test/xmv.py) */

#include "wmv2.h"
#include "inside.h"
#include "tables.h"

#include <stdlib.h>

enum { RUNS = 6, ESCAPE_RUN = 66, MOVES = 1099, BRIGHT_MOST = 119 };

static struct
{
	int ready;
	code run[RUNS][1500], inter[3][2700], intra[600], dc[2][2][1500], move[2][4200];
	uint8_t most_level[RUNS][2][65], most_run[RUNS][2][65];	/* by run, by level: the biggest one that has a code */
} t;

typedef uint32_t __attribute__((may_alias, aligned(1))) four;	/* 4 dots at once, anywhere */
typedef struct { int16_t x, y; } move;
/* what the blocks next to it have to know of one: the brightness n the first row n column */
typedef struct { int16_t dc, left[8], top[8]; } edge;

struct wmv2
{
	picture frame[2];
	int now;			/* which one of them is shown */
	int wide, high, across, down;
	/* from the settings */
	int spline_bit, smooth, split_bit, whole_bit, choose_bit, table_bit, rows;
	/* of this picture */
	int inter_picture, quant, spline, soft, split_each, split, table_each, table, table_color, dc_table, move_table, cbp_table;
	int level_bits, run_bits, scale, scale_color;
	uint32_t part, part_color;	/* 2^32 / scale */
	bits in;
	move *moves;			/* a row more, n a column on both sides */
	edge *edges[3];
	uint8_t *coded, *skipped, *was_intra;
	int edge_stride, move_stride;
};

/* ---------- the tables */

static int pairs(code *to, int size, const uint32_t (*from)[2], int count)
{
	one_code list[128];
	int i;

	for (i = 0; i < count; i++)
		list[i] = (one_code){ from[i][1] ? from[i][0] << (32 - from[i][1]) : 0, (int)from[i][1], i, 0 };
	return codes_make(to, size, list, count);
}

static int make_tables(void)
{
	static const struct { const uint16_t (*code)[2]; const int8_t *run, *level; int count, last; } runs[RUNS] =
	{
		{ rl0_vlc, rl0_run, rl0_level, 132, 85 }, { rl2_vlc, rl2_run, rl2_level, 185, 119 }, { rl3_vlc, rl3_run, rl3_level, 102, 67 },
		{ rl1_vlc, rl1_run, rl1_level, 148, 81 }, { rl4_vlc, rl4_run, rl4_level, 168, 99 }, { rl5_vlc, rl5_run, rl5_level, 102, 58 }
	};
	static one_code list[MOVES + 1];
	int i, k, good = 1;

	if (t.ready)
		return 1;
	for (i = 0; i < RUNS; i++)
	{
		for (k = 0; k <= runs[i].count; k++)
		{
			int length = runs[i].code[k][1], last = k >= runs[i].last, run, level;

			list[k] = (one_code){ (uint32_t)runs[i].code[k][0] << (32 - length), length, 0, ESCAPE_RUN };
			if (k == runs[i].count)
				break;
			run = runs[i].run[k], level = runs[i].level[k];
			list[k].what = level, list[k].run = run + 1 + last * 192;
			if (level > t.most_level[i][last][run])
				t.most_level[i][last][run] = (uint8_t)level;
			if (run > t.most_run[i][last][level])
				t.most_run[i][last][level] = (uint8_t)run;
		}
		good &= !!codes_make(t.run[i], sizeof(t.run[i]) / sizeof(code), list, runs[i].count + 1);
	}
	for (i = 0; i < 2; i++)
	{
		const uint16_t *bits = i ? motion1_code : motion0_code;
		const uint8_t *length = i ? motion1_bits : motion0_bits;

		for (k = 0; k <= MOVES; k++)
			list[k] = (one_code){ (uint32_t)bits[k] << (32 - length[k]), length[k], k, 0 };
		good &= !!codes_make(t.move[i], sizeof(t.move[i]) / sizeof(code), list, MOVES + 1);
	}
	for (k = 0; k < 64; k++)
		list[k] = (one_code){ (uint32_t)intra_cbp[k][0] << (32 - intra_cbp[k][1]), intra_cbp[k][1], k, 0 };
	good &= !!codes_make(t.intra, sizeof(t.intra) / sizeof(code), list, 64);
	good &= !!pairs(t.inter[0], 2700, inter1, 128) && !!pairs(t.inter[1], 2700, inter2, 128) && !!pairs(t.inter[2], 2700, inter3, 128);
	good &= !!pairs(t.dc[0][0], 1500, dc0_luma, 120) && !!pairs(t.dc[0][1], 1500, dc0_chroma, 120);
	good &= !!pairs(t.dc[1][0], 1500, dc1_luma, 120) && !!pairs(t.dc[1][1], 1500, dc1_chroma, 120);
	return t.ready = good;
}

/* ---------- open n close */

wmv2 *wmv2_open(int wide, int high)
{
	wmv2 *it;
	int i, k, across = (wide + 15) >> 4, down = (high + 15) >> 4, pieces = across * down;

	if (wide < 16 || high < 16 || wide > 1024 || high > 1024 || !make_tables() || !(it = calloc(1, sizeof(*it))))
		return 0;
	it->wide = wide, it->high = high, it->across = across, it->down = down;
	it->rows = down;
	it->move_stride = across + 2;
	it->edge_stride = across * 2 + 1;
	for (i = 0; i < 2; i++)
	{
		picture *one = &it->frame[i];

		one->across = across, one->down = down;
		one->stride[0] = across * 16, one->stride[1] = one->stride[2] = across * 8;
		if ((one->plane[0] = malloc(pieces * 384)))
		{
			one->plane[1] = one->plane[0] + pieces * 256;
			one->plane[2] = one->plane[1] + pieces * 64;
			memset(one->plane[0], 0, pieces * 256);
			memset(one->plane[1], 128, pieces * 128);
		}
	}
	it->moves = calloc((down + 1) * it->move_stride, sizeof(move));
	it->coded = calloc((down * 2 + 1) * it->edge_stride, 1);
	it->skipped = calloc(pieces, 1);
	it->was_intra = malloc(pieces);
	for (i = 0; i < 3; i++)
	{
		int count = i ? (down + 1) * (across + 1) : (down * 2 + 1) * it->edge_stride;

		if ((it->edges[i] = calloc(count, sizeof(edge))))
			for (k = 0; k < count; k++)
				it->edges[i][k].dc = 1024;
	}
	if (!it->frame[0].plane[0] || !it->frame[1].plane[0] || !it->moves || !it->coded || !it->skipped || !it->was_intra
		|| !it->edges[0] || !it->edges[1] || !it->edges[2])
	{
		wmv2_close(it);
		return 0;
	}
	memset(it->was_intra, 1, pieces);
	return it;
}

void wmv2_close(wmv2 *it)
{
	int i;

	if (!it)
		return;
	for (i = 0; i < 2; i++)
		free(it->frame[i].plane[0]);
	for (i = 0; i < 3; i++)
		free(it->edges[i]);
	free(it->moves);
	free(it->coded);
	free(it->skipped);
	free(it->was_intra);
	free(it);
}

void wmv2_setup(wmv2 *it, uint32_t settings)
{
	int slices = settings >> 6 & 7;

	it->spline_bit = settings & 1;
	it->smooth = settings >> 1 & 1;
	it->split_bit = settings >> 2 & 1;
	it->whole_bit = settings >> 3 & 1;
	it->choose_bit = settings >> 4 & 1;
	it->table_bit = settings >> 5 & 1;
	it->rows = slices && it->down / slices ? it->down / slices : it->down;
}

int wmv2_is_whole(const uint32_t *data) { return !(data[0] >> 31); }

const uint8_t *wmv2_plane(const wmv2 *it, int which, int *stride)
{
	*stride = it->frame[it->now].stride[which];
	return it->frame[it->now].plane[which];
}

/* ---------- one block of 8x8 */

/* the numbers of one block, each one at its place. first: where they begin, one before it. 0 when it is broken */
static int numbers(wmv2 *it, int16_t *block, unsigned *rows, int table, const uint8_t *scan, int at, int times, int plus)
{
	bits *in = &it->in;
	const code *codes = t.run[table];

	for (;;)
	{
		const code *one = bits_code(in, codes);
		int level = one->what, run = one->run, last;

		if (!one->length)
			return 0;
		if (level)
		{
			at += run;
			level = level * times + plus;
			if (bits_one(in))
				level = -level;
		}
		else if (bits_one(in))
		{
			/* like the code that comes now, but more of it */
			one = bits_code(in, codes);
			if (!one->length || !one->what)
				return 0;
			run = one->run;
			at += run;
			level = (one->what + t.most_level[table][run >> 7][(run - 1) & 63]) * times + plus;
			if (bits_one(in))
				level = -level;
		}
		else if (bits_one(in))
		{
			/* like it, but further on */
			one = bits_code(in, codes);
			if (!one->length || !one->what)
				return 0;
			at += one->run + t.most_run[table][one->run >> 7][one->what] + 1;
			level = one->what * times + plus;
			if (bits_one(in))
				level = -level;
		}
		else
		{
			/* written out. How many bits that is comes with the first one of a picture */
			int minus;

			last = bits_one(in);
			if (!it->level_bits)
			{
				if (it->quant < 8)
				{
					if (!(it->level_bits = bits_get(in, 3)))
						it->level_bits = 8 + bits_one(in);
				}
				else
					for (it->level_bits = 2; it->level_bits < 8 && !bits_one(in); it->level_bits++)
						;
				it->run_bits = bits_get(in, 2) + 3;
			}
			run = bits_get(in, it->run_bits);
			minus = bits_one(in);
			level = bits_get(in, it->level_bits);
			level = minus || !level ? -(level * times + plus) : level * times + plus;
			at += run + 1 + last * 192;
		}
		if (at > 62)
		{
			at -= 192;
			if (at & ~63)
				/* (some have one too many: it goes nowhere) */
				return bits_left(in) >= 0;
			block[scan[at]] = (int16_t)level;
			*rows |= 1u << (scan[at] >> 3);
			return 1;
		}
		block[scan[at]] = (int16_t)level;
		*rows |= 1u << (scan[at] >> 3);
	}
}

static inline int divided(int value, int scale, uint32_t part)
{
	return (int)(((int64_t)(value + (scale >> 1)) * part) >> 32);
}

/* one that does not need the picture before. Its rows of edges: here, n what one line up is away */
static int intra_block(wmv2 *it, int16_t *block, unsigned *rows, edge *here, int up, int color, int is_coded, int guess)
{
	int scale = color ? it->scale_color : it->scale, table = color ? 3 + it->table_color : it->table;
	uint32_t part = color ? it->part_color : it->part;
	int a = divided(here[-1].dc, scale, part), b = divided(here[-1 - up].dc, scale, part), c = divided(here[-up].dc, scale, part);
	int from_top = abs(a - b) < abs(b - c), level, i, times = it->quant * 2, plus = (it->quant - 1) | 1;
	const code *one = bits_code(&it->in, t.dc[it->dc_table][color]);

	if (!one->length)
		return 0;
	level = one->what;
	if (level == BRIGHT_MOST)
		level = bits_get(&it->in, 8);
	if (level && bits_one(&it->in))
		level = -level;
	level += from_top ? c : a;
	here->dc = (int16_t)(level * scale);
	if (level > 256 * scale)
		return 0;
	*rows = 1;
	if (is_coded && !numbers(it, block, rows, table, scans[!guess ? 1 : from_top ? 2 : 3], 0, 1, 0))
		return 0;
	if (guess)
	{
		if (from_top)
			for (i = 1; i < 8; i++)
				block[i] += here[-up].top[i];
		else
		{
			for (i = 1; i < 8; i++)
				block[i * 8] += here[-1].left[i];
			*rows = 0xFF;
		}
	}
	for (i = 1; i < 8; i++)
		here->left[i] = block[i * 8], here->top[i] = block[i];
	block[0] = (int16_t)(level * scale);
	for (i = 1; i < 64; i++)
	{
		if (!(i & 7) && !(*rows >> (i >> 3) & 1))
		{
			i += 7;
			continue;
		}
		if (block[i])
			block[i] = (int16_t)(block[i] * times + (block[i] < 0 ? -plus : plus));
	}
	return 1;
}

/* ---------- blocks that are cut in two: 8 wide n 4 high, or the other way round */

enum { S1 = 22725, S2 = 21407, S3 = 19266, S4 = 16383, S5 = 12873, S6 = 8867, S7 = 4520 };

/* one line of 8 numbers, apart from each other */
static inline void line_8(const int16_t *in, int step, int round, int out[8], int shift)
{
	unsigned a0 = (unsigned)S4 * in[0] + round, a1 = a0, a2 = a0, a3 = a0, b0, b1, b2, b3;
	int i2 = in[2 * step], i4 = in[4 * step], i6 = in[6 * step], i1 = in[step], i3 = in[3 * step], i5 = in[5 * step], i7 = in[7 * step];

	a0 += (unsigned)(S2 * i2), a1 += (unsigned)(S6 * i2), a2 -= (unsigned)(S6 * i2), a3 -= (unsigned)(S2 * i2);
	a0 += (unsigned)(S4 * i4) + (unsigned)(S6 * i6), a1 -= (unsigned)(S4 * i4) + (unsigned)(S2 * i6);
	a2 += (unsigned)(S2 * i6) - (unsigned)(S4 * i4), a3 += (unsigned)(S4 * i4) - (unsigned)(S6 * i6);
	b0 = (unsigned)(S1 * i1) + (unsigned)(S3 * i3) + (unsigned)(S5 * i5) + (unsigned)(S7 * i7);
	b1 = (unsigned)(S3 * i1) - (unsigned)(S7 * i3) - (unsigned)(S1 * i5) - (unsigned)(S5 * i7);
	b2 = (unsigned)(S5 * i1) - (unsigned)(S1 * i3) + (unsigned)(S7 * i5) + (unsigned)(S3 * i7);
	b3 = (unsigned)(S7 * i1) - (unsigned)(S5 * i3) + (unsigned)(S3 * i5) - (unsigned)(S1 * i7);
	out[0] = (int)(a0 + b0) >> shift, out[7] = (int)(a0 - b0) >> shift;
	out[1] = (int)(a1 + b1) >> shift, out[6] = (int)(a1 - b1) >> shift;
	out[2] = (int)(a2 + b2) >> shift, out[5] = (int)(a2 - b2) >> shift;
	out[3] = (int)(a3 + b3) >> shift, out[4] = (int)(a3 - b3) >> shift;
}

static void add_wide(uint8_t *to, int stride, const int16_t *block)
{
	enum { C1 = 3784, C2 = 1567, C3 = 2896, SHIFT = 17 };
	int line[4][8], i, k;

	for (i = 0; i < 4; i++)
	{
		const int16_t *b = block + i * 8;

		if (!(b[1] | b[2] | b[3] | b[4] | b[5] | b[6] | b[7]))
			for (k = 0; k < 8; k++)
				line[i][k] = (int16_t)(b[0] * 8);
		else
		{
			line_8(b, 1, 1 << 10, line[i], 11);
			for (k = 0; k < 8; k++)
				line[i][k] = (int16_t)line[i][k];
		}
	}
	for (i = 0; i < 8; i++)
	{
		int a0 = line[0][i], a1 = line[1][i], a2 = line[2][i], a3 = line[3][i];
		int c0 = (a0 + a2) * C3 + (1 << (SHIFT - 1)), c2 = (a0 - a2) * C3 + (1 << (SHIFT - 1)), c1 = a1 * C1 + a3 * C2, c3 = a1 * C2 - a3 * C1;

		to[i] = clip(to[i] + ((c0 + c1) >> SHIFT));
		to[i + stride] = clip(to[i + stride] + ((c2 + c3) >> SHIFT));
		to[i + stride * 2] = clip(to[i + stride * 2] + ((c2 - c3) >> SHIFT));
		to[i + stride * 3] = clip(to[i + stride * 3] + ((c0 - c1) >> SHIFT));
	}
}

static void add_narrow(uint8_t *to, int stride, int16_t *block)
{
	enum { R1 = 30274, R2 = 12540, R3 = 23170, SHIFT = 11 };
	int out[8], i, k;

	for (i = 0; i < 8; i++)
	{
		int16_t *b = block + i * 8;
		unsigned c0 = (unsigned)((b[0] + b[2]) * R3) + (1 << (SHIFT - 1)), c2 = (unsigned)((b[0] - b[2]) * R3) + (1 << (SHIFT - 1));
		unsigned c1 = (unsigned)(b[1] * R1) + (unsigned)(b[3] * R2), c3 = (unsigned)(b[1] * R2) - (unsigned)(b[3] * R1);

		b[0] = (int16_t)((c0 + c1) >> SHIFT), b[1] = (int16_t)((c2 + c3) >> SHIFT);
		b[2] = (int16_t)((c2 - c3) >> SHIFT), b[3] = (int16_t)((c0 - c1) >> SHIFT);
	}
	for (i = 0; i < 4; i++)
	{
		line_8(block + i, 8, S4 * ((1 << 19) / S4), out, 20);
		for (k = 0; k < 8; k++)
			to[i + k * stride] = clip(to[i + k * stride] + out[k]);
	}
}

/* ---------- a piece of 16x16 out of the picture before */

/* so much of a plane that goes past its edges, into room: what is outside is like the last dot inside */
static const uint8_t *around(const uint8_t *plane, int stride, int wide, int high, int x, int y, int across, int down, uint8_t *room, int room_stride)
{
	int i, k;

	if (x >= 0 && y >= 0 && x + across <= wide && y + down <= high)
		return 0;
	for (i = 0; i < down; i++)
	{
		const uint8_t *line = plane + (y + i < 0 ? 0 : y + i >= high ? high - 1 : y + i) * stride;

		for (k = 0; k < across; k++)
			room[i * room_stride + k] = line[x + k < 0 ? 0 : x + k >= wide ? wide - 1 : x + k];
	}
	return room;
}

static inline void copy(uint8_t *to, int to_stride, const uint8_t *from, int stride, int size)
{
	int i, k;

	for (i = 0; i < size; i++, to += to_stride, from += stride)
		for (k = 0; k < size; k += 4)
			*(four *)(to + k) = *(const four *)(from + k);
}

/* 4 dots at a time: the middle of two, up or down when it is not a whole number */
static inline uint32_t middle(uint32_t a, uint32_t b, int soft)
{
	return soft ? (a & b) + (((a ^ b) & 0xFEFEFEFE) >> 1) : (a | b) - (((a ^ b) & 0xFEFEFEFE) >> 1);
}

static void half(uint8_t *to, int to_stride, const uint8_t *from, int stride, int size, int x, int y, int soft)
{
	int i, k, plus = soft ? 1 : 2;

	if (!x && !y)
		copy(to, to_stride, from, stride, size);
	else if (!x || !y)
	{
		const uint8_t *other = from + (x ? 1 : stride);

		for (i = 0; i < size; i++, to += to_stride, from += stride, other += stride)
			for (k = 0; k < size; k += 4)
				*(four *)(to + k) = middle(*(const four *)(from + k), *(const four *)(other + k), soft);
	}
	else
		for (i = 0; i < size; i++, to += to_stride, from += stride)
		{
			int last = from[0] + from[stride];

			for (k = 0; k < size; k++)
			{
				int next = from[k + 1] + from[k + 1 + stride];

				to[k] = (uint8_t)((last + next + plus) >> 2);
				last = next;
			}
		}
}

static inline uint8_t between(int before, int a, int b, int after) { return clip((9 * (a + b) - before - after + 8) >> 4); }

static void between_x(uint8_t *to, int to_stride, const uint8_t *from, int stride, int high)
{
	int i, k;

	for (i = 0; i < high; i++, to += to_stride, from += stride)
		for (k = 0; k < 16; k++)
			to[k] = between(from[k - 1], from[k], from[k + 1], from[k + 2]);
}

static void between_y(uint8_t *to, int to_stride, const uint8_t *from, int stride)
{
	int i, k;

	for (i = 0; i < 16; i++, to += to_stride, from += stride)
		for (k = 0; k < 16; k++)
			to[k] = between(from[k - stride], from[k], from[k + stride], from[k + 2 * stride]);
}

static void mix(uint8_t *to, int to_stride, const uint8_t *a, int a_stride, const uint8_t *b)
{
	int i, k;

	for (i = 0; i < 16; i++, to += to_stride, a += a_stride, b += 16)
		for (k = 0; k < 16; k += 4)
			*(four *)(to + k) = middle(*(const four *)(a + k), *(const four *)(b + k), 0);
}

/* the finer way: where: 1, 2, 3 quarters to the right, 4 and more: also half a dot down */
static void fine(uint8_t *to, int to_stride, const uint8_t *from, int stride, int where)
{
	uint32_t half_x[19 * 4], half_y[64], both[64];
	uint8_t *hx = (uint8_t *)half_x, *hy = (uint8_t *)half_y, *hb = (uint8_t *)both;

	switch (where)
	{
	case 0: copy(to, to_stride, from, stride, 16); break;
	case 1: between_x(hx, 16, from, stride, 16); mix(to, to_stride, from, stride, hx); break;
	case 2: between_x(to, to_stride, from, stride, 16); break;
	case 3: between_x(hx, 16, from, stride, 16); mix(to, to_stride, from + 1, stride, hx); break;
	case 4: between_y(to, to_stride, from, stride); break;
	case 6: between_x(hx, 16, from - stride, stride, 19); between_y(to, to_stride, hx + 16, 16); break;
	default:
		between_x(hx, 16, from - stride, stride, 19);
		between_y(hy, 16, from + (where == 7), stride);
		between_y(hb, 16, hx + 16, 16);
		mix(to, to_stride, hy, 16, hb);
	}
}

static inline int within(int value, int least, int most) { return value < least ? least : value > most ? most : value; }

static void bring(wmv2 *it, const picture *to, const picture *from, int mb_x, int mb_y, int x, int y, int quarter)
{
	uint32_t room[24 * 20 / 4];
	int stride = from->stride[0], wide = it->across * 16, high = it->down * 16, i;
	int at_x = mb_x * 16 + (x >> 1), at_y = mb_y * 16 + (y >> 1), half_x = (x & 3) != 0, half_y = (y & 3) != 0;
	uint8_t *out = to->plane[0] + mb_y * 16 * stride + mb_x * 16;
	const uint8_t *piece;

	if (it->spline)
	{
		int where = ((y & 1) << 2) | ((x & 1) << 1) | quarter;

		at_x = within(at_x, -16, it->wide);
		at_y = within(at_y, -16, it->high);
		if (at_x <= -16 || at_x >= it->wide)
			where &= ~3;
		if (at_y <= -16 || at_y >= it->high)
			where &= ~4;
		if ((piece = around(from->plane[0], stride, wide, high, at_x - 1, at_y - 1, 19, 19, (uint8_t *)room, 24)))
			fine(out, stride, piece + 25, 24, where);
		else
			fine(out, stride, from->plane[0] + at_y * stride + at_x, stride, where);
	}
	else if ((piece = around(from->plane[0], stride, wide, high, at_x, at_y, 17, 17, (uint8_t *)room, 24)))
		half(out, stride, piece, 24, 16, x & 1, y & 1, it->soft);
	else
		half(out, stride, from->plane[0] + at_y * stride + at_x, stride, 16, x & 1, y & 1, it->soft);

	stride = from->stride[1];
	at_x = mb_x * 8 + (x >> 2), at_y = mb_y * 8 + (y >> 2);
	if (it->spline)
	{
		at_x = within(at_x, -8, it->wide >> 1);
		if (at_x == it->wide >> 1)
			half_x = 0;
		at_y = within(at_y, -8, it->high >> 1);
		if (at_y == it->high >> 1)
			half_y = 0;
	}
	for (i = 1; i < 3; i++)
	{
		out = to->plane[i] + mb_y * 8 * stride + mb_x * 8;
		if ((piece = around(from->plane[i], stride, wide >> 1, high >> 1, at_x, at_y, 9, 9, (uint8_t *)room, 24)))
			half(out, stride, piece, 24, 8, half_x, half_y, it->soft);
		else
			half(out, stride, from->plane[i] + at_y * stride + at_x, stride, 8, half_x, half_y, it->soft);
	}
}

/* ---------- the pieces of 16x16 of a picture */

static inline int between_of(int a, int b, int c) { return a > b ? c > a ? a : c > b ? c : b : c > b ? b : c > a ? c : a; }

/* which ones are like they were. 0: broken */
static int read_skipped(wmv2 *it)
{
	int kind = bits_get(&it->in, 2), x, y, left = 0, all;

	switch (kind)
	{
	case 0: memset(it->skipped, 0, it->across * it->down); break;
	case 1:
		if (bits_left(&it->in) < it->across * it->down)
			return 0;
		for (y = 0; y < it->across * it->down; y++)
			it->skipped[y] = (uint8_t)bits_one(&it->in);
		break;
	case 2:
		for (y = 0; y < it->down; y++)
		{
			if (bits_left(&it->in) < 1)
				return 0;
			for (all = bits_one(&it->in), x = 0; x < it->across; x++)
				it->skipped[y * it->across + x] = all || bits_one(&it->in);
		}
		break;
	case 3:
		for (x = 0; x < it->across; x++)
		{
			if (bits_left(&it->in) < 1)
				return 0;
			for (all = bits_one(&it->in), y = 0; y < it->down; y++)
				it->skipped[y * it->across + x] = all || bits_one(&it->in);
		}
	}
	for (y = 0; y < it->across * it->down; y++)
		left += !it->skipped[y];
	return left <= bits_left(&it->in);
}

/* 1: go on, 0: broken, 2: nothing in it has changed, 3: the other kind */
static int read_header(wmv2 *it)
{
	static const uint8_t order[3][3] = { { 0, 2, 1 }, { 1, 0, 2 }, { 2, 1, 0 } };
	bits *in = &it->in;
	int which, x8 = 0;

	it->inter_picture = bits_one(in);
	if (!it->inter_picture)
		in->at += 7;
	if (!(it->quant = bits_get(in, 5)))
		return 0;
	if (it->inter_picture && bits_32(in) >> 31)
	{
		bits look = *in;
		int run = bits_get(&look, 2) == 3 ? it->across : it->down;

		while (run && bits_one(&look))
			run--;
		if (!run)
			return 2;
	}
	it->split_each = it->table_each = 0;
	if (it->inter_picture)
	{
		if (!read_skipped(it))
			return 0;
		which = bits_012(in);
		it->cbp_table = order[(it->quant > 10) + (it->quant > 20)][which];
		it->spline = it->spline_bit ? bits_one(in) : 0;
		if (it->split_bit)
		{
			it->split_each = !bits_one(in);
			if (!it->split_each)
				it->split = bits_012(in);
		}
		else
			it->split = 0;
		it->table_each = it->table_bit ? bits_one(in) : 0;
		if (!it->table_each)
			it->table = it->table_color = bits_012(in);
		if (bits_left(in) < 2)
			return 0;
		it->dc_table = bits_one(in);
		it->move_table = bits_one(in);
		it->soft ^= 1;
	}
	else
	{
		x8 = it->whole_bit ? bits_one(in) : 0;
		if (!x8)
		{
			it->table_each = it->table_bit ? bits_one(in) : 0;
			if (!it->table_each)
			{
				it->table_color = bits_012(in);
				it->table = bits_012(in);
			}
			it->dc_table = bits_one(in);
		}
		it->soft = 1;
	}
	it->level_bits = it->run_bits = 0;
	it->scale = dc_scale_luma[it->quant], it->scale_color = dc_scale_chroma[it->quant];
	it->part = 0xFFFFFFFFu / it->scale + 1, it->part_color = 0xFFFFFFFFu / it->scale_color + 1;
	return x8 ? 3 : 1;
}

static edge *edge_of(wmv2 *it, int block, int mb_x, int mb_y, int *up)
{
	if (block < 4)
	{
		*up = it->edge_stride;
		return it->edges[0] + (mb_y * 2 + 1 + (block >> 1)) * it->edge_stride + mb_x * 2 + 1 + (block & 1);
	}
	*up = it->across + 1;
	return it->edges[block - 3] + (mb_y + 1) * (it->across + 1) + mb_x + 1;
}

static inline uint8_t *place_of(const picture *to, int block, int mb_x, int mb_y)
{
	return block < 4 ? to->plane[0] + (mb_y * 16 + (block >> 1) * 8) * to->stride[0] + mb_x * 16 + (block & 1) * 8
		: to->plane[block - 3] + mb_y * 8 * to->stride[1] + mb_x * 8;
}

static int intra_piece(wmv2 *it, const picture *to, int mb_x, int mb_y, int coded)
{
	int i, up, guess = bits_one(&it->in);

	if (it->table_each && coded)
		it->table = it->table_color = bits_012(&it->in);
	for (i = 0; i < 6; i++)
	{
		int16_t block[64] = { 0 };
		edge *here = edge_of(it, i, mb_x, mb_y, &up);
		unsigned rows;

		if (!intra_block(it, block, &rows, here, up, i > 3, coded >> (5 - i) & 1, guess))
			return 0;
		transform_put(place_of(to, i, mb_x, mb_y), to->stride[i > 3], block, rows);
	}
	it->was_intra[mb_y * it->across + mb_x] = 1;
	return 1;
}

/* for the ones next to it, when the one that was here had something to say */
static void forget(wmv2 *it, int mb_x, int mb_y)
{
	int i, up;

	if (!it->was_intra[mb_y * it->across + mb_x])
		return;
	it->was_intra[mb_y * it->across + mb_x] = 0;
	for (i = 0; i < 6; i++)
	{
		edge *here = edge_of(it, i, mb_x, mb_y, &up);

		memset(here, 0, sizeof(*here));
		here->dc = 1024;
		if (i < 4)
			it->coded[here - it->edges[0]] = 0;
	}
}

static int inter_piece(wmv2 *it, const picture *to, const picture *from, int mb_x, int mb_y, int coded, int first_row)
{
	static const uint8_t halves[3] = { 2, 3, 1 };
	move *here = it->moves + (mb_y + 1) * it->move_stride + mb_x + 1, *a = here - 1, *b = here - it->move_stride, *c = b + 1;
	int times = it->quant * 2, plus = (it->quant - 1) | 1, which = 2, split_each = 0, quarter = 0, x, y, i;
	bits *in = &it->in;
	const code *one;

	if (mb_x && !first_row && !it->spline && it->choose_bit && (abs(a->x - b->x) >= 8 || abs(a->y - b->y) >= 8))
		which = bits_one(in);
	if (which == 0 || (which == 2 && first_row))
		x = a->x, y = a->y;
	else if (which == 1)
		x = b->x, y = b->y;
	else
		x = between_of(a->x, b->x, c->x), y = between_of(a->y, b->y, c->y);
	if (coded)
	{
		if (it->table_each)
			it->table = it->table_color = bits_012(in);
		if (it->split_each && !(split_each = bits_one(in)))
			it->split = bits_012(in);
	}
	one = bits_code(in, t.move[it->move_table]);
	if (!one->length)
		return 0;
	if (one->what == MOVES)
	{
		x += bits_get(in, 6) - 32;
		y += bits_get(in, 6) - 32;
	}
	else
	{
		x += (it->move_table ? motion1_x : motion0_x)[one->what] - 32;
		y += (it->move_table ? motion1_y : motion0_y)[one->what] - 32;
	}
	x += x <= -64 ? 64 : x >= 64 ? -64 : 0;
	y += y <= -64 ? 64 : y >= 64 ? -64 : 0;
	if (((x | y) & 1) && it->spline)
		quarter = bits_one(in);
	here->x = (int16_t)x, here->y = (int16_t)y;
	bring(it, to, from, mb_x, mb_y, x, y, quarter);
	for (i = 0; i < 6; i++)
	{
		int16_t block[64] = { 0 };
		uint8_t *place = place_of(to, i, mb_x, mb_y);
		int stride = to->stride[i > 3], table = 3 + it->table, parts;
		unsigned rows = 0;

		if (!(coded >> (5 - i) & 1))
			continue;
		if (split_each)
			it->split = bits_012(in);
		if (!it->split)
		{
			if (!numbers(it, block, &rows, table, scans[0], -1, times, plus))
				return 0;
			transform_add(place, stride, block, rows);
			continue;
		}
		parts = halves[bits_012(in)];
		if (parts & 1)
		{
			if (!numbers(it, block, &rows, table, it->split == 1 ? scan_84 : scan_48, -1, times, plus))
				return 0;
			it->split == 1 ? add_wide(place, stride, block) : add_narrow(place, stride, block);
			memset(block, 0, sizeof(block));
		}
		if (parts & 2)
		{
			if (!numbers(it, block, &rows, table, it->split == 1 ? scan_84 : scan_48, -1, times, plus))
				return 0;
			it->split == 1 ? add_wide(place + 4 * stride, stride, block) : add_narrow(place + 4, stride, block);
		}
	}
	forget(it, mb_x, mb_y);
	return 1;
}

/* the same place out of the picture before */
static void keep(const picture *to, const picture *from, int mb_x, int mb_y)
{
	int i;

	for (i = 0; i < 3; i++)
		copy(place_of(to, i ? i + 3 : 0, mb_x, mb_y), to->stride[i], place_of(from, i ? i + 3 : 0, mb_x, mb_y), from->stride[i], i ? 8 : 16);
}

static int piece(wmv2 *it, const picture *to, const picture *from, int mb_x, int mb_y)
{
	const code *one;
	int i, coded = 0;

	if (it->inter_picture)
	{
		move *here = it->moves + (mb_y + 1) * it->move_stride + mb_x + 1;

		here->x = here->y = 0;
		if (it->skipped[mb_y * it->across + mb_x])
		{
			keep(to, from, mb_x, mb_y);
			forget(it, mb_x, mb_y);
			return 1;
		}
		if (bits_left(&it->in) <= 0)
			return 0;
		one = bits_code(&it->in, t.inter[it->cbp_table]);
		if (!one->length)
			return 0;
		return one->what & 0x40 ? inter_piece(it, to, from, mb_x, mb_y, one->what & 0x3F, mb_y % it->rows == 0)
			: intra_piece(it, to, mb_x, mb_y, one->what & 0x3F);
	}
	if (bits_left(&it->in) <= 0)
		return 0;
	one = bits_code(&it->in, t.intra);
	if (!one->length)
		return 0;
	for (i = 0; i < 6; i++)
	{
		int value = one->what >> (5 - i) & 1;

		if (i < 4)
		{
			uint8_t *here = it->coded + (mb_y * 2 + 1 + (i >> 1)) * it->edge_stride + mb_x * 2 + 1 + (i & 1);
			int a = here[-1], b = here[-1 - it->edge_stride], c = here[-it->edge_stride];

			value ^= b == c ? a : c;
			*here = (uint8_t)value;
		}
		coded |= value << (5 - i);
	}
	return intra_piece(it, to, mb_x, mb_y, coded);
}

/* ---------- the edges made soft: few videos ask for it */

/* across: from a dot to the next one over the edge, along: to the next one on it. 8 of them */
static void soften(uint8_t *at, int across, int along, int quant)
{
	static const uint8_t strengths[32] =
		{ 0, 1, 1, 2, 2, 3, 3, 4, 4, 4, 5, 5, 6, 6, 7, 7, 7, 8, 8, 8, 9, 9, 9, 10, 10, 10, 11, 11, 11, 12, 12, 12 };
	int strength = strengths[quant], i;

	for (i = 0; i < 8; i++, at += along)
	{
		int a = at[-2 * across], b = at[-across], c = at[0], d = at[across];
		int by = (a - d + 4 * (c - b)) / 8, size = abs(by), outer = (a - d) / 4;

		if (size >= 2 * strength)
			by = 0;
		else if (size >= strength)
			by = by < 0 ? -2 * strength - by : 2 * strength - by;
		size = abs(by) >> 1;
		outer = within(outer, -size, size);
		at[-across] = clip(b + by);
		at[0] = clip(c - by);
		at[-2 * across] = (uint8_t)(a - outer);
		at[across] = (uint8_t)(d + outer);
	}
}

/* the edges to the left n in the middle, of this half (0, 1) of a piece */
static void soften_sides(const picture *to, int mb_x, int mb_y, int half, int here, int left, int quant)
{
	int stride = to->stride[0], i;
	uint8_t *at = place_of(to, 0, mb_x, mb_y) + half * 8 * stride;

	if (here)
		soften(at + 8, 1, stride, quant);
	if (!mb_x || !(here || left))
		return;
	soften(at, 1, stride, quant);
	for (i = 1; half && i < 3; i++)
		soften(place_of(to, i + 3, mb_x, mb_y), 1, to->stride[i], quant);
}

/* (the order matters: what an edge makes of the dots is what the next one gets) */
static void soften_all(wmv2 *it, const picture *to)
{
	int x, y, i, stride = to->stride[0], quant = it->quant;

	for (y = 0; y < it->down; y++)
		for (x = 0; x < it->across; x++)
		{
			const uint8_t *skipped = it->skipped + y * it->across + x;
			uint8_t *at = place_of(to, 0, x, y);
			int all = !it->inter_picture, here = all || !skipped[0], left = x && (all || !skipped[-1]);

			if (here)
				for (i = 0; i < 2; i++)
					soften(at + 8 * stride + i * 8, stride, 1, quant);
			if (y)
			{
				int up = all || !skipped[-it->across];

				if (here || up)
				{
					for (i = 0; i < 2; i++)
						soften(at + i * 8, stride, 1, quant);
					for (i = 1; i < 3; i++)
						soften(place_of(to, i + 3, x, y), to->stride[i], 1, quant);
				}
				soften_sides(to, x, y - 1, 1, up, x && (all || !skipped[-it->across - 1]), quant);
			}
			soften_sides(to, x, y, 0, here, left, quant);
			if (y + 1 == it->down)
				soften_sides(to, x, y, 1, here, left, quant);
		}
}

int wmv2_picture(wmv2 *it, const uint32_t *data, uint32_t size)
{
	const picture *from = &it->frame[it->now], *to = &it->frame[!it->now];
	int x = 0, y, good;

	it->in = (bits){ data, 0, size * 8 };
	good = read_header(it);
	if (good == 2)
		return 1;
	if (!good)
		return 0;
	if (good == 3)
		good = x8_picture(to, &it->in, it->quant, it->smooth);
	else
	{
		for (y = 0; y < it->down; y++)
			for (x = 0; x < it->across; x++)
				if (!good || !piece(it, to, from, x, y))
				{
					good = 0;
					keep(to, from, x, y);
				}
		if (it->smooth)
			soften_all(it, to);
	}
	it->now ^= 1;
	return good;
}
