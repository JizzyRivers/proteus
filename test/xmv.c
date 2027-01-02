/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

XMV.C: src/xmv for the tests: xmv FILE OUT [MOST]: every picture as it is (Y, U, V) one after
another in OUT, n the sound in OUT.pcm. MOST: no more pictures than that. xmv FILE show WIDE HIGH N OUT: picture N
as 0xFFRRGGBB. xmv FILE time: only how long it takes */

#include "../src/xmv/wmv2.h"
#include "../src/xmv/xmv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* (the tests want the dots themselves, nobody else does) */
struct wmv2 *xmv_pixels(const xmv *it);

static int get(void *with, uint32_t at, void *to, uint32_t size)
{
	return !fseek(with, at, SEEK_SET) && fread(to, 1, size, with) == size;
}

int main(int count, char **word)
{
	FILE *in = fopen(word[1], "rb"), *out = 0, *sound = 0;
	const char *why;
	uint32_t size, time, sound_size;
	int got = 0, whole, wide, high, block, rate, pictures = 0, bad = 0, i, y, stride, most, showing = count == 7, timing = count == 3 && !strcmp(word[2], "time");
	char name[400];
	xmv *it;
	clock_t start;

	if (!in)
		return 2;
	fseek(in, 0, SEEK_END);
	size = ftell(in);
	if (!(it = xmv_open(get, in, size, &why)))
	{
		printf("%s\n", why);
		return 1;
	}
	most = showing ? atoi(word[5]) : count > 3 ? atoi(word[3]) : 1 << 30;
	if (!timing)
		out = fopen(word[showing ? 6 : 2], "wb");
	if (!timing && !showing)
	{
		snprintf(name, sizeof(name), "%s.pcm", word[2]);
		sound = fopen(name, "wb");
	}
	xmv_size(it, &wide, &high);
	rate = xmv_sound(it, &block);
	start = clock();
	while (pictures < most && (got = xmv_packet(it)) > 0)
	{
		const uint8_t *data = xmv_packet_sound(it, &sound_size);

		for (i = 0; sound && i < (int)sound_size; i += block)
		{
			int16_t samples[128];

			fwrite(samples, 4, xmv_samples(it, data + i, sound_size - i, samples), sound);
		}
		while (pictures < most && xmv_picture(it, &time, &whole))
		{
			bad += !xmv_work(it);
			pictures++;
			for (i = 0; out && !showing && i < 3; i++)
			{
				const uint8_t *plane = wmv2_plane(xmv_pixels(it), i, &stride);

				for (y = 0; y < (i ? (high + 1) / 2 : high); y++)
					fwrite(plane + y * stride, 1, i ? (wide + 1) / 2 : wide, out);
			}
		}
	}
	if (showing)
	{
		int w = atoi(word[3]), h = atoi(word[4]);
		uint32_t *dots = malloc(w * h * 4);

		xmv_show(it, dots, w, h);
		fwrite(dots, 4, w * h, out);
		free(dots);
	}
	printf("%dx%d %d pictures %d bad end %d sound %d %d last %u cpu %d ms\n", wide, high, pictures, bad, got, rate, block, pictures ? time : 0,
		(int)((clock() - start) * 1000 / CLOCKS_PER_SEC));
	xmv_close(it);
	return 0;
}
