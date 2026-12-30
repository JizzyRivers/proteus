/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CHECKSUM.C: lwip's file with a faster sum in it: 32 bytes a round and not 2 */

#include <lwip/opt.h>

static u16_t fast_sum(const void *data, int length)
{
	const u8_t *at = data;
	u32_t sum = 0, rounds;
	int odd = (mem_ptr_t)at & 1;

	if (odd && length > 0)
	{
		sum = *at++ << 8;
		length--;
	}
	if ((rounds = length > 0 ? length >> 5 : 0))
	{
		length &= 31;
		__asm__("clc\n"
			"1:\n"
			"movl (%1), %%eax\n adcl %%eax, %0\n movl 4(%1), %%eax\n adcl %%eax, %0\n"
			"movl 8(%1), %%eax\n adcl %%eax, %0\n movl 12(%1), %%eax\n adcl %%eax, %0\n"
			"movl 16(%1), %%eax\n adcl %%eax, %0\n movl 20(%1), %%eax\n adcl %%eax, %0\n"
			"movl 24(%1), %%eax\n adcl %%eax, %0\n movl 28(%1), %%eax\n adcl %%eax, %0\n"
			"lea 32(%1), %1\n decl %2\n jnz 1b\n"
			"adcl $0, %0\n adcl $0, %0\n" : "+r"(sum), "+r"(at), "+r"(rounds) : : "eax", "cc", "memory");
	}
	sum = (sum & 0xFFFF) + (sum >> 16);
	for (; length > 1; length -= 2, at += 2)
		sum += *(const u16_t *)at;
	if (length > 0)
		sum += *at;
	sum = (sum & 0xFFFF) + (sum >> 16);
	sum = (sum & 0xFFFF) + (sum >> 16);
	return odd ? (u16_t)((sum >> 8) | (sum << 8)) : (u16_t)sum;
}

#ifndef CHECKSUM_TEST
#define LWIP_CHKSUM fast_sum
#include "core/inet_chksum.c"
#endif
