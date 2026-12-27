/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILES_POSIX.C: files.h for the tests. RECOMP_FULL=n makes the drive full after
n written bytes. */

#include "../src/files.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

file file_open(const char *path)
{
	struct stat info;

	return stat(path, &info) || !S_ISREG(info.st_mode) ? 0 : fopen(path, "rb");
}

file file_create(const char *path) { return fopen(path, "wb"); }

int file_read(file handle, void *data, uint32_t length)
{
	return fread(data, 1, length, handle) == length;
}

int file_write(file handle, const void *data, uint32_t length)
{
	static long written;
	const char *full = getenv("RECOMP_FULL");

	written += length;
	return !(full && written > atol(full)) && fwrite(data, 1, length, handle) == length;
}

uint32_t file_size(file handle)
{
	struct stat info;

	return fstat(fileno(handle), &info) ? 0 : (uint32_t)info.st_size;
}

int file_close(file handle) { return !fclose(handle); }
int file_exists(const char *path) { return !access(path, F_OK); }
int file_delete(const char *path) { return !unlink(path); }
int file_move(const char *from, const char *to) { return !rename(from, to); }

int folder_next(void **state, const char *path, char *name, int size)
{
	struct dirent *entry;

	if (!*state && !(*state = opendir(path)))
		return 0;
	while ((entry = readdir(*state)))
	{
		if (entry->d_type == DT_DIR && entry->d_name[0] != '.')
		{
			snprintf(name, size, "%s", entry->d_name);
			return 1;
		}
	}
	folder_stop(state);
	return 0;
}

void folder_stop(void **state)
{
	if (*state)
		closedir(*state);
	*state = 0;
}
