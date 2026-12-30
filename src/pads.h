/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PADS.H: SDL waits for every controller to come up before it goes on, n that can take
10 seconds. This does it on the side, so there is a picture at once. */

#ifndef PADS_H
#define PADS_H

/* instead of SDL_Init */
void pads_start(void);
/* 1 when it is done: SDL_PollEvent and the pads are off limits before that */
int pads_ready(void);
/* how long that took, in milliseconds */
extern volatile int pads_time;

/* before another xbe is started: the USB chip lets go of the controllers. Nothing may ask for buttons after it */
void pads_stop(void);
#endif
