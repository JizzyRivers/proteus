/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FTP_PC.C: src/ftp.c on a pc, for test/ftp.py. FTP_ROOT has the drives as folders */

#include "../src/ftp.h"

#include <winsock2.h>
#include <stdio.h>
#include <stdlib.h>

int main(int count, char **words)
{
	static ftp_settings settings = { 0, "xbox", "xbox", "CEF", "C" };
	WSADATA data;
	char path[300];
	int what;

	settings.port = count > 1 ? atoi(words[1]) : 2121;
	if (WSAStartup(0x202, &data) || !ftp_start(&settings))
		return 1;
	printf("ready\n");
	fflush(stdout);
	for (;;)
	{
		if ((what = ftp_wish(path, sizeof(path))))
		{
			printf("wish %d %s\n", what, path);
			fflush(stdout);
		}
		Sleep(50);
	}
}
