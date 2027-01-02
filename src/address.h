/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

ADDRESS.H: gets this xbox an address. Nxdk uses what is saved in the xbox's own network settings, n with
an address by hand in there it never asks anybody: on another network (a laptop that shares its wifi is
192.168.137.x) that one fits nowhere. So when nobody has the router's address that is saved, it asks for
one like with automatic. What is saved stays like it is, n when nobody answers it is used after all. */

#ifndef ADDRESS_H
#define ADDRESS_H

/* instead of nxNetInit(NULL), until it says yes. Takes up to 10 seconds. 0: the card did not start, n it can be called again */
int address_start(void);
int address_there(void);
/* after address_start, with the cable in: looks if a router that was put in by hand is there, n asks for an
address when it is not. Takes up to 20 seconds then, and no time when the settings are on automatic. stop: may be 0 */
void address_check(const volatile long *stop);
/* asks for one again right now, when none came: lwip waits longer n longer */
void address_ask(void);
/* "192.168.137.20, router 192.168.137.1" + ", by hand" */
void address_words(char *to, int size);

#endif
