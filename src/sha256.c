/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

SHA256.C: plain sha-256 (FIPS 180-4). */

#include "sha256.h"
#include <string.h>

static const uint32_t rounds[64] =
{
	0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
	0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
	0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
	0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
	0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
	0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
	0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
	0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
};

#define TURN(x, n) ((x) >> (n) | (x) << (32 - (n)))

static void add_block(uint32_t *state, const uint8_t *data)
{
	uint32_t w[64], s[8], i, one, two;

	for (i = 0; i < 16; i++, data += 4)
		w[i] = (uint32_t)data[0] << 24 | (uint32_t)data[1] << 16 | (uint32_t)data[2] << 8 | data[3];
	for (; i < 64; i++)
	{
		one = TURN(w[i - 15], 7) ^ TURN(w[i - 15], 18) ^ w[i - 15] >> 3;
		two = TURN(w[i - 2], 17) ^ TURN(w[i - 2], 19) ^ w[i - 2] >> 10;
		w[i] = w[i - 16] + one + w[i - 7] + two;
	}
	memcpy(s, state, sizeof(s));
	for (i = 0; i < 64; i++)
	{
		one = s[7] + (TURN(s[4], 6) ^ TURN(s[4], 11) ^ TURN(s[4], 25))
			+ ((s[4] & s[5]) ^ (~s[4] & s[6])) + rounds[i] + w[i];
		two = (TURN(s[0], 2) ^ TURN(s[0], 13) ^ TURN(s[0], 22))
			+ ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
		s[7] = s[6]; s[6] = s[5]; s[5] = s[4]; s[4] = s[3] + one;
		s[3] = s[2]; s[2] = s[1]; s[1] = s[0]; s[0] = one + two;
	}
	for (i = 0; i < 8; i++)
		state[i] += s[i];
}

void sha256_begin(sha256 *hash)
{
	static const uint32_t start[8] = { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
		0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };

	memcpy(hash->state, start, sizeof(start));
	hash->used = 0;
	hash->length = 0;
}

void sha256_add(sha256 *hash, const void *data, uint32_t length)
{
	const uint8_t *from = data;

	hash->length += length;
	while (length)
	{
		if (!hash->used && length >= 64)
		{
			add_block(hash->state, from);
			from += 64;
			length -= 64;
		}
		else
		{
			uint32_t part = 64 - hash->used < length ? 64 - hash->used : length;

			memcpy(hash->block + hash->used, from, part);
			from += part;
			length -= part;
			hash->used += part;
			if (hash->used == 64)
			{
				add_block(hash->state, hash->block);
				hash->used = 0;
			}
		}
	}
}

void sha256_end(sha256 *hash, uint8_t digest[32])
{
	static const uint8_t padding[64] = { 0x80 };
	uint64_t bits = hash->length * 8;
	uint8_t length[8];
	int i;

	for (i = 0; i < 8; i++)
		length[i] = (uint8_t)(bits >> (56 - 8 * i));
	sha256_add(hash, padding, (hash->used < 56 ? 56 : 120) - hash->used);
	sha256_add(hash, length, 8);
	for (i = 0; i < 32; i++)
		digest[i] = (uint8_t)(hash->state[i / 4] >> (24 - 8 * (i % 4)));
}
