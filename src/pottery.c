/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

POTTERY.C: see pottery.h */

#include "pharos.h"
#include "pottery.h"
#include "proteus.h"

#include <math.h>
#include <stddef.h>

#define TURN 6.2831853f

static void box(float left, float top, float right, float bottom, uint32_t color)
{
	shape_point(left, top);
	shape_point(right, top);
	shape_point(right, bottom);
	shape_point(left, bottom);
	shape_fill(color);
}

static void three(float ax, float ay, float bx, float by, float cx, float cy, uint32_t color)
{
	shape_point(ax, ay);
	shape_point(bx, by);
	shape_point(cx, cy);
	shape_fill(color);
}

/* a leaf from one point to another, wide in the middle */
static void leaf(float ax, float ay, float bx, float by, float wide, uint32_t color)
{
	float x = bx - ax, y = by - ay, length = sqrtf(x * x + y * y);
	int i;

	if (length < 0.5f)
		return;
	for (i = 0; i < 16; i++)
	{
		float t = i < 8 ? i / 8.0f : (16 - i) / 8.0f, out = wide * sinf(t * TURN / 2) * (i < 8 ? 1 : -1);

		shape_point(ax + x * t - y / length * out, ay + y * t + x / length * out);
	}
	shape_fill(color);
}

/* ---------- borders: one piece of each, and that again and again */

static void piece(int kind, float x, float y, float wide, float high, int odd, uint32_t color)
{
	float line = high * 0.16f, middle = x + wide / 2;
	int i;

	switch (kind)
	{
	case BORDER_MEANDER:
		/* one line that goes in and comes out again */
		box(x, y + high - line, x + wide, y + high, color);
		box(x, y, x + line, y + high, color);
		box(x, y, x + wide - line * 1.6f, y + line, color);
		box(x + wide - line * 2.6f, y, x + wide - line * 1.6f, y + high * 0.68f, color);
		box(x + line * 2.2f, y + high * 0.52f, x + wide - line * 1.6f, y + high * 0.68f, color);
		box(x + line * 2.2f, y + high * 0.32f, x + line * 3.2f, y + high * 0.68f, color);
		break;
	case BORDER_WAVES:
		/* the running dog, as they call it */
		shape_point(x, y + high);
		for (i = 0; i <= 10; i++)
			shape_point(x + wide * 0.62f * i / 10, y + high - high * 0.95f * powf(sinf(i * TURN / 40), 1.6f));
		for (i = 0; i <= 10; i++)
			shape_point(x + wide * (0.70f + 0.24f * cosf(-TURN / 4 + i * TURN * 0.06f)), y + high * (0.42f + 0.36f * sinf(-TURN / 4 + i * TURN * 0.06f)));
		shape_point(x + wide * 0.66f, y + high * 0.62f);
		shape_point(x + wide * 0.78f, y + high * 0.86f);
		shape_point(x + wide, y + high);
		shape_fill(color);
		break;
	case BORDER_LEAVES:
		box(x, y + high * 0.46f, x + wide, y + high * 0.56f, color);
		leaf(x + 1, y + high / 2, x + wide * 0.86f, y + high * 0.04f, high * 0.16f, color);
		leaf(x + 1, y + high / 2, x + wide * 0.86f, y + high * 0.96f, high * 0.16f, color);
		break;
	case BORDER_RAYS:
		three(x + 0.5f, y + high, middle, y, x + wide - 0.5f, y + high, color);
		break;
	case BORDER_TONGUES:
		shape_point(x + wide * 0.14f, y);
		shape_point(x + wide * 0.86f, y);
		for (i = 0; i <= 8; i++)
			shape_point(middle + wide * 0.36f * cosf(i * TURN / 16), y + high * 0.62f + high * 0.38f * sinf(i * TURN / 16));
		shape_fill(odd ? mix(color, HANDS, 0.6f) : color);
		break;
	case BORDER_DOTS:
		disc(x + wide * 0.25f, y + high * 0.26f, high * 0.2f, color);
		disc(x + wide * 0.75f, y + high * 0.74f, high * 0.2f, color);
		break;
	case BORDER_TEETH:
		if (odd)
			box(x, y, x + wide, y + high / 2, color);
		else
			box(x, y + high / 2, x + wide, y + high, color);
		break;
	case BORDER_LOTUS:
		leaf(middle, y + high, middle, y, wide * 0.13f, color);
		leaf(middle, y + high, x + wide * 0.16f, y + high * 0.16f, wide * 0.1f, color);
		leaf(middle, y + high, x + wide * 0.84f, y + high * 0.16f, wide * 0.1f, color);
		box(x, y + high * 0.88f, x + wide, y + high, color);
		break;
	}
}

