/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

IMAGE.H: games that are one big disc image on the drive (.cci or .iso, whole or
in parts: name.1.cci, name.2.cci ...). Reads them, and unpacks them to a normal
folder. The .cci format is from Team Resurgent's FORMAT.md in libCCI. */

#ifndef IMAGE_H
#define IMAGE_H

#include "files.h"

enum { SECTOR = 2048, IMAGE_PARTS = 9, IMAGE_RUN = 64, IMAGE_INDEX = 2048 };

typedef struct
{
	file from;
	uint32_t sectors;
	uint64_t index;		/* where a .cci's index is, 0 for an .iso */
} image_part;

typedef struct
{
	int parts;
	image_part part[IMAGE_PARTS];
	uint32_t start;		/* the game's first sector: not 0 in a copy of the whole disc */
	uint32_t root, root_size;
	/* the piece of the index that was read last */
	int index_part;
	uint32_t index_at, index_count;
	uint8_t index[(IMAGE_INDEX + 1) * 4];
	uint8_t raw[IMAGE_RUN * SECTOR], data[IMAGE_RUN * SECTOR];
} image;

/* is this the name of an image, or of the first part of one? */
int image_name(const char *name);

/* 0 if it is not a whole xbox game */
int image_open(image *disc, const char *path);
void image_close(image *disc);
int image_read(image *disc, uint32_t sector, uint32_t count, uint8_t *data);

/* a file in the game's main folder */
int image_find(image *disc, const char *name, uint32_t *sector, uint32_t *size);

/* room it needs on the drive, 0 if the image is broken */
uint64_t image_room(image *disc);

enum { UNPACK_OK, UNPACK_BROKEN, UNPACK_CANT_WRITE, UNPACK_STOPPED };

/* default.xbe comes last, so a folder that is not finished never looks like a
game. When it goes wrong what it wrote is deleted again */
int image_unpack(image *disc, const char *folder, progress_call progress);

#endif
