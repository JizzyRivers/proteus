/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

EMULATOR.H: what is inside an emulator: its games, and the pictures and words it
has for each of them. The media have the name of the game's file. */

#ifndef EMULATOR_H
#define EMULATOR_H

#include "about.h"
#include "library.h"

enum { ART_KINDS = 24, ART_NAME = 44 };

typedef struct
{
	char folder[PATH_SIZE], name[64];
	int direct;			/* it can be told which game to start with */
	int kinds;			/* of pictures, the best one to show first */
	char kind[ART_KINDS][ART_NAME];	/* the folders in Media\\Artwork */
} emulator;

/* fills it, and games with what it finds (they are KIND_GAME, folder is the
file). 0 if there is nothing to choose from, or if progress said stop */
int emulator_open(emulator *it, library *games, const char *folder, progress_call progress);
/* the picture of this kind of this game: 0 if there is none */
int emulator_art(const emulator *it, int kind, const char *game, char *path, int size);
void emulator_about(const emulator *it, const char *game, about *words);

/* what the emulators from XPort, madmab and others take (their custom_launch_params.h) */
enum { LAUNCH_SIZE = 3072 };
#define LAUNCH_MAGIC 0xEE456777u
/* back: the program to start after it, \\Device\\Harddisk0\\...\\default.xbe. 0 if something is too long */
int emulator_launch(const emulator *it, const char *game, const char *back, uint8_t data[LAUNCH_SIZE]);

#endif
