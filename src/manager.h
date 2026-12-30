/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

MANAGER.H: the files of the drives: what is in a folder, and copying, moving and
deleting. It never writes over something that is there already. */

#ifndef MANAGER_H
#define MANAGER_H

#include "files.h"

enum { ENTRIES = 3000, ENTRY_LETTERS = 96 * 1024, NAME_MOST = 42 };

typedef struct { const char *name; uint32_t size; uint8_t folder, marked; } entry;

typedef struct
{
	char path[PATH_SIZE];		/* "" is where the drives are */
	entry list[ENTRIES];
	int count, full, row, marked;
	uint32_t used;
	char letters[ENTRY_LETTERS];
} manager;

/* drives: "CEFG". pick: the row goes to that name, 0 for the first */
void manager_drives(manager *all, const char *drives, const char *pick);
/* 0: could not, nothing changed */
int manager_open(manager *all, const char *path, const char *pick);
/* the folder of a path, and what is behind the last slash. "" for "F:" */
void manager_split(const char *path, char *folder, const char **name);
/* path and name in one, 0 if that is too long for the xbox */
int manager_join(char *to, const char *folder, const char *name);
/* what is wrong with a name for the xbox, or 0 */
const char *manager_name(const char *name);

/* ---------- work. Only one at a time */

enum { WORK_COPY, WORK_MOVE, WORK_DELETE };

typedef struct
{
	int what;
	volatile int running, stop, done;	/* done: it ended, somebody has to look */
	int good;
	volatile uint32_t files, all_files;
	volatile uint64_t bytes, all_bytes;
	char name[64], trouble[100];
} work;

extern work working;

/* remembers the marked ones, or the picked one when none is. How many */
int work_take(const manager *from, int what);
int work_taken(void);			/* how many of them wait to be put down */
int work_taken_what(void);
void work_forget(void);
/* 0 if it cannot be done, why is in working.trouble. Then work_run does it, on any thread */
int work_ready(const char *to);
void work_run(void);

#endif
