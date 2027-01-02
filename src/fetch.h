/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FETCH.H: a file from a web server, right onto the drive. https if the link says
so (secure.h), and then nothing on the way there goes without. With plain http
nobody can be sure of what comes back: only for files that are not programs. */

#ifndef FETCH_H
#define FETCH_H

#include <stdint.h>

/* the address of a host, 0 if there is none */
typedef int (*fetch_find)(const char *host, int port, unsigned char address[4]);

/* random bytes nobody can guess */
typedef void (*fetch_luck)(unsigned char *to, int size);

/* 0 when it is all there, else why not. percent: how far it is, for whoever
wants to look (-1: no idea). It stops soon after stop is not 0 */
const char *fetch_file(const char *link, const char *path, fetch_find find, fetch_luck luck,
	volatile int *percent, const volatile long *stop);
/* the same for what is no more than so big. fetch_file takes 512 MB */
const char *fetch_most(const char *link, const char *path, uint32_t most, fetch_find find, fetch_luck luck,
	volatile int *percent, const volatile long *stop);

/* http://host:port/path in its parts, safe: https. 0 if it is no such link */
int fetch_split(const char *link, int *safe, char *host, int host_size, int *port, char *path, int path_size);

#endif
