/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CONSOLE.H: the xbox itself: its fan, light, clock and memory chip */

#ifndef CONSOLE_H
#define CONSOLE_H

/* percent, 0: it does it itself again */
void console_fan(int percent);
/* LIGHT_ of settings.h */
void console_light(int which);
/* degrees, 0 when it does not say */
void console_heat(int *cpu, int *board);
/* the zone that is set in the xbox, minutes. Without summer time */
int console_zone(void);
/* "21:45", or "" when the clock was never set */
void console_clock(char *words, int size, int zone);
/* asks a time server and sets the clock, 0 if that did not work. The network has to
be up, and it can take some seconds */
int console_ask_time(void);
/* all 256 bytes of it in a file, 0 if not */
int console_eeprom(const char *path);

#endif
