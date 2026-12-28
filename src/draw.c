/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

DRAW.C: shapes and letters. A shape is filled row by row: every edge leaves in
the row how much of each pixel it covers, and adding that up from left to right
gives smooth sides in one go. */

#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

enum { POINTS = 1400, BLOCK = 16 };

uint32_t canvas[HEIGHT][WIDTH];

static point points[POINTS];
static int point_count;
static int clip_top, clip_bottom = HEIGHT;

/* letters.bin: a table of these, then the pictures, two pixels in a byte */
typedef struct { uint32_t at; int16_t step; int8_t x, y; uint8_t w, h, unused[2]; } letter;
extern const uint8_t letters_bin[];
__asm__(
#ifdef _WIN32
	".section .rdata,\"dr\"\n.globl _letters_bin, letters_bin\n"
#else
	".section .rodata\n.globl _letters_bin, letters_bin\n"
#endif
	".balign 4\n_letters_bin:\nletters_bin:\n.incbin \"letters.bin\"\n.text\n");

uint32_t mix(uint32_t a, uint32_t b, float t)
{
	int part = (int)(t * 256.0f + 0.5f);
	uint32_t rb, g;

	if (part <= 0)
		return a;
	if (part >= 256)
		return b;
	rb = ((a & 0xFF00FF) * (256 - part) + (b & 0xFF00FF) * part) >> 8 & 0xFF00FF;
	g = ((a & 0x00FF00) * (256 - part) + (b & 0x00FF00) * part) >> 8 & 0x00FF00;
	return rb | g;
}

static inline void blend(uint32_t *to, uint32_t color, unsigned part)
{
	uint32_t under = *to;

	*to = (((under & 0xFF00FF) * (256 - part) + (color & 0xFF00FF) * part) >> 8 & 0xFF00FF)
		| (((under & 0x00FF00) * (256 - part) + (color & 0x00FF00) * part) >> 8 & 0x00FF00);
}

void rectangle(int left, int top, int right, int bottom, uint32_t color)
{
	int x, y;

	if (left < 0) left = 0;
	if (top < 0) top = 0;
	if (right > WIDTH) right = WIDTH;
	if (bottom > HEIGHT) bottom = HEIGHT;
	for (y = top; y < bottom; y++)
		for (x = left; x < right; x++)
			canvas[y][x] = color;
}

/* ---------- shapes */

void shape_point(float x, float y)
{
	if (point_count < POINTS)
	{
		points[point_count].x = x < 0 ? 0 : x > WIDTH ? WIDTH : x;
		points[point_count++].y = y;
	}
}

static float cover[WIDTH + 2];
static uint8_t touched[WIDTH / BLOCK + 2];
static int touched_first = WIDTH, touched_last;

/* one edge inside one row: from x0 to x1, going down by dy (up: below 0) */
static inline void edge(float x0, float x1, float dy)
{
	int first, last;

	if (x0 > x1)
	{
		float swap = x0;
		x0 = x1;
		x1 = swap;
	}
	first = (int)x0;
	last = (int)x1;
	if (first / BLOCK < touched_first)
		touched_first = first / BLOCK;
	if ((last + 1) / BLOCK > touched_last)
		touched_last = (last + 1) / BLOCK;
	if (first == last)
	{
		float right = (x0 + x1) * 0.5f - first;

		cover[first] += dy * (1.0f - right);
		cover[first + 1] += dy * right;
		touched[first / BLOCK] = touched[(first + 1) / BLOCK] = 1;
	}
	else
	{
		float slope = dy / (x1 - x0), at = x0, before = 0;
		int x;

		for (x = first; x <= last; x++)
		{
			float to = x < last ? (float)(x + 1) : x1, part = (to - at) * slope;
			float right = (at + to) * 0.5f - x;

			cover[x] += before + part * (1.0f - right);
			before = part * right;
			at = to;
			touched[x / BLOCK] = 1;
		}
		cover[x] += before;
		touched[x / BLOCK] = 1;
	}
}

