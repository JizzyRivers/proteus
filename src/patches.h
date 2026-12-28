/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PATCHES.H: patches other people made for games (720p, widescreen, 480p ...).
None come with the launcher: whoever wants them puts them in the patches folder,
as a .zip or as loose files. It reads .jmp (Jay's Magic Patches) and .pf (Rocky5's
XBMC4Gamers). docs/PATCHES.md says what it does with them.

The patched xbe is a custom version like a recomp's: recomp.h puts it in the
game's folder or image, and the player's own one stays what it is. */

#ifndef PATCHES_H
#define PATCHES_H

#include "recomp.h"

enum
{
	PATCH_FILES = 1200, PATCH_GAMES = 1024, PATCH_ROWS = 48, PATCH_XBES = 12,
	PATCH_NAME = 48, PATCH_AUTHOR = 28, PATCH_ABOUT = 100, PATCH_LINK = 400
};

typedef struct
{
	uint32_t title;
	char name[PATCH_NAME], folder[PATH_SIZE], image[64];
	int on;		/* there are patches in it */
	int update;	/* a title update in TDATA: the game starts it, not the dashboard */
} patch_game;

/* a switch: a whole patch, or with parent >= 0 a part of that row's patch that
its maker left off */
typedef struct
{
	int file, parent, on;
	int partly;		/* not all of it was found in this version of the game */
	int heavy;		/* 720p, or it says something about 128 MB */
	int more;		/* its maker says it needs other files too */
	char label[PATCH_NAME], author[PATCH_AUTHOR], about[PATCH_ABOUT];
	int out;				/* does not fit: about says what it is for */
	char link[PATCH_LINK];	/* a file it needs that can be fetched, "" if there is none */
} patch_row;

/* Some games have more xbes than default.xbe, and there are patches for those too.
In a normal folder the player's own bond.xbe is called bond-original.xbe while the
patched one is there; in an image it stays where it is */
typedef struct
{
	char name[44];
	uint32_t crc;		/* of the player's own one */
	uint32_t made;		/* of the patched one, 0 if there is none */
	int there;			/* the game has it */
	int put;			/* the patched one is there under its name */
} patch_xbe;

typedef struct
{
	patch_xbe xbe[PATCH_XBES];	/* the ones the patches are for, default.xbe first */
	int xbes;
	int plain;				/* its note says that default.xbe is not patched, only others */
	patch_row row[PATCH_ROWS];
	int rows, fit;			/* the ones that fit come first */
	int other, unsure;		/* left out: for another version or another xbe of the game; no way to tell */
	int changed;			/* the switches are not what is in the game now */
	uint32_t crc;			/* of the player's own xbe: what a .jmp calls the version */
	char mine[64];			/* the version of it, in words */
	int extras;				/* there are files that go in its image with the patches */
	recomp custom;
	recomp_install install;
} patch_sheet;

/* reads what is in the patches folder, how many patches */
int patches_load(const char *folder, progress_call progress);

/* the games on a drive there are patches for: adds to games, new count. No game
is opened for it, only the xbe that starts it */
int patches_find(const char *root, patch_game *games, int found, int size, progress_call progress);
void patches_sort(patch_game *games, int found);
/* recall: -1 to go and look */
int patches_remember(const patch_game *games, int found, const char *path);
int patches_recall(patch_game *games, int size, const char *path);

/* which patches fit this game, and which are in it. A RECOMP_ error */
int patches_open(const patch_game *game, patch_sheet *sheet, progress_call progress);

/* makes the game what the switches say. With all of them off the game is as it
was. why is for the player when two of them do not go together */
enum { PATCHES_CLASH = 100 };
int patches_apply(patch_sheet *sheet, char *why, int size, progress_call progress);

/* Files next to an image, in a folder with this name: with the patches they go in
the image, in the same places. A normal game's go in its folder right away */
#define PATCH_FILES_FOLDER "proteus-files"

#endif
