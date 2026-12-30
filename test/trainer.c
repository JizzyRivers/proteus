/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

TRAINER.C on a pc: trainer IN.xbe TRAINER SWITCHES(like 101) OUT.xbe. What it makes is run by test/trainer.py */

#include "../src/trainer.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *load(const char *path, uint32_t *size, uint32_t more)
{
	FILE *in = fopen(path, "rb");
	uint8_t *data;

	if (!in)
		exit(2);
	fseek(in, 0, SEEK_END), *size = (uint32_t)ftell(in), rewind(in);
	data = calloc(1, *size + more);
	if (fread(data, 1, *size, in) != *size)
		exit(2);
	fclose(in);
	return data;
}

static uint8_t *xbe;
static int change(void *with, uint32_t at, const uint8_t *data, uint32_t length)
{
	(void)with;
	memcpy(xbe + at, data, length);
	return 1;
}

int main(int count, char **words)
{
	uint32_t length, size, room;
	uint8_t on[TRAINER_CHEATS] = { 0 }, *file;
	trainer one;
	int i;
	FILE *out;

	if (count < 5)
		return 1;
	file = load(words[2], &length, 1);
	if (!trainer_read(&one, file, length, strstr(words[2], ".xbtf") != 0))
	{
		printf("no trainer\n");
		return 0;
	}
	printf("%s|%s", one.name, one.by);
	for (i = 0; i < TRAINER_IDS; i++)
		printf("|%08X", (unsigned)one.title[i]);
	for (i = 0; i < one.cheats; i++)
		printf("|%s", one.cheat[i]);
	printf("\n");
	for (i = 0; i < one.cheats && words[3][i]; i++)
		on[i] = words[3][i] == '1';
	xbe = load(words[1], &size, trainer_room(&one));
	room = size + trainer_room(&one);
	if (!trainer_put(&one, on, xbe, &size, room, change, 0))
	{
		printf("no room\n");
		return 0;
	}
	if (!(out = fopen(words[4], "wb")) || fwrite(xbe, 1, size, out) != size)
		return 2;
	fclose(out);
	printf("ok %u\n", (unsigned)size);
	return 0;
}
