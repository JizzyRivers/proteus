/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SETTINGS.H: what people set in pharos, in a text file next to it that a pc can
change too */

#ifndef SETTINGS_H
#define SETTINGS_H

enum { ZONE_OF_XBOX = 9999 };
enum { FILM_OFF, FILM_SILENT, FILM_LOUD, FILM_WAYS };
enum { LIGHT_AUTO, LIGHT_GREEN, LIGHT_ORANGE, LIGHT_RED, LIGHT_OFF, LIGHTS };

typedef struct
{
	char skin[43];			/* a folder in skins, "" is the clay one */
	char password[32];		/* of the ftp server */
	int ftp, open_c;
	int art;			/* 1: the games' own pictures behind everything, 0: always the clay */
	int get_art;			/* 1: gets the pictures of games that have none */
	int film;			/* the videos: FILM_ */
	int saver;			/* minutes, 0 never */
	int fan;			/* percent, 0: the xbox does it itself */
	int light;
	int update;			/* 1: looks for a newer pharos after a start */
	int net_clock, zone;		/* minutes before (+) or after london */
} settings;

extern const char *const light_words[LIGHTS], *const film_words[FILM_WAYS];

void settings_plain(settings *out);
/* cuts text up. What it does not know or is nonsense stays like it was */
void settings_read(settings *out, char *text);
/* how long it is */
int settings_write(const settings *from, char *text, int size);

#endif
