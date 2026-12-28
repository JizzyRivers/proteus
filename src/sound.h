/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SOUND.H: plays the tune in the background, whatever the rest is doing. */

#ifndef SOUND_H
#define SOUND_H

void sound_start(int muted);
void sound_mute(int muted);
void sound_stop(void);

#endif
