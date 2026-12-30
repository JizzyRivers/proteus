/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FAST.C: nxdk's own memcpy and memset go a byte at a time. The screen is 1.2 MB for
every picture, n everything on the network gets copied twice, so that adds up.
The linker takes these before it looks in the library. */

#include <stddef.h>

void *memcpy(void *restrict to, const void *restrict from, size_t size)
{
	void *start = to;
	size_t part = size < 16 ? size : -(size_t)to & 3;

	size -= part;
	__asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(part) : : "memory");
	part = size >> 2;
	__asm__ volatile("rep movsl" : "+D"(to), "+S"(from), "+c"(part) : : "memory");
	part = size & 3;
	__asm__ volatile("rep movsb" : "+D"(to), "+S"(from), "+c"(part) : : "memory");
	return start;
}

void *memset(void *to, int value, size_t size)
{
	void *start = to;
	size_t part = size < 16 ? size : -(size_t)to & 3;
	unsigned all = (value & 0xFF) * 0x01010101u;

	size -= part;
	__asm__ volatile("rep stosb" : "+D"(to), "+c"(part) : "a"(all) : "memory");
	part = size >> 2;
	__asm__ volatile("rep stosl" : "+D"(to), "+c"(part) : "a"(all) : "memory");
	part = size & 3;
	__asm__ volatile("rep stosb" : "+D"(to), "+c"(part) : "a"(all) : "memory");
	return start;
}
