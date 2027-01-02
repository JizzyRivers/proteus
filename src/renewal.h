/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

RENEWAL.H: a newer pharos, out of the releases on github. Getting it goes on behind everything
else, on a thread of its own; update_take_self (update.h) puts it in, when somebody said yes. */

#ifndef RENEWAL_H
#define RENEWAL_H

typedef struct
{
	volatile int busy;		/* the thread is there */
	volatile int answered;		/* github said what there is. 0 after it is done: no answer, so ask again some time */
	volatile int ready;		/* a newer one is next to the old one, in its zip */
	char version[16];		/* that one */
} renewal_state;

extern renewal_state renewal;

/* mine: the version that runs now. 0: it does that already */
int renewal_look(const char *mine);
/* it ends soon, wait till busy is 0 */
void renewal_stop(void);

#endif
