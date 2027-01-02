/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

HERE.H: a launcher that tells the store somebody is in it, and hears who of their
friends is where, and links their Discord. The same words the games use
(social.h in xboxgames-online, docs/SOCIAL.md of the store), but only the few a
launcher needs: no matches, no rooms.

No sockets, files or allocation in here: here_ask writes what to POST, here_answer
reads what came back. */

#ifndef HERE_H
#define HERE_H

#include "link.h"

#include <stdint.h>

#define HERE_TEXT 4200		/* room for either way */

enum { HERE_FRIENDS = 6, HERE_NAME = 42, HERE_WORDS = 50, HERE_NEWS = 110 };

enum
{
	DISCORD_UNKNOWN,	/* the store has not said yet */
	DISCORD_OFF,		/* it cannot be linked here */
	DISCORD_NONE,		/* not linked */
	DISCORD_BUSY,		/* a code is on its way */
	DISCORD_CODE,		/* code: for discord.com/activate, or with /link when by_bot */
	DISCORD_LINKED,		/* name, and shown: one of these */
	DISCORD_WRONG		/* words */
};
enum { SHOWN_CANNOT, SHOWN_NO, SHOWN_YES, SHOWN_ASK /* it has to be allowed first: here_discord(HERE_START) */ };

typedef struct { char name[HERE_NAME], game[HERE_WORDS], text[HERE_WORDS]; int open; } here_friend;

/* what the store said last. UTF-8 */
typedef struct
{
	int discord, shown, by_bot;
	char discord_name[HERE_NAME], code[14], words[82];
	int on, unread;				/* how many friends are on, and the first of them */
	here_friend friends[HERE_FRIENDS];
	char event[HERE_WORDS], event_game[HERE_WORDS];	/* the next game night, "" for none */
	int event_minutes;			/* 0: it is on */
} here_seen;

enum { HERE_NOTHING, HERE_START, HERE_STOP, HERE_SHOW, HERE_HIDE };

typedef struct
{
	link_account account;
	char app[12], version[16], nonce[33], id[17];
	uint8_t key[32], session[32];
	int live, leaving, gone;		/* gone: the console is not linked any more, by the store's word */
	unsigned number;
	int order, sent;			/* what to do about discord, and what the answer that is awaited is for */
	int failures;
	here_seen seen;
	char news[HERE_NEWS];			/* something to tell them, once: taken by setting it to "" */
	/* what they were told already */
	char open[HERE_FRIENDS][HERE_NAME], events[4][24];
	long noted;
} here_client;

/* random: 48 bytes from a cryptographic source, wiped here. app: nomad or pharos */
void here_start(here_client *it, const link_account *account, const char *app, const char *version, uint8_t *random);
/* what is next about discord, HERE_START and so on */
void here_discord(here_client *it, int order);
/* the text to POST to path, 0 when there is no room (size: HERE_TEXT) */
int here_ask(here_client *it, char *text, int size, const char **path);
/* status: 0 when nothing answered. In how many seconds to ask again. The text is cut up.
After here_leave there is nothing more to ask once it->live is 0 */
int here_answer(here_client *it, int status, char *text);
/* they went away: the next here_ask says so */
void here_leave(here_client *it);

#endif
