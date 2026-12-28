/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PROTEUS.H: the old man of the sea, in all his shapes, and the line that his
beard draws between him and the menu. */

#ifndef PROTEUS_H
#define PROTEUS_H

#include "draw.h"

enum
{
	SHEET = 0x1F4C53, INSET = 0x173B42, BAND = 0x12262B, FOAM = 0xF1E4CB, FOAM_SHADE = 0xB9C0AC,
	INK = 0x1E1512, AMBER = 0xE0A92F, HANDS = 0xD2552C, QUIET = 0x8FB3AE
};

enum { MAN, LION, SERPENT, LEOPARD, BOAR, WATER, TREE, SHAPES };

/* only numbers, so anything between two shapes is a shape too */
typedef struct
{
	float ground[3], accent[3], body[3];
	corner line[39];		/* nose 6, crest 14, throat 10, chin 3, mouth 6 */
	float cuts[12][8];		/* x, y, length, width, angle, bend, tip, hole */
	float nostril[8], eye[3];
	corner teeth[2][4];
	float beard[5];			/* from, to, size. Above 1: his mouth is closed */
	corner ear[6], lights[3][6];
	float grab[2];			/* where a hand holds him */
} proteus;

extern const proteus proteus_shapes[SHAPES];

void proteus_between(const proteus *a, const proteus *b, float t, proteus *out);
uint32_t proteus_ground(const proteus *him);

/* call this first in every frame: the line moves a little like water */
void sway(float phase);
void head(const proteus *him, float dx, float dy, float look_x, float look_y, float open_eye);
void beard(const proteus *him);
/* 1: holding on, 0: let go */
void hands(const proteus *him, float grip, float dx, float dy);
/* everything left of the line and below it, and the band at the bottom */
void sheet(void);
/* a cut through the sheet */
void slot(float top, float bottom, uint32_t color);
void bare_line(void);
void drop(float x, float y, float length);
void seal(float x, float y, float size, float up);
/* once, before the first frame: it uses the canvas */
void wordmark_make(void);
void wordmark(void);

#endif