void border(int kind, int left, int right, int y, int high, float phase, uint32_t color)
{
	static const float wide[BORDERS] = { 1.7f, 1.3f, 0.7f, 1.35f, 0.7f, 1.0f, 0.8f, 1.5f };
	float one = high * wide[kind], room = (float)(right - left), x;
	int count = (int)(room / one + 0.5f), i, move;

	/* (whole pieces only, a painter makes it come out even) */
	one = room / (count ? count : 1);
	move = (int)floorf(phase / one);
	phase -= move * one;
	if (!phase)
		for (i = 0; i < count; i++)
			piece(kind, left + i * one, (float)y, one, (float)high, i & 1, color);
	else
		for (i = -1, x = left + phase - one; i < count; i++, x += one)
			if (x >= left && x + one <= right + 0.5f)
				piece(kind, x, (float)y, one, (float)high, (i - move) & 1, color);
}

/* ---------- tendrils */

void tendril(float x, float y, float angle, float length, float bend, float wide, float grown, uint32_t color)
{
	enum { STEPS = 48 };
	stroke path[STEPS + 1];
	float step = length / STEPS;
	int i, count = (int)(STEPS * (grown > 1 ? 1 : grown));

	if (count < 2)
		return;
	for (i = 0; i <= count; i++)
	{
		float t = (float)i / STEPS;

		path[i].x = x;
		path[i].y = y;
		path[i].w = wide * (1 - 0.72f * t) * (i > count - 4 && grown < 1 ? (count - i) / 4.0f : 1);
		x += cosf(angle) * step;
		y += sinf(angle) * step;
		/* nearly straight first, and then it curls up tighter and tighter */
		angle += bend * TURN * (0.25f + 5.2f * t * t * t * t) / STEPS;
	}
	ribbon(path, count + 1, 0, 0, 1, 0, color);
	if (grown >= 1)
		disc(path[STEPS].x, path[STEPS].y, wide * 0.85f, color);
}

void window(int left, int top, int right, int bottom, float grown, uint32_t color)
{
	float middle = (left + right) / 2.0f, wide = (float)(right - left), high = (float)(bottom - top), size = wide > 300 ? 0.32f : 0.24f;
	int side, i;

	for (side = -1; side <= 1; side += 2)
	{
		float edge = side < 0 ? (float)left - 7 : (float)right + 7, first = grown * 3, second = grown * 3 - 1, third = grown * 3 - 2;
		stroke rail[2];

		/* along the top */
		if (first > 0)
		{
			float reach = first > 1 ? 1 : first;

			rail[0].x = middle, rail[0].y = (float)top - 7, rail[0].w = 2.6f;
			rail[1].x = middle + (edge - middle) * reach, rail[1].y = (float)top - 7, rail[1].w = 1.9f;
			ribbon(rail, 2, 0, 0, 1, 0, color);
			for (i = 0; i < 2; i++)
				tendril(middle + side * wide * (0.2f + 0.15f * i), (float)top - 7, side < 0 ? TURN / 2 : 0, 26, side * -1.0f, 1.7f, first * 1.6f - i * 0.5f, color);
		}
		/* down the side */
		if (second > 0)
		{
			float reach = second > 1 ? 1 : second;

			rail[0].x = edge, rail[0].y = (float)top - 8, rail[0].w = 1.9f;
			rail[1].x = edge, rail[1].y = top - 7 + (high + 7) * reach, rail[1].w = 1.5f;
			ribbon(rail, 2, 0, 0, 1, 0, color);
			for (i = 1; i < 5; i++)
				if (reach > i * 0.2f)
					leaf(edge, top + high * i * 0.2f, edge + side * 11, top + high * i * 0.2f - 13, 3, color);
		}
		/* and it ends in a curl */
		if (third > 0)
		{
			leaf(edge, (float)bottom, edge - side * 3, bottom + 12 * (third > 1 ? 1 : third), 3, color);
		}
	}
	name_eye(middle - 50 * size, top - 12 - 104 * size, size);
}

/* ---------- pots: half of the outline, from the lip to the foot, the other half is the same */

typedef struct { float y, x; } half;

