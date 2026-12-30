/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CARD.H: the network card once more. nxdk looks if there is a cable when it starts, n after that it waits
till the card says something changed. A signal that gets lost there is never made up for: then
there is no address, n the cable out n in does not help. (seen on a real one once after a restart. That it is
this is a guess, card_words is there to find out) */

#ifndef CARD_H
#define CARD_H

/* looks again, n tells lwip. all_over: the cable n the interrupt get a new start too, that takes some seconds */
void card_again(int all_over);
/* how it is, for a log */
int card_words(char *to, int size);

#endif