static void sweep(uint32_t *row, uint32_t color)
{
	float sum = 0;
	int block, x, part;

	for (block = touched_first; block <= touched_last && block < WIDTH / BLOCK; block++)
	{
		uint32_t *to = row + block * BLOCK;
		float *from = cover + block * BLOCK;

		if (!touched[block])
		{
			part = (int)(fabsf(sum) * 256.0f + 0.5f);
			if (part >= 255)
				for (x = 0; x < BLOCK; x++)
					to[x] = color;
			else if (part > 1)
				for (x = 0; x < BLOCK; x++)
					blend(to + x, color, part);
			continue;
		}
		touched[block] = 0;
		for (x = 0; x < BLOCK; x++)
		{
			sum += from[x];
			from[x] = 0;
			part = (int)(fabsf(sum) * 256.0f + 0.5f);
			if (part >= 255)
				to[x] = color;
			else if (part > 1)
				blend(to + x, color, part);
		}
	}
	touched[WIDTH / BLOCK] = 0;
	touched_first = WIDTH;
	touched_last = 0;
	cover[WIDTH] = cover[WIDTH + 1] = 0;
}

void shape_fill(uint32_t color)
{
	/* the edges by the row they start in, and the ones that are not over yet */
	static struct { float x, y, bottom, slope, way; int next; } edges[POINTS];
	static int starts[HEIGHT];
	int i, y, count = 0, active = -1, first = HEIGHT, last = -1;

	if (point_count < 3)
	{
		point_count = 0;
		return;
	}
	for (i = 0; i < point_count; i++)
	{
		point a = points[i], b = points[i + 1 < point_count ? i + 1 : 0];
		float way = 1;

		if (a.y == b.y)
			continue;
		if (a.y > b.y)
		{
			point swap = a;
			a = b;
			b = swap;
			way = -1;
		}
		if (b.y <= 0 || a.y >= HEIGHT)
			continue;
		edges[count].slope = (b.x - a.x) / (b.y - a.y);
		if (a.y < 0)
		{
			a.x -= a.y * edges[count].slope;
			a.y = 0;
		}
		edges[count].x = a.x;
		edges[count].y = a.y;
		edges[count].bottom = b.y < HEIGHT ? b.y : HEIGHT;
		edges[count].way = way;
		y = (int)a.y;
		while (first > y)
			starts[--first] = -1;
		if (last < 0)
			last = first;
		while (last < y)
			starts[++last] = -1;
		edges[count].next = starts[y];
		starts[y] = count++;
	}
	point_count = 0;
	for (y = first; y < HEIGHT && (y <= last || active >= 0); y++)
	{
		int *link = &active;

		if (y <= last && starts[y] >= 0)
		{
			for (i = starts[y]; edges[i].next >= 0; i = edges[i].next)
				;
			edges[i].next = active;
			active = starts[y];
		}
		while ((i = *link) >= 0)
		{
			float bottom = edges[i].bottom < y + 1 ? edges[i].bottom : y + 1;
			float dy = bottom - edges[i].y, x = edges[i].x + dy * edges[i].slope;

			/* (a rounding error must not go past the sides) */
			x = x < 0 ? 0 : x > WIDTH ? WIDTH : x;
			if (dy > 0)
				edge(edges[i].x, x, dy * edges[i].way);
			edges[i].x = x;
			edges[i].y = bottom;
			if (edges[i].bottom <= y + 1)
				*link = edges[i].next;
			else
				link = &edges[i].next;
		}
		sweep(canvas[y], color);
	}
}

void disc(float x, float y, float radius, uint32_t color)
{
	static float turn[24][2];
	int i;

	if (!turn[0][0])
		for (i = 0; i < 24; i++)
		{
			turn[i][0] = cosf(i * 6.2831853f / 24);
			turn[i][1] = sinf(i * 6.2831853f / 24);
		}
	for (i = 0; i < 24; i++)
		shape_point(x + turn[i][0] * radius, y + turn[i][1] * radius);
	shape_fill(color);
}

int outline(const corner *p, int count, int steps, point *out)
{
	int i, k, n = 0;

	for (i = 0; i < count; i++)
	{
		const corner *before = p + (i + count - 1) % count, *a = p + i;
		const corner *b = p + (i + 1) % count, *after = p + (i + 2) % count;
		float ma = (1 - a->corner) * 0.5f, mb = (1 - b->corner) * 0.5f;
		float ax = (b->x - before->x) * ma, ay = (b->y - before->y) * ma;
		float bx = (after->x - a->x) * mb, by = (after->y - a->y) * mb;

		for (k = 0; k < steps; k++)
		{
			float t = (float)k / steps, t2 = t * t, t3 = t2 * t;
			float c = 3 * t2 - 2 * t3, d = t3 - 2 * t2 + t, e = t3 - t2;

			out[n].x = a->x + (b->x - a->x) * c + ax * d + bx * e;
			out[n++].y = a->y + (b->y - a->y) * c + ay * d + by * e;
		}
	}
	return n;
}

