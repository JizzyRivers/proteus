/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */
#ifndef SHA256_H
#define SHA256_H

#include <stdint.h>

typedef struct
{
	uint32_t state[8], used;
	uint64_t length;
	uint8_t block[64];
} sha256;

void sha256_begin(sha256 *hash);
void sha256_add(sha256 *hash, const void *data, uint32_t length);
void sha256_end(sha256 *hash, uint8_t digest[32]);

#endif
