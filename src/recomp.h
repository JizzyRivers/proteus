/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

RECOMP.H: the part with no screen: which recomps there are, which games on the
drive they fit, and building the custom xbe out of the player's own one.
Never writes to the player's own xbe. docs/FORMAT.md has the files. */

#ifndef RECOMP_H
#define RECOMP_H

#include "files.h"

enum
{
	RECOMP_PATCHES = 8, RECOMP_MASKS = 8, RECOMP_NAME = 48, RECOMP_FILE = 40,
	RECOMPS = 32, INSTALLS = 32
};

typedef struct
{
	uint32_t title, game_size, result_size, masks, edits;
	uint8_t game_hash[32], result_hash[32];
	uint32_t mask[RECOMP_MASKS][2];		/* offset, length */
	char path[PATH_SIZE];
} recomp_patch;

typedef struct
{
	char name[RECOMP_NAME], play[RECOMP_NAME], version[16], file[RECOMP_FILE];
	int patches;
	recomp_patch patch[RECOMP_PATCHES];
} recomp;

/* what a game on the drive is to a recomp */
enum
{
	INSTALL_UNKNOWN,	/* the right game, but not a version there is a patch for */
	INSTALL_RETAIL,		/* can be set up */
	INSTALL_OLD,		/* set up, by another version of the patch */
	INSTALL_READY
};

typedef struct
{
	int recomp, patch, state;
	char folder[PATH_SIZE];		/* no slash at the end */
	uint8_t hash[32];			/* of default.xbe as it is */
} recomp_install;

enum
{
	RECOMP_OK,
	RECOMP_CANT_READ,
	RECOMP_CANT_WRITE,		/* nearly always a full drive */
	RECOMP_WRONG_GAME,
	RECOMP_BAD_PATCH
};

/* called now and then with how far it is, 0 to 100 */
typedef void (*recomp_progress)(int percent, const char *what);

/* reads every <folder>/<name>/recomp.ini; how many were good. Ones it cannot
use are left out and counted in *bad */
int recomps_load(recomp *list, int size, const char *folder, int *bad);

/* looks for the games in one drive (or folder): adds to list, new count */
int recomps_find(const recomp *list, int count, const char *root,
	recomp_install *installs, int found, int size, recomp_progress progress);

/* what state is it in now? */
int recomp_check(const recomp *list, recomp_install *install, recomp_progress progress);

/* makes the custom xbe. Whatever goes wrong, the one that was there is still
there, and nothing half done is left over */
int recomp_build(const recomp *list, const recomp_install *install, recomp_progress progress);

int recomp_remove(const recomp *list, const recomp_install *install);

/* the xbe to start: the custom one or the player's own */
void recomp_xbe_path(const recomp *list, const recomp_install *install, int custom, char *path);

const char *recomp_error(int error);

#endif
