/* SPDX-License-Identifier: LGPL-2.1-or-later

XMV.C: see xmv.h. How the file goes is from FFmpeg's libavformat/xmv.c
(Copyright (c) 2011 Sven Hesse, (c) 2011 Matthew Hoops) */

#include "xmv.h"
#include "wmv2.h"

#include <stdlib.h>
#include <string.h>

enum { HEADER = 36, TRACKS = 8, PCM = 1, ADPCM = 0x69, TOGETHER = 64, MOST_PACKET = 2 * 1024 * 1024 };

struct xmv
{
	xmv_read read;
	void *with;
	uint32_t size;			/* of the file */
	int wide, high, tracks, channels, rate, block;	/* block: bytes of TOGETHER samples, all channels */
	uint32_t first, first_size, at, next_size;
	/* this packet */
	uint8_t *packet;
	uint32_t room, video, video_end, sound, sound_size, time;
	int pictures;
	uint32_t picture, picture_size;	/* the one that xmv_picture said */
	wmv2 *pixels;
};

static uint32_t u32(const uint8_t *at) { return at[0] | at[1] << 8 | at[2] << 16 | (uint32_t)at[3] << 24; }
static uint32_t u16(const uint8_t *at) { return at[0] | at[1] << 8; }

xmv *xmv_open(xmv_read read, void *with, uint32_t size, const char **why)
{
	uint8_t head[HEADER + 12 * TRACKS];
	xmv *it;

	*why = "its not a video that works";
	if (size < sizeof(head) || !read(with, 0, head, sizeof(head)) || memcmp(head + 12, "xobX", 4) || (u32(head + 16) != 4 && u32(head + 16) != 2))
		return 0;
	*why = "out of memory";
	if (!(it = calloc(1, sizeof(*it))))
		return 0;
	it->read = read, it->with = with, it->size = size;
	it->wide = (int)u32(head + 20), it->high = (int)u32(head + 24);
	it->tracks = (int)u16(head + 32);
	it->first = HEADER + 12 * it->tracks;
	it->first_size = u32(head + 4) - it->first;
	if (it->tracks > TRACKS || u32(head + 4) <= it->first || it->wide < 16 || it->high < 16 || it->wide > 1024 || it->high > 1024)
	{
		*why = "its not a video that works";
		free(it);
		return 0;
	}
	if (it->tracks && (u16(head + HEADER) == ADPCM || (u16(head + HEADER) == PCM && u32(head + HEADER + 8) == 16))
		&& (u16(head + HEADER + 2) == 1 || u16(head + HEADER + 2) == 2))
	{
		it->channels = (int)u16(head + HEADER + 2);
		it->rate = (int)u32(head + HEADER + 4);
		if (it->rate < 8000 || it->rate > 48000)
			it->rate = it->channels = 0;
		it->block = it->channels * (u16(head + HEADER) == ADPCM ? 36 : TOGETHER * 2);
	}
	if (!(it->pixels = wmv2_open(it->wide, it->high)))
	{
		free(it);
		return 0;
	}
	xmv_again(it);
	return it;
}

void xmv_close(xmv *it)
{
	if (!it)
		return;
	wmv2_close(it->pixels);
	free(it->packet);
	free(it);
}

void xmv_size(const xmv *it, int *wide, int *high) { *wide = it->wide, *high = it->high; }

int xmv_sound(const xmv *it, int *block)
{
	*block = it->block;
	return it->rate;
}

void xmv_again(xmv *it)
{
	it->at = it->first;
	it->next_size = it->first_size;
	it->pictures = 0;
	it->time = 0;
	it->sound_size = 0;
}

int xmv_packet(xmv *it)
{
	uint32_t size = it->next_size, head = 12 + 4 * it->tracks, video, all;
	uint8_t *packet;

	it->pictures = 0;
	it->sound_size = 0;
	if (!size || it->at >= it->size)
		return 0;
	if (size < head || size > MOST_PACKET || size > it->size - it->at)
		return -1;
	if (size + WMV2_SPARE > it->room)
	{
		free(it->packet);
		it->room = 0;
		if (!(it->packet = malloc(size + size / 4 + WMV2_SPARE)))
			return -1;
		it->room = size + size / 4 + WMV2_SPARE;
	}
	packet = it->packet;
	if (!it->read(it->with, it->at, packet, size))
		return -1;
	memset(packet + size, 0, WMV2_SPARE);
	it->at += size;
	it->next_size = u32(packet);
	video = u32(packet + 4);
	it->pictures = video >> 23 & 0xFF;
	all = video & 0x7FFFFF;
	/* (4 bytes too many are in there for every track) */
	if (all < 4u * it->tracks || (all -= 4u * it->tracks) > size - head)
		return it->pictures = 0, -1;
	it->video = head;
	it->video_end = head + all;
	if (it->tracks)
	{
		it->sound = it->video_end;
		it->sound_size = u32(packet + 12) & 0x7FFFFF;
		if (it->sound_size > size - it->sound)
			it->sound_size = size - it->sound;
	}
	if (video >> 31 && all >= 4)
	{
		wmv2_setup(it->pixels, u32(packet + it->video));
		it->video += 4;
	}
	return 1;
}

