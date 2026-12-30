/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PROTEUS.H: the old man of the sea, in all his shapes, and the line that his
beard draws between him and the menu. */

#ifndef PROTEUS_H
#define PROTEUS_H

#include "draw.h"

/* the two of them are one family: the eye, the cream and the ink are the same */
#ifdef PHAROS
/* whatever the skin says (skin.h) */
#include "skin.h"
#define SHEET dress.glaze
#define INSET dress.clay
#define BAND dress.foot
#define FOAM dress.light
#define FOAM_SHADE dress.shade
#define INK dress.ink
#define AMBER dress.pick
#define HANDS dress.red
#define QUIET dress.quiet
#define EYE dress.eye
#else
/* nomad: the desert when the sun is gone */
enum
{
	SHEET = 0x5C2B2A, INSET = 0x431F21, BAND = 0x2A1417, FOAM = 0xF1E4CB, FOAM_SHADE = 0xC4B49C,
	INK = 0x1E1512, AMBER = 0xEDB13C, HANDS = 0xD2552C, QUIET = 0xCDA593, EYE = 0xF1E4CB
};
#endif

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
/* 0.44 is as big as it gets */
void wordmark_make(const char *words, float size);
void wordmark(int left, int top);
/* the picture of each, 256 x 256 at size 1 */
void emblem_nomad(float x, float y, float size);
void emblem_pharos(float x, float y, float size, float turn);
void name_eye(float x, float y, float size);

#endif