int curve(const stroke *p, int count, int steps, stroke *out)
{
	int i, k, n = 0;

	for (i = 0; i + 1 < count; i++)
	{
		const stroke *a = p + (i ? i - 1 : 0), *b = p + i, *c = p + i + 1, *d = p + (i + 2 < count ? i + 2 : i + 1);

		for (k = 0; k < steps; k++)
		{
			float t = (float)k / steps, t2 = t * t, t3 = t2 * t;
			float fa = 0.5f * (2 * t2 - t - t3), fb = 0.5f * (2 - 5 * t2 + 3 * t3);
			float fc = 0.5f * (t + 4 * t2 - 3 * t3), fd = 0.5f * (t3 - t2);

			out[n].x = a->x * fa + b->x * fb + c->x * fc + d->x * fd;
			out[n].y = a->y * fa + b->y * fb + c->y * fc + d->y * fd;
			out[n++].w = a->w * fa + b->w * fb + c->w * fc + d->w * fd;
		}
	}
	out[n++] = p[count - 1];
	return n;
}

void ribbon(const stroke *path, int count, float dx, float dy, float scale, float add, uint32_t color)
{
	int i, side;

	for (side = 1; side >= -1; side -= 2)
		for (i = side > 0 ? 0 : count - 1; i >= 0 && i < count; i += side)
		{
			const stroke *a = path + (i ? i - 1 : 0), *b = path + (i + 1 < count ? i + 1 : i);
			float x = b->x - a->x, y = b->y - a->y, length = sqrtf(x * x + y * y);
			float w = path[i].w ? (path[i].w * scale + add) * side : 0;

			w = length ? w / length : 0;
			shape_point(path[i].x + dx * path[i].w - y * w, path[i].y + dy * path[i].w + x * w);
		}
	shape_fill(color);
}

/* ---------- letters */

static const letter *find(int face, char which)
{
	return (const letter *)letters_bin + face + (which >= 32 && which < 127 ? which : '?') - 32;
}

void text_rows(int top, int bottom)
{
	clip_top = top < 0 ? 0 : top;
	clip_bottom = bottom > HEIGHT ? HEIGHT : bottom;
}

float text_width(int face, const char *string)
{
	int width = 0;

	for (; *string; string++)
		width += find(face, *string)->step;
	return width / 64.0f;
}

static float text_at(float x, int y, int face, uint32_t color, const char *string)
{
	for (; *string; string++)
	{
		const letter *one = find(face, *string);
		int left = (int)(x + 1000.5f) - 1000 + one->x, top = y + one->y, line, i, wide = (one->w + 1) / 2;

		if (left < WIDTH && left + one->w > 0)
			for (line = 0; line < one->h; line++)
			{
				const uint8_t *from = letters_bin + LETTERS * sizeof(letter) + one->at + line * wide;

				if (top + line < clip_top || top + line >= clip_bottom)
					continue;
				for (i = 0; i < one->w; i++)
				{
					int part = i & 1 ? from[i / 2] & 15 : from[i / 2] >> 4;

					if (part && left + i >= 0 && left + i < WIDTH)
						blend(&canvas[top + line][left + i], color, part * 17 + (part > 7));
				}
			}
		x += one->step / 64.0f;
	}
	return x;
}

float text(int x, int y, int face, uint32_t color, const char *string)
{
	return text_at(x, y, face, color, string);
}

void text_right(int right, int y, int face, uint32_t color, const char *string)
{
	text_at(right - text_width(face, string), y, face, color, string);
}

void text_fit(int x, int y, int width, int face, int faces, uint32_t color, const char *string)
{
	enum { ONE = 95 };
	char line[128];
	int length;

	for (; faces > 1 && text_width(face, string) > width; faces--)
		face += ONE;
	if (text_width(face, string) > width)
	{
		snprintf(line, sizeof(line), "%.120s", string);
		length = (int)strlen(line);
		do
		{
			do
				length--;
			while (length > 1 && line[length - 1] == ' ');
			strcpy(line + length, "...");
		}
		while (length > 1 && text_width(face, line) > width);
		string = line;
	}
	text_at(x, y, face, color, string);
}
