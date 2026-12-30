/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

BUFFERS.C: the same for the network card: with 64 buffers two files that come in at
once fill them all, n then everything waits */

#define RX_BUFF_CNT 256
#include "nvnetdrv_lwip.c"
