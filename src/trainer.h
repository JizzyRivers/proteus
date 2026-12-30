/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

TRAINER.H: cheats other people made for a game, .etm and .xbtf files. They are a
piece of code that runs just before the game starts. Other dashboards put it in the
kernel. Here it goes in the custom xbe, in a section of its own: that works
with any bios, and it goes together with everything else that is in there. */

#ifndef TRAINER_H
#define TRAINER_H

#include <stdint.h>

enum { TRAINER_MOST = 40 * 1024, TRAINER_CHEATS = 40, TRAINER_IDS = 3 };

typedef struct
{
	uint8_t *data;			/* what goes in the game, somewhere in the file that was read */
	uint32_t size, start, wants;	/* wants: where it says what it needs from us, 0 if it needs nothing */
	uint32_t title[TRAINER_IDS];
	uint32_t switches;		/* a byte for each cheat */
	int cheats;
	const char *name, *by, *cheat[TRAINER_CHEATS];
} trainer;

/* file: all of it, and one byte more. It changes it. 0 if this is no trainer that works */
int trainer_read(trainer *to, uint8_t *file, uint32_t length, int xbtf);

/* how much longer an xbe can get with it */
uint32_t trainer_room(const trainer *one);
/* puts it in: what is new comes behind xbe + *size, that grows. For what changes in the
xbe itself it calls change, that says 0 to stop. on: a byte for each cheat. 0: there is no
place for it, or it stopped */
int trainer_put(const trainer *one, const uint8_t *on, uint8_t *xbe, uint32_t *size, uint32_t room,
	int (*change)(void *with, uint32_t at, const uint8_t *data, uint32_t length), void *with);

#endif
