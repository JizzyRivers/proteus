/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

VCDIFF.H: .xdelta files, what most people who change an xbe put out: only the difference
to the original (RFC 3284, and the checksums that xdelta3 puts in it). */

#ifndef VCDIFF_H
#define VCDIFF_H

#include <stdint.h>

/* what the delta makes of source, for free(). 0 if it is broken, is packed once more (lzma, djw, fgk),
or is for another file: every piece has to have a checksum, and that has to be right. Some makers leave those out,
that is only good when sure: somebody knows already that source is the right one. most: no bigger than this */
uint8_t *vcdiff_make(const uint8_t *delta, uint32_t length, const uint8_t *source, uint32_t source_size,
	uint32_t most, int sure, uint32_t *size);

/* is it one that can be read here? 2: yes, but it has no checksums. (not if it is for this or that file) */
int vcdiff_good(const uint8_t *delta, uint32_t length, uint32_t most);

#endif
