/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHOP.H: the apps on xboxhomebrew.store: what there is, what is known of one, n
putting one on the drive. Only reading and unpacking in here, nothing of it knows about the
Xbox or the net: shopping.h gets the files for it. */

#ifndef SHOP_H
#define SHOP_H

#include "files.h"

#include <stdint.h>

#define SHOP_SITE "https://xboxhomebrew.store"
enum { SHOP_PAGE = 100 };	/* the store gives no more than this at a time */

enum { SHOP_APPS = 1000, SHOP_LETTERS = 512 * 1024, SHOP_KINDS = 16, SHOP_ID = 48, SHOP_NAME = 64, SHOP_VERSION = 48 };
enum { SHOP_NOT_HERE, SHOP_HERE, SHOP_OLD };

typedef struct
{
	const char *id, *name, *maker, *words, *newest;	/* newest: the id of its newest version */
	uint8_t kind, here;
} shop_app;

typedef struct
{
	int count, kinds;
	char kind[SHOP_KINDS][24];
	shop_app list[SHOP_APPS];	/* by name */
	uint16_t shown[SHOP_APPS];
	int shown_count;
	uint32_t used;
	char letters[SHOP_LETTERS];
} shop;

/* one version of one app, with everything that is needed to get it */
typedef struct
{
	char id[SHOP_ID], version_id[SHOP_ID], version[SHOP_VERSION], date[24], needs[160], news[600];
	char refuse[80];			/* why it is nothing for in here, "" if it is */
	char extra[80];				/* /api/resources/...: the folder of pictures n so on, "" if there is none */
	int which;					/* of its files */
	uint32_t size, extra_size;
} shop_version;

void shop_begin(shop *all);
/* one page of /api/apps. how many were on it, -1 if it is no such thing */
int shop_add(shop *all, const char *text);
void shop_finish(shop *all);
/* kind -1: all, -2: only what is on the drives. search: "" for all. Fills shown */
void shop_show(shop *all, int kind, const char *search);
/* the newest one of /api/apps/ID/versions. 0 if it is no such thing */
int shop_newest(shop_version *to, const char *text, const char *kind);

/* what was put on the drives from here: a line for each, its id, the version's n where it is */
#define SHOP_RECORDS "E:\\XboxHomebrew\\apps.txt"
/* says for all of them if they are here. Whose folder is gone is not */
void shop_look(shop *all, const char *records);
/* where it is, 0 if it is not here */
int shop_where(const char *records, const char *id, char folder[PATH_SIZE]);
int shop_record(const char *records, const char *id, const char *version_id, const char *folder);

/* "Games" for Games, "Apps" for Applications: the folder that the library looks in */
const char *shop_place(const char *kind);
/* a folder for it in there that is not taken. place is "F:\\Games" */
int shop_folder(char folder[PATH_SIZE], const char *place, const char *name);

typedef struct { int files, left_out, more; } shop_done;	/* more: other programs next to the one that starts */
/* unpacks it: folder is where its default.xbe goes. A new folder is gone again when it goes wrong; with update
it goes over what is there, n the settings that were in the way get .old behind them. 0, or why not */
const char *shop_unpack(const char *zip, const char *folder, int update, progress_call progress, shop_done *done);
/* the pictures n the words go next to it. 0 or why not */
const char *shop_unpack_extra(const char *zip, const char *folder, progress_call progress);
/* a folder that was made here, with all that is in it */
void shop_wipe(const char *folder);

#endif
