/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

get <link> <file>: gets it, from this pc whatever host the link says */
#include "../src/fetch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int here(const char *host, int port, unsigned char address[4])
{
	(void)port;
	memcpy(address, "\177\0\0\1", 4);
	return !strstr(host, "nobody");
}

static void luck(unsigned char *to, int size)
{
	FILE *from = fopen("/dev/urandom", "rb");

	if (!from || fread(to, 1, (size_t)size, from) != (size_t)size)
		exit(3);
	fclose(from);
}

int main(int count, char **words)
{
	volatile int percent = 0;
	volatile long stop = 0;
	const char *wrong;

	if (count != 3)
		return 2;
	wrong = fetch_file(words[1], words[2], here, luck, &percent, &stop);
	printf("%s %d\n", wrong ? wrong : "ok", percent);
	return 0;
}
