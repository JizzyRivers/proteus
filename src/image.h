/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

IMAGE.H: games that are one big disc image on the drive (.cci or .iso, whole or
in parts: name.1.cci, name.2.cci ...). Reads them, puts another default.xbe in
them, and unpacks them to a normal folder. The .cci format is from Team Resurgent's FORMAT.md in libCCI. */

#ifndef IMAGE_H
#define IMAGE_H

#include "files.h"

enum { SECTOR = 2048, IMAGE_PARTS = 9, IMAGE_RUN = 64, IMAGE_INDEX = 2048 };

typedef struct
{
	file from;
	uint32_t sectors, size;
	uint64_t index;		/* where a .cci's index is, 0 for an .iso */
} image_part;

typedef struct
{
	int parts;
	image_part part[IMAGE_PARTS];
	uint32_t start;		/* the game's first sector: not 0 in a copy of the whole disc */
	uint32_t root, root_size;
	/* another default.xbe was added at the end. The game's own is still where it
	was: a few bytes say which of the two the game has */
	int grown, on;
	int left_over;		/* the power went out while adding or removing it: only useless bytes */
	uint8_t note[3 * SECTOR];
	uint64_t put;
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

/* one thing in a folder of the game. path is "" for the main folder, or like
levels\\one. 0 if there is no such folder. Goes on until found says 0 */
int image_list(image *disc, const char *path, int (*found)(void *with, const char *name, int folder, uint32_t size), void *with);

/* a file in the game's main folder */
int image_find(image *disc, const char *name, uint32_t *sector, uint32_t *size);

/* The other default.xbe. For it the image grows: behind all that is there comes a
note (how it was before), a copy of the main folder that has the other xbe, that
xbe, and for a .cci a new index. Then the header of the .cci says where the new
index is, and last the volume sector says which main folder it is. Undoing it
puts these two back and cuts the end off: every byte is as it was.

name is for who put it there. Open it with image_change for these */
enum { GROWN_NAME = 40 };
int image_change(image *disc, const char *path);
/* image_find finds files of: the changed game, or the one it was */
void image_look(image *disc, int custom);
const char *image_grown_name(const image *disc);
/* is there a place for an xbe this long? No drive has files of 4 GB */
int image_fits(image *disc, uint32_t length);
/* begin, then image_put until all of the xbe is there, then finish. After that
it is there but not in use; close it and open it again to see it.
files: a folder on the drive, or 0. All that is in there goes in with the xbe, in
the same folders, over or next to what the game has. over: the same with files for
the main folder only, 0 or it has at least one. They go before those in files */
int image_grow(image *disc, const char *name, uint32_t length, const char *files, const char *over);
/* after opening it again: are all of those files in there, as they are in the folder? */
int image_has(image *disc, const char *files, const char *over);
int image_put(image *disc, const void *data, uint32_t length);
int image_finish(image *disc);
int image_switch(image *disc, int custom);
/* also takes away what is left over or half done */
int image_shrink(image *disc);

/* room it needs on the drive, 0 if the image is broken */
uint64_t image_room(image *disc);

enum { UNPACK_OK, UNPACK_BROKEN, UNPACK_CANT_WRITE, UNPACK_STOPPED };

/* default.xbe comes last, so a folder that is not finished never looks like a
game. When it goes wrong what it wrote is deleted again */
int image_unpack(image *disc, const char *folder, progress_call progress);

#endif
