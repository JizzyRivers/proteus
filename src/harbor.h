/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

HARBOR.H: this Xbox on Harbor, the online side of xboxhomebrew.store, for nomad n
pharos: whose it is (linking it), that they are in here, which of their friends
are on, and their Discord. A thread of its own does it, with the network the
launcher has started. Without an account it asks nobody anything. */

#ifndef HARBOR_H
#define HARBOR_H

#include "online/here.h"

enum
{
	HARBOR_IDLE,       /* user: whose Xbox it is, "" if it is not linked */
	HARBOR_BUSY,       /* words: what it is doing */
	HARBOR_CODE,       /* code: to type in on the website */
	HARBOR_FAILED      /* words: why */
};

/* everything in the letters the screens have: ASCII */
typedef struct
{
	int step;
	char user[64], code[8], words[80];
	char name[40], key[5];		/* what this Xbox is called, and its key's name on the website: "" if none */
	int gone;			/* the website says it is not linked any more */
	here_seen seen;
} harbor_state;

/* 0: the network is there. "": not yet. Or why not. wanted: somebody waits for it, so start it if it is not */
typedef const char *(*harbor_net)(int wanted);

/* reads whose Xbox it is, from E: */
void harbor_look(void);
/* app: nomad or pharos. harbor_look first */
void harbor_start(const char *app, const char *version, harbor_net net);
void harbor_get(harbor_state *state);
/* links this Xbox, and stops that again */
void harbor_link(void);
void harbor_cancel(void);
/* HERE_START, HERE_STOP, HERE_SHOW or HERE_HIDE, for their Discord */
void harbor_discord(int order);
/* something new, once: a friend's room, a game night, a message. 0: nothing */
int harbor_news(char *words, int size);
/* somebody pressed a button: after 15 minutes without one they are not in here any more */
void harbor_touch(void);
/* before another xbe is started, and before the network card stops */
void harbor_stop(void);

/* for fetch.h, for every thread. find does not remember anything */
int harbor_find(const char *host, int port, unsigned char address[4]);
void harbor_luck(unsigned char *to, int size);

#endif
