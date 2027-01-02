/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

HERE.C: see here.h */

#include "here.h"
#include "monocypher/monocypher.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { EVERY = 30, SOON = 3, SEAL = 70 };	/* seconds; letters of the line with the seal */

static void hex(char *to, const uint8_t *from, int size)
{
	int i;

	for (i = 0; i < size; i++)
		sprintf(to + i * 2, "%02x", from[i]);
}

static int is_hex(const char *text, int count)
{
	return (int)strspn(text, "0123456789abcdef") >= count;
}

/* BLAKE2b-512 of all of these, the first half of it */
static void hash(uint8_t out[32], const char *what, const void *key, size_t key_size, const char *text, size_t size)
{
	crypto_blake2b_ctx sum;
	uint8_t all[64];

	crypto_blake2b_init(&sum, 64);
	crypto_blake2b_update(&sum, (const uint8_t *)what, strlen(what));
	crypto_blake2b_update(&sum, key, key_size);
	crypto_blake2b_update(&sum, (const uint8_t *)text, size);
	crypto_blake2b_final(&sum, all);
	memcpy(out, all, 32);
	crypto_wipe(all, sizeof(all));
}

static void forget_session(here_client *it)
{
	it->live = 0;
	it->number = 0;
	crypto_wipe(it->session, sizeof(it->session));
}

void here_start(here_client *it, const link_account *account, const char *app, const char *version, uint8_t *random)
{
	memset(it, 0, sizeof(*it));
	it->account = *account;
	snprintf(it->app, sizeof(it->app), "%s", app);
	snprintf(it->version, sizeof(it->version), "%s", version);
	/* (every session has a key that invites are sealed for. Nobody can invite a launcher, so the other half goes) */
	crypto_x25519_public_key(it->key, random);
	hex(it->nonce, random + 32, 16);
	crypto_wipe(random, 48);
}

void here_discord(here_client *it, int order) { it->order = order; }
/* (another number: what was on its way may have arrived, and then its number only gets the same answer) */
void here_leave(here_client *it) { it->leaving = 1; it->sent = 0; }

int here_ask(here_client *it, char *text, int size, const char **path)
{
	static const char *const orders[] = { "discord\n", "discord\tstart\n", "discord\tstop\n", "discord\tshow\t1\n", "discord\tshow\t0\n" };
	uint8_t seal[32], key[17];
	char public[65];
	int at;

	if (size < 500)
		return 0;
	if (!it->live)
	{
		hex(public, it->key, 32);
		at = snprintf(text, size, "hello\t%s\t%s\t%s\t%s\t%s", it->account.id, it->nonce, public, it->app, it->version);
		memcpy(key, it->account.secret, 16);
		key[16] = '\n';
		hash(seal, "xbhs hello\n", key, 17, text, at);
		crypto_wipe(key, sizeof(key));
		text[at++] = '\n';
		*path = "/api/social/v1/hello";
	}
	else
	{
		/* (the same number again gets the same answer: so it has to say the same) */
		if (!it->sent)
		{
			it->number++;
			it->sent = (it->leaving ? HERE_NOTHING : it->order) + 1;
			it->order = HERE_NOTHING;
		}
		at = snprintf(text, size, "%s\t%u\nat\tmenu\t\t0\nmail\n%s", it->id, it->number, it->leaving ? "bye\n" : orders[it->sent - 1]);
		hash(seal, "xbhs up\n", it->session, 32, text, at);
		*path = "/api/social/v1/turn";
	}
	at += snprintf(text + at, size - at, "seal\t");
	hex(text + at, seal, 32);
	strcpy(text + at + 64, "\n");
	return at + 65;
}

/* cuts the line with the seal off. 0: not from the store */
static int opened(const uint8_t *key, char *text)
{
	size_t length = strlen(text);
	uint8_t seal[32];
	char right[65];
	int i, wrong = 0;

	if (length <= SEAL || text[length - 1] != '\n' || text[length - SEAL - 1] != '\n' || strncmp(text + length - SEAL, "seal\t", 5))
		return 0;
	hash(seal, "xbhs down\n", key, 32, text, length - SEAL);
	hex(right, seal, 32);
	for (i = 0; i < 64; i++)
		wrong |= right[i] ^ text[length - 65 + i];
	text[length - SEAL] = 0;
	return !wrong;
}

