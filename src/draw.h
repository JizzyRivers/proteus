/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

DRAW.H: a picture in memory and what can be put on it: smooth shapes and
letters. Nothing in here knows about the Xbox, so test/preview.c shows the
same screens on a pc. */

#ifndef DRAW_H
#define DRAW_H

#include "letters.h"

#include <stdint.h>

enum { WIDTH = 640, HEIGHT = 480 };

/* corner 1: sharp, 0: round, or anything between */
typedef struct { float x, y, corner; } corner;
typedef struct { float x, y; } point;
typedef struct { float x, y, w; } stroke;	/* w: half as wide as the line is there */

extern uint32_t canvas[HEIGHT][WIDTH];

uint32_t mix(uint32_t a, uint32_t b, float t);

void rectangle(int left, int top, int right, int bottom, uint32_t color);

/* a shape is made point by point, and then filled */
void shape_point(float x, float y);
void shape_fill(uint32_t color);

void disc(float x, float y, float radius, uint32_t color);
/* a closed line through the points, steps pieces from one to the next */
int outline(const corner *points, int count, int steps, point *out);
/* an open one through all of them */
int curve(const stroke *points, int count, int steps, stroke *out);
void ribbon(const stroke *path, int count, float dx, float dy, float scale, float add, uint32_t color);

/* only these rows get letters: half a word can be another color */
void text_rows(int top, int bottom);
float text_width(int face, const char *string);
/* y is the line the letters stand on. Where it ends */
float text(int x, int y, int face, uint32_t color, const char *string);
void text_right(int right, int y, int face, uint32_t color, const char *string);
/* the first of these faces (they are next to each other, wide to narrow) it
fits in, or else dots at the end */
void text_fit(int x, int y, int width, int face, int faces, uint32_t color, const char *string);

#endif
