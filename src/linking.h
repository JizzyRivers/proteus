/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LINKING.H: nomad's network: what is out, the updates, and files for patches, in a
thread of its own; main.c draws what it says here. Harbor has the other half (harbor.h). */

#ifndef LINKING_H
#define LINKING_H

#include "harbor.h"

typedef struct linking_state
{
	harbor_state harbor;
	char getting[60];		/* what it gets for an update: the folder of a recomp or "proteus 0.9.9", "" while it gets none */
	int got;			/* how much of it, in percent: -1 if nobody knows */
	char trouble[80];		/* why there is no network, "" while there is one or nobody has looked */
} linking_state;

/* first of all, when E: is there: reads who it is linked to, and harbor.h starts */
void linking_open(const char *version);
/* stops getting a file */
void linking_stop(void);
void linking_get(linking_state *state);
/* asks the store what is out, and the repos of the games, in the background. 0: there is no cable, or it
does not know yet, right after the start */
int linking_ask_newest(const char *version);
/* 1 and what it answered, once: for newest_find */
int linking_newest(char *answer, int size);
/* once what of these, when update.c got something new: it waits to be taken. It looks after ask_newest did */
int linking_updates(void);
enum { UPDATED_GAMES = 1, UPDATED_ITSELF };
/* when ask_newest has said 0 for some seconds: there really is no cable */
void linking_no_cable(void);
/* 1 while ask_newest is not through with all of it */
int linking_asking(void);
/* gets a file, in the same thread. 0 if that is busy with something else,
-1 without a cable */
int linking_fetch(const char *link, const char *path);
/* 1 while it is busy, and how far it is. 0: done, words say what went wrong or are "" */
int linking_fetching(int *percent, char *words, int size);
/* before another xbe is started: the network card has to stop writing to memory */
void linking_shut_down(void);

#endif
