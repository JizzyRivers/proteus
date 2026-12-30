/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

CONSOLE.C: see console.h. The small chip that runs the fan and the light listens at
0x20, the memory chip with the settings at 0xA8 */

#include "console.h"
#include "files.h"
#include "settings.h"

#include <lwip/netdb.h>
#include <lwip/sockets.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include <xboxkrnl/xboxkrnl.h>

enum { SMC = 0x20, FAN_OWN = 5, FAN_SPEED = 6, LIGHT_OWN = 7, LIGHT_STATE = 8, CPU_HEAT = 9, BOARD_HEAT = 10, EEPROM = 0xA8 };
/* 1601 to 1900 and to 2025, in 100 ns */
#define SECOND 10000000ull
#define YEAR_1900 (9435484800ull * SECOND)
#define YEAR_2025 (13380163200ull * SECOND)

void console_fan(int percent)
{
	if (percent)
		HalWriteSMBusValue(SMC, FAN_SPEED, FALSE, (percent < 20 ? 20 : percent) / 2);
	HalWriteSMBusValue(SMC, FAN_OWN, FALSE, !!percent);
}

void console_light(int which)
{
	/* four moments, the high half is red n the low half green */
	static const uint8_t states[LIGHTS] = { 0x0F, 0x0F, 0xFF, 0xF0, 0x00 };

	HalWriteSMBusValue(SMC, LIGHT_STATE, FALSE, states[which]);
	HalWriteSMBusValue(SMC, LIGHT_OWN, FALSE, which != LIGHT_AUTO);
}

void console_heat(int *cpu, int *board)
{
	ULONG heat;

	/* (the 1.6 has no other way to ask than this chip, n the older ones have it too) */
	*cpu = HalReadSMBusValue(SMC, CPU_HEAT, FALSE, &heat) >= 0 ? heat & 0xFF : 0;
	*board = HalReadSMBusValue(SMC, BOARD_HEAT, FALSE, &heat) >= 0 ? heat & 0xFF : 0;
}

int console_zone(void)
{
	ULONG type, size;
	LONG bias = 0;

	if (ExQueryNonVolatileSetting(XC_TIMEZONE_BIAS, &type, &bias, sizeof(bias), &size) < 0 || bias < -14 * 60 || bias > 12 * 60)
		return 0;
	return -bias;
}

void console_clock(char *words, int size, int zone)
{
	LARGE_INTEGER time;
	unsigned minutes;

	KeQuerySystemTime(&time);
	if ((uint64_t)time.QuadPart < YEAR_2025)
	{
		words[0] = 0;
		return;
	}
	minutes = (unsigned)((time.QuadPart / SECOND / 60 + zone) % (24 * 60));
	snprintf(words, size, "%u:%02u", minutes / 60, minutes % 60);
}

int console_ask_time(void)
{
	uint8_t packet[48] = { 0x23 };
	struct sockaddr_in to = { 0 };
	struct hostent *host = gethostbyname("pool.ntp.org");
	int line, got;
	LARGE_INTEGER time;
	uint32_t seconds;

	if (!host || !host->h_addr_list[0] || (line = socket(AF_INET, SOCK_DGRAM, 0)) < 0)
		return 0;
	to.sin_family = AF_INET;
	to.sin_port = htons(123);
	memcpy(&to.sin_addr, host->h_addr_list[0], 4);
	got = connect(line, (struct sockaddr *)&to, sizeof(to)) || send(line, packet, sizeof(packet), 0) != sizeof(packet) ? 0 : 1;
	if (got)
	{
		fd_set set;
		struct timeval wait = { 4, 0 };

		FD_ZERO(&set);
		FD_SET(line, &set);
		got = select(line + 1, &set, 0, 0, &wait) > 0 ? recv(line, packet, sizeof(packet), 0) : 0;
	}
	closesocket(line);
	/* a server that answers (4), and that knows the time itself (1 to 15) */
	if (got < 48 || (packet[0] & 7) != 4 || !packet[1] || packet[1] > 15)
		return 0;
	seconds = (uint32_t)packet[40] << 24 | packet[41] << 16 | packet[42] << 8 | packet[43];
	/* (it starts again at 0 in 2036) */
	time.QuadPart = YEAR_1900 + (seconds + (seconds < 0x80000000u ? 1ull << 32 : 0)) * SECOND;
	return (uint64_t)time.QuadPart > YEAR_2025 && NtSetSystemTime(&time, NULL) >= 0;
}

int console_eeprom(const char *path)
{
	uint8_t first[256], again[256];
	ULONG value;
	file out;
	int i, k, good, empty = 1;

	/* (twice: a copy with one bit wrong is worse than none) */
	for (k = 0; k < 2; k++)
		for (i = 0; i < 256; i++)
		{
			if (HalReadSMBusValue(EEPROM, i, FALSE, &value) < 0)
				return 0;
			(k ? again : first)[i] = (uint8_t)value;
			empty &= (value & 0xFF) == 0xFF || !(value & 0xFF);
		}
	if (empty || memcmp(first, again, 256) || !(out = file_create(path)))
		return 0;
	good = file_write(out, first, 256);
	return file_close(out) && good;
}