const uint8_t *xmv_packet_sound(const xmv *it, uint32_t *size)
{
	*size = it->block ? it->sound_size : 0;
	return it->packet + it->sound;
}

int xmv_picture(xmv *it, uint32_t *time, int *whole)
{
	uint32_t head, size;

	if (!it->pictures || it->video + 8 > it->video_end)
		return 0;
	head = u32(it->packet + it->video);
	size = (head & 0x1FFFF) * 4 + 4;
	if (size > it->video_end - it->video - 4)
		return it->pictures = 0;
	it->pictures--;
	it->time += head >> 17;
	it->picture = it->video + 4;
	it->picture_size = size;
	it->video += 4 + size;
	*time = it->time;
	*whole = wmv2_is_whole((const uint32_t *)(it->packet + it->picture));
	return 1;
}

int xmv_work(xmv *it)
{
	/* (what comes behind it is the next one, not nothing: broken ones may read on a bit, but never out of the packet) */
	return wmv2_picture(it->pixels, (const uint32_t *)(it->packet + it->picture), it->picture_size);
}

/* ---------- what it looks like */

void xmv_show(const xmv *it, uint32_t *out, int wide, int high)
{
	static int ready, bright[256], red[256], green_u[256], green_v[256], blue[256];
	static uint8_t fit[1024];
	static uint16_t across[1024];
	static int across_wide, across_from;
	int stride, color, x, y, i, far_x = it->wide > wide * 3 / 2, far_y = it->high > high * 3 / 2;
	const uint8_t *light = wmv2_plane(it->pixels, 0, &stride), *u = wmv2_plane(it->pixels, 1, &color), *v = wmv2_plane(it->pixels, 2, &color);

	if (!ready)
	{
		for (i = 0; i < 256; i++)
		{
			bright[i] = (76309 * (i - 16) + 32768) >> 16;
			red[i] = (104597 * (i - 128)) >> 16;
			green_u[i] = (-25675 * (i - 128)) >> 16;
			green_v[i] = (-53279 * (i - 128)) >> 16;
			blue[i] = (132201 * (i - 128)) >> 16;
		}
		for (i = 0; i < 1024; i++)
			fit[i] = (uint8_t)(i < 384 ? 0 : i > 639 ? 255 : i - 384);
		ready = 1;
	}
	if (wide > 1024 || wide < 1 || high < 1)
		return;
	if (across_wide != wide || across_from != it->wide)
	{
		for (x = 0; x < wide; x++)
			across[x] = (uint16_t)((x * 2 + 1) * it->wide / (wide * 2));
		across_wide = wide, across_from = it->wide;
	}
	for (y = 0; y < high; y++)
	{
		int from = (y * 2 + 1) * it->high / (high * 2);
		const uint8_t *line = light + from * stride, *other = line + (far_y && from + 1 < it->high ? stride : 0);
		const uint8_t *line_u = u + (from >> 1) * color, *line_v = v + (from >> 1) * color;

		for (x = 0; x < wide; x++, out++)
		{
			int at = across[x], next = far_x && at + 1 < it->wide ? at + 1 : at, cu = line_u[at >> 1], cv = line_v[at >> 1];
			const uint8_t *is = fit + 384 + bright[(line[at] + line[next] + other[at] + other[next] + 2) >> 2];

			*out = 0xFF000000u | (uint32_t)is[red[cv]] << 16 | (uint32_t)is[green_u[cu] + green_v[cv]] << 8 | is[blue[cu]];
		}
	}
}

/* ---------- the sound */

int xmv_samples(const xmv *it, const uint8_t *block, uint32_t size, int16_t out[128])
{
	static const int8_t moves[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
	static const int16_t steps[89] =
	{
		7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173,
		190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066,
		2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
		18500, 20350, 22385, 24623, 27086, 29794, 32767
	};
	int channels = it->channels, plain = it->block > 36 * channels, count = TOGETHER, c, i;

	if (size < (uint32_t)it->block)
		count = plain ? (int)size / (2 * channels) : 0;
	for (i = 0; plain && i < count * channels; i++)
		out[i * 2 / channels] = (int16_t)u16(block + i * 2);
	for (c = 0; !plain && count && c < channels; c++)
	{
		const uint8_t *head = block + c * 4, *data = block + (channels + c) * 4;
		int value = (int16_t)u16(head), step = head[2] > 88 ? 88 : head[2];

		out[c] = (int16_t)value;
		for (i = 0; i < 63; i++)
		{
			int four = data[(i >> 3) * 4 * channels + ((i & 7) >> 1)] >> ((i & 1) * 4) & 15, size = steps[step], move = size >> 3;

			if (four & 1)
				move += size >> 2;
			if (four & 2)
				move += size >> 1;
			if (four & 4)
				move += size;
			value += four & 8 ? -move : move;
			value = value < -32768 ? -32768 : value > 32767 ? 32767 : value;
			step += moves[four];
			step = step < 0 ? 0 : step > 88 ? 88 : step;
			out[(i + 1) * 2 + c] = (int16_t)value;
		}
	}
	if (channels == 1)
		for (i = 0; i < count; i++)
			out[i * 2 + 1] = out[i * 2];
	return count;
}

/* (for test/xmv.c) */
wmv2 *xmv_pixels(const xmv *it) { return it->pixels; }
