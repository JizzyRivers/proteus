/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SECURE.H: the s in https: TLS 1.2 with BearSSL (src/bearssl), for a client. The
other side has to show a certificate for its name, from one of the big companies
in roots.h, or nothing goes out or comes in.

It does not touch the network: this says what to send and is given what came. */

#ifndef SECURE_H
#define SECURE_H

#include <stddef.h>

typedef struct secure secure;

/* luck: 32 random bytes nobody can guess. now: seconds since 1970, may be nonsense
(then only what was over before this was built is refused). 0 when out of memory */
secure *secure_start(const char *host, const unsigned char luck[32], unsigned long long now);
void secure_end(secure *line);

/* what has to be sent, 0 if nothing now; then how much of it went */
unsigned char *secure_out(secure *line, size_t *size);
void secure_sent(secure *line, size_t size);
/* where to put what is received, 0 if it wants nothing now; then how much came */
unsigned char *secure_in(secure *line, size_t *size);
void secure_came(secure *line, size_t size);

/* room for something to say, 0 if not now; then how much was put there. It all goes */
unsigned char *secure_room(secure *line, size_t *size);
void secure_say(secure *line, size_t size);
/* what the other side said, 0 if nothing yet; then how much of it was used */
unsigned char *secure_heard(secure *line, size_t *size);
void secure_used(secure *line, size_t size);

/* 1: over, the way it should be (nobody cut it off). 0: still going, -1: broken */
int secure_over(secure *line);
/* why it broke, for on the screen */
const char *secure_wrong(secure *line);

#endif