static const half sides[POTS][11] =
{
	{ {0,24}, {5,25}, {7,15}, {22,13}, {31,22}, {43,37}, {56,38}, {72,27}, {88,11}, {93,19}, {100,20} },
	{ {0,62}, {4,62}, {14,56}, {27,40}, {37,20}, {42,8}, {52,6}, {60,7}, {64,18}, {67,24}, {70,25} },
	{ {0,17}, {4,19}, {9,12}, {24,11}, {34,22}, {48,34}, {62,34}, {76,25}, {88,15}, {94,20}, {100,21} },
	{ {0,50}, {6,51}, {9,43}, {26,37}, {42,39}, {58,36}, {72,24}, {80,10}, {87,9}, {92,24}, {100,26} },
	{ {0,15}, {7,17}, {11,7}, {27,6}, {33,17}, {38,23}, {58,22}, {78,16}, {89,8}, {94,17}, {100,18} }
};

/* where on the outline: smooth in between */
static float at_side(const half *side, float y)
{
	int i = 0;
	float t;

	while (i < 9 && side[i + 1].y < y)
		i++;
	t = (y - side[i].y) / (side[i + 1].y - side[i].y);
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	t = t * t * (3 - 2 * t);
	return side[i].x + (side[i + 1].x - side[i].x) * t;
}

/* a band that goes round it */
static void band(const half *side, float x, float y, float size, float from, float to, uint32_t color)
{
	int i;

	for (i = 0; i <= 6; i++)
		shape_point(x + at_side(side, from + (to - from) * i / 6) * size, y + (from + (to - from) * i / 6) * size);
	for (i = 6; i >= 0; i--)
		shape_point(x - at_side(side, from + (to - from) * i / 6) * size, y + (from + (to - from) * i / 6) * size);
	shape_fill(color);
}

void pot(int kind, float x, float y, float high, uint32_t glaze, uint32_t clay)
{
	/* handles: points from the pot and back to it, in the same numbers */
	static const float handles[POTS][4][2] =
	{
		{ {14,10}, {33,8}, {38,24}, {30,38} }, { {57,10}, {80,5}, {78,19}, {44,25} }, { {12,6}, {36,2}, {42,24}, {30,42} },
		{ {35,56}, {53,53}, {57,38}, {38,33} }, { {7,12}, {22,10}, {26,22}, {18,34} }
	};
	static const float eyes[POTS][3] = { {0,53,0.29f}, {25,16,0.2f}, {0,54,0.28f}, {0,44,0.3f}, {0,52,0.24f} };	/* x, y, size */
	const half *side = sides[kind];
	float tall = side[10].y, size = high / tall;
	stroke path[4], line[40];
	int i, k, n;

	y -= high;
	for (k = -1; k <= 1; k += 2)
	{
		/* (a jug has one handle) */
		if (kind == POT_JUG && k < 0)
			continue;
		for (i = 0; i < 4; i++)
			path[i].x = x + k * handles[kind][i][0] * size, path[i].y = y + handles[kind][i][1] * size, path[i].w = 2.7f * size;
		n = curve(path, 4, 10, line);
		ribbon(line, n, 0, 0, 1, 0, glaze);
	}
	shape_point(x - side[0].x * size, y);
	for (i = 0; i <= 60; i++)
		shape_point(x + at_side(side, tall * i / 60) * size, y + tall * i / 60 * size);
	for (i = 60; i >= 1; i--)
		shape_point(x - at_side(side, tall * i / 60) * size, y + tall * i / 60 * size);
	shape_fill(glaze);
	if (kind == POT_CUP)
	{
		name_eye(x - (eyes[1][0] + 50 * eyes[1][2]) * size, y + (eyes[1][1] - 50 * eyes[1][2]) * size, eyes[1][2] * size);
		name_eye(x + (eyes[1][0] - 50 * eyes[1][2]) * size, y + (eyes[1][1] - 50 * eyes[1][2]) * size, eyes[1][2] * size);
		leaf(x, y + 26 * size, x, y + 8 * size, 3 * size, clay);
		return;
	}
	/* lines of clay left open above and below the eye */
	band(side, x, y, size, eyes[kind][1] - 20, eyes[kind][1] - 18.4f, clay);
	band(side, x, y, size, eyes[kind][1] + 18.4f, eyes[kind][1] + 20, clay);
	for (i = -3; i <= 3; i++)
	{
		float to = eyes[kind][1] + 22, step = at_side(side, to + 6) * 0.26f;

		if (to + 11 < 88)
			three(x + (i - 0.42f) * step * size, y + (to + 11) * size, x + i * step * size, y + to * size, x + (i + 0.42f) * step * size, y + (to + 11) * size, clay);
	}
	name_eye(x - 50 * eyes[kind][2] * size, y + (eyes[kind][1] - 50 * eyes[kind][2]) * size, eyes[kind][2] * size);
}
