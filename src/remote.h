/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

REMOTE.H: only in builds for making it (make DEV=address of the pc): that one pc
takes pictures of the screen, presses buttons, and sends and gets files. */

#ifndef REMOTE_H
#define REMOTE_H

#ifdef DEV
/* own_net: 1 if nobody else in the program starts the network */
void remote_start(int own_net);
/* after a whole picture was painted */
void remote_painted(void);
/* the next button the pc pressed, -1 if none */
int remote_button(void);
/* 1 while the drives wake up: the pc does not restart the console then */
void remote_busy(int busy);
/* to be called before it starts something else */
void remote_quiet(void (*before)(void));
/* what "state" answers */
extern char remote_state[256];
#else
#define remote_start(own_net)
#define remote_painted()
#define remote_busy(busy)
#define remote_quiet(before)
#define remote_button() -1
#endif

#endif
