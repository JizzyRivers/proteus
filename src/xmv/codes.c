/* SPDX-License-Identifier: LGPL-2.1-or-later

CODES.C: see inside.h */

#include "inside.h"

typedef struct { code *to; int size, used; const one_code *list; int count; } making;

/* the codes that go on after these first done bits */
static int level(making *m, uint32_t begin, int done, int count)
{
	int at = m->used, i, k, size = 1 << count;
	uint8_t more[1 << FIRST_BITS];

	if (m->used + size > m->size)
		return -1;
	m->used += size;
	memset(more, 0, sizeof(more));
	memset(m->to + at, 0, size * sizeof(code));
	for (i = 0; i < m->count; i++)
	{
		const one_code *one = &m->list[i];
		int left = one->length - done, place;

		if (left <= 0 || (done && (one->bits ^ begin) >> (32 - done)))
			continue;
		place = (int)(one->bits << done >> (32 - count));
		if (left > count)
		{
			if (left - count > more[place])
				more[place] = (uint8_t)(left - count);
			continue;
		}
		for (k = 0; k < 1 << (count - left); k++)
			m->to[at + place + k] = (code){ (int16_t)one->what, (int8_t)left, (uint8_t)one->run };
	}
	for (i = 0; i < size; i++)
		if (more[i])
		{
			int next = more[i] < FIRST_BITS ? more[i] : FIRST_BITS;
			int where = level(m, begin | (uint32_t)i << (32 - done - count), done + count, next);

			if (where < 0)
				return -1;
			m->to[at + i] = (code){ (int16_t)where, (int8_t)-next, 0 };
		}
	return at;
}

int codes_make(code *to, int size, const one_code *list, int count)
{
	making m = { to, size, 0, list, count };

	return level(&m, 0, 0, FIRST_BITS) < 0 ? 0 : m.used;
}
