/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

A "game" to try the launcher with: says which version it is, and reads its data
file from D: like a real one, so u can see that both versions find it. */

#include <hal/debug.h>
#include <hal/video.h>
#include <hal/xbox.h>
#include <stdio.h>
#include <windows.h>

#ifndef WHICH
#define WHICH "ORIGINAL"
#endif

int main(void)
{
	char line[80] = "D:\\data.txt IS MISSING";
	FILE *data;

	XVideoSetMode(640, 480, 32, REFRESH_DEFAULT);
	data = fopen("D:\\data.txt", "r");
	if (data)
	{
		fgets(line, sizeof(line), data);
		fclose(data);
	}
	debugPrint("\n\n  THIS IS THE %s VERSION\n\n  its data file says: %s\n\n  back to the dashboard in 20 seconds", WHICH, line);
	Sleep(20000);
	XReboot();
	return 0;
}