static char *field(char **line)
{
	char *start = *line, *end = strchr(start, '\t');

	if (end)
		*end = 0;
	*line = end ? end + 1 : start + strlen(start);
	return start;
}

/* never half a letter at the end */
static void copy(char *to, int size, const char *from)
{
	int i;

	for (i = 0; from[i] && i < size - 1; i++)
		to[i] = (unsigned char)from[i] < ' ' ? ' ' : from[i];
	if ((from[i] & 0xC0) == 0x80)
	{
		while (i && (to[i - 1] & 0xC0) == 0x80)
			i--;
		i -= i > 0;
	}
	to[i] = 0;
}

static int welcome(here_client *it, char *text)
{
	char id[17], nonce[33], key[84];

	/* session TAB 16 hex TAB 32 hex TAB name */
	if (strncmp(text, "session\t", 8) || !is_hex(text + 8, 16) || text[24] != '\t' || !is_hex(text + 25, 32) || text[57] != '\t')
		return 0;
	memcpy(id, text + 8, 16);
	memcpy(nonce, text + 25, 32);
	id[16] = nonce[32] = 0;
	snprintf(key, sizeof(key), "%s\n%s\n%s", it->account.secret, it->nonce, nonce);
	hash(it->session, "xbhs social\n", key, strlen(key), "", 0);
	crypto_wipe(key, sizeof(key));
	if (!opened(it->session, text))
		return 0;
	strcpy(it->id, id);
	it->number = 0;
	it->live = 1;
	/* (what was on its way goes again) */
	if (it->sent && !it->order)
		it->order = it->sent - 1;
	it->sent = 0;
	return 1;
}

static void discord(here_seen *to, char *line)
{
	static const char *const words[] = { "", "off", "none", "busy", "code", "linked", "wrong" };
	const char *what = field(&line);
	int i;

	for (i = DISCORD_OFF; i <= DISCORD_WRONG && strcmp(what, words[i]); i++)
		;
	to->discord = i > DISCORD_WRONG ? DISCORD_UNKNOWN : i;
	if (i == DISCORD_CODE)
	{
		to->by_bot = !strcmp(field(&line), "bot");
		copy(to->code, sizeof(to->code), field(&line));
	}
	else if (i == DISCORD_LINKED)
	{
		copy(to->discord_name, sizeof(to->discord_name), field(&line));
		to->shown = *line == '0' ? SHOWN_NO : *line == '1' ? SHOWN_YES : *line == '2' ? SHOWN_ASK : SHOWN_CANNOT;
	}
	else if (i == DISCORD_WRONG)
		copy(to->words, sizeof(to->words), line);
}

static int in(const char *name, const char *list, int size, int count)
{
	int i;

	for (i = 0; i < count; i++)
		if (!strncmp(list + i * size, name, size - 1))
			return 1;
	return 0;
}

