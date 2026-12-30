/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

RECOMP.H: the part with no screen: which recomps there are, which games on the
drive they fit, and building the custom xbe out of the player's own one.
Never writes to the player's own xbe, only gives it another name when the custom
one has to be the game's default.xbe. In a disc image both are inside: image.h. docs/FORMAT.md has the files. */

#ifndef RECOMP_H
#define RECOMP_H

#include "image.h"

enum
{
	RECOMP_PATCHES = 8, RECOMP_MASKS = 8, RECOMP_NAME = 48, RECOMP_FILE = 40,
	RECOMP_FEATURES = 6, RECOMP_NEXT = 4, RECOMP_LINE = 48, RECOMP_VERSION = 16,
	RECOMPS = 32, INSTALLS = 32
};

typedef struct
{
	uint32_t title, game_size, result_size, masks, edits;
	uint8_t game_hash[32], result_hash[32];
	uint32_t mask[RECOMP_MASKS][2];		/* offset, length */
	int whole;		/* no patch but a complete xbe that is put next to the game, any version of it */
	const uint8_t *data;	/* the complete xbe is here, not in a file (patches.h) */
	const char *files;	/* a folder with more that goes in the image with it, or 0 */
	const char *over;	/* and one with files that go before those: image_grow */
	/* path is somebody's .jmp: for the xbe with one of these codes. What it makes is only known once it was
	put in one, and that was the one with the code made_of */
	int jmp, crcs;
	/* the same, but path is an .xdelta (vcdiff.h). sure: game_hash is of the whole xbe it is for, all of it */
	int delta, sure;
	uint32_t crc[8], made_of;
	char path[PATH_SIZE];
} recomp_patch;

typedef struct
{
	char name[RECOMP_NAME], play[RECOMP_NAME], version[RECOMP_VERSION], file[RECOMP_FILE];
	/* a line each: what is in it, and what its makers are working on */
	char feature[RECOMP_FEATURES][RECOMP_LINE], next[RECOMP_NEXT][RECOMP_LINE];
	int features, nexts;
	char newest[RECOMP_VERSION];	/* the one that is out, "" when this is it. Not from recomp.ini */
	char instead[32];	/* words in the notes of patches that are the same thing: patches.c leaves those out */
	int patches;
	recomp_patch patch[RECOMP_PATCHES];
} recomp;

/* what a game on the drive is to a recomp */
enum
{
	INSTALL_UNKNOWN,	/* the right game, but not a version there is a patch for */
	INSTALL_RETAIL,		/* can be set up */
	INSTALL_OLD,		/* set up, by another version of the patch */
	INSTALL_READY,
	INSTALL_PACKED		/* a disc image that cannot grow: has to be unpacked to a folder first */
};

typedef struct
{
	int recomp, patch, state;
	char folder[PATH_SIZE];		/* no slash at the end */
	char image[64];				/* its file in that folder, "" when it is a normal folder */
	uint8_t hash[32];			/* of the player's own xbe as it is */
	int away;		/* a custom version is default.xbe now, the player's own one has RECOMP_ORIGINAL for a name
					(or is still in the image) */
	int on;			/* and it is this recomp's */
	int both;		/* it is there with patches on top of it: then its xbe is PATCHES_XBE */
	int patched;	/* default.xbe is that one now, with or without this recomp */
} recomp_install;

/* while a custom version is default.xbe. The note says which one it is */
#define RECOMP_ORIGINAL "default-original.xbe"
#define RECOMP_NOTE "default-original.txt"
/* patches.c: the name of its xbe while it is not in use */
#define PATCHES_XBE "patched.xbe"

enum
{
	RECOMP_OK,
	RECOMP_CANT_READ,
	RECOMP_CANT_WRITE,		/* nearly always a full drive */
	RECOMP_WRONG_GAME,
	RECOMP_BAD_PATCH,
	RECOMP_BAD_IMAGE,
	RECOMP_STOPPED,
	RECOMP_IN_THE_WAY,
	RECOMP_NO_MEMORY,
	RECOMP_NO_PATCHES,		/* what is on top of it is not in the patches folder any more */
	RECOMP_CLASH = 100		/* patches_why() */
};

/* reads every <folder>/<name>/recomp.ini; how many were good. Ones it cannot
use are left out and counted in *bad */
int recomps_load(recomp *list, int size, const char *folder, int *bad);

/* is what is in this folder a recomp it can use? */
int recomp_good(const char *folder);

/* looks for the games in one drive (or folder): adds to list, new count.
Beside a disc image there is a small default.xbe that starts it, and most have
the game's title id: only thorough looks inside every image, which takes
minutes on a drive with a thousand */
/* how many games recomps_find went past, of any kind. Whoever starts looking sets it to 0 */
extern int recomps_seen;
int recomps_find(const recomp *list, int count, const char *root, int thorough,
	recomp_install *installs, int found, int size, progress_call progress);

/* so that it does not have to look every time. recall: how many it has put in
installs, or -1 to go and look (no list, or it was for other recomps) */
int recomps_remember(const recomp *list, int count, const recomp_install *installs, int found,
	const char *path);
int recomps_recall(const recomp *list, int count, recomp_install *installs, int size,
	const char *path, progress_call progress);

/* takes out images that cannot grow of games that are there unpacked too, new count */
int recomps_tidy(recomp_install *installs, int found);

/* what state is it in now? */
int recomp_check(const recomp *list, recomp_install *install, progress_call progress);

/* makes the custom xbe. Whatever goes wrong, the one that was there is still
there, and nothing half done is left over. When there are patches in the game they stay in:
it is made again with this below them. Do recomp_check after it, that can be in use already */
int recomp_build(const recomp *list, const recomp_install *install, progress_call progress);

/* unpacks a packed one: *install is the new folder then. where is a folder like
E:\Games to put it in; recomp_room says how much space it takes (0: broken) */
uint64_t recomp_room(const recomp_install *install);
int recomp_unpack(const recomp *list, recomp_install *install, const char *where,
	progress_call progress);

/* which one is the game's default.xbe, so what any dashboard starts: this custom
version (it has to be ready) or the player's own. Only names change, or some
bytes of an image. Do
recomp_check after it */
int recomp_use(const recomp *list, const recomp_install *install, int custom, progress_call progress);

/* the player's own is default.xbe again after it, or with patches on top the player's own with those */
int recomp_remove(const recomp *list, const recomp_install *install);

/* the xbe to start: the custom one or the player's own. For an image it is the
small one that starts the image, and that starts the one that is in use */
void recomp_xbe_path(const recomp *list, const recomp_install *install, int custom, char *path);

/* when the power went out halfway recomp_use: the player's own default.xbe gets its name back */
void recomp_mend(const char *folder);

/* title id of the default.xbe in a folder, or inside an image. 0: no idea */
uint32_t recomp_title(const char *folder, const char *image_file);

/* the player's own xbe in memory, with room for more behind it. Free *data. name:
0 for default.xbe, or another file next to it, in an image the one the game came with */
int recomp_own(const recomp_install *install, const char *name, uint32_t more, uint8_t **data, uint32_t *size,
	uint32_t *room, progress_call progress);

/* the pieces a .rcp puts in, in order: for patches.c, that has the game in memory */
int recomp_pieces(const recomp_patch *patch, void *with, int (*put)(void *with, uint32_t at, const uint8_t *data, uint32_t length));

const char *recomp_error(int error);

/* patch->path, a .jmp or .xdelta, into an xbe in memory. data can move and grow */
int recomp_put(const recomp_patch *patch, uint8_t **data, uint32_t *size);

#endif
