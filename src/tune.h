/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */
#ifndef TUNE_H
#define TUNE_H
#include <stdint.h>
enum { TUNE_RATE = 48000 };
void tune_start(void);
/* the next samples, left and right by turns. It loops by itself */
void tune_render(int16_t *out, int frames);
/* 0-6: the sound of the lead, one for each of his shapes; -1 lets the song choose */
void tune_shape(int shape);
int tune_loop_frames(void);			/* length of one round */
int tune_bar(void);
#endif
