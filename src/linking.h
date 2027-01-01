/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

LINKING.H: links this Xbox to its owner's account on Harbor, the
online side of xboxhomebrew.store. It does its work in a thread of its own; main.c draws what it says here. */

#ifndef LINKING_H
#define LINKING_H

enum
{
	LINKING_IDLE,      /* user: whose Xbox it is, "" if it is not linked */
	LINKING_BUSY,      /* words: what it is doing */
	LINKING_CODE,      /* code: to type in on the website */
	LINKING_FAILED     /* words: why */
};

typedef struct linking_state
{
	int step;
	char user[64], code[8], words[80];
	char name[40], key[5];		/* what this Xbox is called, and its key's name on the website: "" if none */
	char getting[60];		/* what it gets for an update: the folder of a recomp or "proteus 0.9.7", "" while it gets none */
	int got;			/* how much of it, in percent: -1 if nobody knows */
	char trouble[80];		/* why there is no network, "" while there is one or nobody has looked */
} linking_state;

/* reads who it is linked to, from E: */
void linking_look(void);
void linking_start(void);
/* it goes back to LINKING_IDLE, a moment later */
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
