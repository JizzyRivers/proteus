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
	int base;		/* 0, or it is not a patch but a recomp of this game that they go on top of: which + 1 */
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
	int base_was;			/* that recomp was in use when this was opened */
	recomp custom;
	recomp_install install;
} patch_sheet;

/* reads what is in the patches folder, how many patches */
int patches_load(const char *folder, progress_call progress);

/* n what is in this one too */
int patches_load_more(const char *folder, progress_call progress);

/* one game: what is in this folder. There do not have to be patches for it. 0: no game, or it does not say which */
int patches_game(const char *folder, const char *name, patch_game *game);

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
enum { PATCHES_CLASH = RECOMP_CLASH };
int patches_apply(patch_sheet *sheet, char *why, int size, progress_call progress);
/* the switch of a row. There can be only one recomp */
void patches_turn(patch_sheet *sheet, int row);

/* ---------- together with recomps

The game gets one xbe with everything in it, made from the player's own one every time: first the
recomp, then the patches. So it is the same whichever was put in first. */

/* what the recomps are, and where the patches folder is, for when a recomp has to go below patches */
void patches_with(const recomp *list, int count, const char *folder);

/* for recomp.c. there: patches are in this game. both: 1 this recomp is below them, 2 another version of it
is; then made and size are of the whole. join: makes it again with or without this recomp, a RECOMP_ error */
int patches_there(const recomp_install *install);
int patches_both(const char *folder, const char *play, const recomp_patch *patch, uint8_t made[32], uint32_t *size);
int patches_join(const recomp *list, const recomp_install *install, int with, progress_call progress);
const char *patches_why(void);

/* ---------- all of it out for a while

For who wants every game on the drive to be exactly what it was, like before running XCAT, that looks at every
file and sends in what it does not know. rest writes in the file at path what is in this game, and only then takes
it all out. awake puts everything in the list in again; what did not work stays in the list. resting: how many are in it */
int patches_rest(const patch_game *game, patch_sheet *sheet, const char *path, progress_call progress);
int patches_awake(patch_sheet *sheet, const char *path, int *left, progress_call progress);
int patches_resting(const char *path);

/* a .jmp as a recomp: the game and versions it is for; and into an xbe in memory, that can move and grow */
int patches_jmp_head(const char *path, uint32_t *title, uint32_t crc[8], int *crcs);
int patches_jmp_put(const char *path, uint8_t **data, uint32_t *size);
uint32_t patches_crc(const uint8_t *data, uint32_t length);

/* Jay's collection, for the button that gets it. (he said it is fine, 2026) */
#define PATCHES_JAY "https://github.com/JayYardley/Xbox-Magic-Patches-by-Jay/archive/refs/heads/main.zip"
#define PATCHES_JAY_FILE "jays-magic-patches.zip"
/* is this a whole .zip with patches in it? how many */
int patches_count(const char *path);

/* Files next to an image, in a folder with this name: with the patches they go in
the image, in the same places. A normal game's go in its folder right away */
#define PATCH_FILES_FOLDER "proteus-files"

#endif