/* one thing at a time: what has no room now is still new with the next answer */
static void tell(here_client *it, char *note, char *event)
{
	const here_seen *seen = &it->seen;
	char still[HERE_FRIENDS][HERE_NAME];
	int i, count = 0;

	memset(still, 0, sizeof(still));
	for (i = 0; i < seen->on && i < HERE_FRIENDS; i++)
	{
		const here_friend *one = &seen->friends[i];

		if (!one->open)
			continue;
		if (!in(one->name, it->open[0], HERE_NAME, HERE_FRIENDS))
		{
			if (it->news[0])
				continue;
			snprintf(it->news, sizeof(it->news), "%s has a room open in %s", one->name, one->game);
		}
		strcpy(still[count++], one->name);
	}
	memcpy(it->open, still, sizeof(still));
	if (event && !it->news[0] && seen->event_minutes <= 15 && !in(event, it->events[0], sizeof(it->events[0]), 4))
	{
		if (seen->event_minutes)
			snprintf(it->news, sizeof(it->news), "in %d min: %s", seen->event_minutes, seen->event);
		else
			snprintf(it->news, sizeof(it->news), "on now: %s", seen->event);
		memmove(it->events[1], it->events[0], sizeof(it->events) - sizeof(it->events[0]));
		snprintf(it->events[0], sizeof(it->events[0]), "%s", event);
	}
	if (note && !it->news[0])
	{
		long id = atol(field(&note));
		const char *from = field(&note), *kind = field(&note);

		if (id > it->noted)
		{
			it->noted = id;
			snprintf(it->news, sizeof(it->news), !strcmp(kind, "voice") ? "%s sent u a voice message" : "%s: %s", from, field(&note));
		}
	}
	/* (cut off: never half a letter) */
	if ((i = (int)strlen(it->news)) == sizeof(it->news) - 1)
	{
		while (i && (it->news[i - 1] & 0xC0) == 0x80)
			i--;
		if (i && (it->news[i - 1] & 0xC0) == 0xC0)
			it->news[i - 1] = 0;
	}
}

static void read_all(here_client *it, char *text)
{
	here_seen *to = &it->seen;
	char *line, *next, *note = 0, *event = 0;
	long newest = it->noted;

	memset(to, 0, sizeof(*to));
	for (line = text; *line; line = next)
	{
		const char *what;

		next = line + strcspn(line, "\n");
		if (*next)
			*next++ = 0;
		what = field(&line);
		if (!strcmp(what, "discord"))
			discord(to, line);
		else if (!strcmp(what, "unread"))
			to->unread = atoi(line);
		else if (!strcmp(what, "note") && atol(line) > newest)
		{
			newest = atol(line);
			note = line;
		}
		else if (!strcmp(what, "event") && !to->event[0])
		{
			event = field(&line);
			copy(to->event, sizeof(to->event), field(&line));
			to->event_minutes = atoi(field(&line));
			copy(to->event_game, sizeof(to->event_game), line);
		}
		else if (!strcmp(what, "friend"))
		{
			const char *name = field(&line);

			if (*field(&line) == '0')
				continue;
			if (to->on < HERE_FRIENDS)
			{
				here_friend *one = &to->friends[to->on];

				copy(one->name, sizeof(one->name), name);
				copy(one->game, sizeof(one->game), field(&line));
				field(&line);
				copy(one->text, sizeof(one->text), field(&line));
				one->open = *line == '1';
			}
			to->on++;
		}
	}
	tell(it, note, event);
}

static int later(here_client *it, int least)
{
	int wait = 5 << (it->failures < 6 ? it->failures : 6);

	it->failures++;
	return wait > least ? wait : least;
}

int here_answer(here_client *it, int status, char *text)
{
	if (status != 200)
	{
		const char *what = strncmp(text, "error\t", 6) ? "" : text + 6;

		if (!strncmp(what, "account\t", 8))
		{
			it->gone = 1;
			forget_session(it);
			return later(it, 600);
		}
		/* (the store started again, or forgot us) */
		if (!strncmp(what, "session\t", 8) || !strncmp(what, "old\t", 4))
		{
			forget_session(it);
			return later(it, 0);
		}
		/* (a store that does not know launchers) */
		return later(it, !strncmp(what, "game\t", 5) ? 1800 : 0);
	}
	if (!it->live)
	{
		if (!welcome(it, text))
		{
			forget_session(it);
			return later(it, 60);
		}
		return 0;
	}
	if (!opened(it->session, text) || strncmp(text, "ok\t", 3) || strtoul(text + 3, 0, 10) != it->number)
		return later(it, 0);
	it->sent = 0;
	it->failures = it->gone = 0;
	if (it->leaving)
	{
		it->leaving = 0;
		forget_session(it);
		return EVERY;
	}
	read_all(it, text);
	return it->order ? 0 : it->seen.discord == DISCORD_BUSY || it->seen.discord == DISCORD_CODE ? SOON : EVERY;
}
