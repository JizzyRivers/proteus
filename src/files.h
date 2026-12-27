/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILES.H: the few file things the launcher needs. files_xbox.c on the console,
test/files_posix.c for the tests on a pc. */

#ifndef FILES_H
#define FILES_H

#include <stdint.h>

enum { PATH_SIZE = 256 };

#ifdef NXDK
#define SLASH "\\"
#else
#define SLASH "/"
#endif

typedef void *file;

/* 0 if it could not */
file file_open(const char *path);
file file_create(const char *path);
/* exactly this many bytes, or 0 */
int file_read(file handle, void *data, uint32_t length);
int file_write(file handle, const void *data, uint32_t length);
uint32_t file_size(file handle);
/* 0 if what was written may not be on the disk */
int file_close(file handle);
int file_exists(const char *path);
int file_delete(const char *path);
/* over whatever is there */
int file_move(const char *from, const char *to);

/* the folders inside a folder, one call each; 0 when there are no more.
Start with *state = 0 and go on until it says 0, or call folder_stop */
int folder_next(void **state, const char *path, char *name, int size);
void folder_stop(void **state);

#endif
