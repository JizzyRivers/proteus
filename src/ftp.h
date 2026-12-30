/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FTP.H: the FTP server of pharos. Every drive is a folder in "/". Also builds on
a pc (windows), test/ftp.py goes at it there. */

#ifndef FTP_H
#define FTP_H

#include <stdint.h>

enum { FTP_PEOPLE = 10, FTP_WORD = 32 };

/* what somebody asked the console to do. path only for FTP_START */
enum { FTP_NOTHING, FTP_START, FTP_RESTART, FTP_OFF };

typedef struct
{
	int port;
	char user[FTP_WORD], password[FTP_WORD];	/* no password: anything is good */
	const char *drives;	/* "CEFG": the ones that are there */
	const char *locked;	/* nothing can be changed on these */
} ftp_settings;

typedef struct
{
	int running, people, sending, getting;
	uint32_t speed;		/* bytes a second, everybody together */
	char last[64];		/* the file that moved last */
} ftp_state;

/* the network has to be up. The settings are used as long as it runs */
int ftp_start(const ftp_settings *settings);
/* open 0: everybody goes out n nobody comes in till its 1 again. Its open after the start */
void ftp_open(int open);
/* how many threads of it are there still, also after it was closed */
int ftp_still_in(void);
/* other drives that nothing can be changed on */
void ftp_lock(const char *locked);
void ftp_password(const char *password);
void ftp_get(ftp_state *state);
/* the answer is on its way already when this says something */
int ftp_wish(char *path, int size);

#endif
