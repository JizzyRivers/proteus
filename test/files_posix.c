/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

FILES_POSIX.C: files.h for the tests. RECOMP_FULL=n makes the drive full after
n written bytes, RECOMP_CUT=n: the power goes out at renaming number n. */

#include "../src/files.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

file file_open(const char *path)
{
	struct stat info;

	return stat(path, &info) || !S_ISREG(info.st_mode) ? 0 : fopen(path, "rb");
}

file file_create(const char *path) { return fopen(path, "wb"); }
file file_change(const char *path) { return fopen(path, "r+b"); }

/* RECOMP_CUT_WRITE=n: the power goes out at change number n of what is in files */
static void power(void)
{
	static int changes;
	const char *cut = getenv("RECOMP_CUT_WRITE");

	if (cut && ++changes == atoi(cut))
		exit(0);
}

int file_read(file handle, void *data, uint32_t length)
{
	return fread(data, 1, length, handle) == length;
}

int file_write(file handle, const void *data, uint32_t length)
{
	static long written;
	const char *full = getenv("RECOMP_FULL");

	power();
	written += length;
	return !(full && written > atol(full)) && fwrite(data, 1, length, handle) == length;
}

int file_seek(file handle, uint64_t at) { return !fseeko(handle, at, SEEK_SET); }

int file_flush(file handle) { return !fflush(handle); }

int file_cut(file handle, uint32_t size)
{
	power();
	return !fflush(handle) && !ftruncate(fileno(handle), size);
}

uint32_t file_size(file handle)
{
	struct stat info;

	return fstat(fileno(handle), &info) ? 0 : (uint32_t)info.st_size;
}

int file_close(file handle) { return !fclose(handle); }
int file_exists(const char *path) { return !access(path, F_OK); }
int file_delete(const char *path) { return !unlink(path); }

int file_move(const char *from, const char *to)
{
	static int moves;
	const char *cut = getenv("RECOMP_CUT");

	if (cut && ++moves == atoi(cut))
		exit(0);
	return !rename(from, to);
}

int folder_next(void **state, const char *path, int files, char *name, int size)
{
	struct dirent *entry;

	if (!*state && !(*state = opendir(path)))
		return 0;
	while ((entry = readdir(*state)))
	{
		if (entry->d_type == (files ? DT_REG : DT_DIR) && entry->d_name[0] != '.')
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

int folder_make(const char *path) { return !mkdir(path, 0777) || !access(path, F_OK); }
int folder_remove(const char *path) { return !rmdir(path); }

uint64_t drive_room(const char *path)
{
	struct statvfs info;

	return statvfs(path, &info) ? 0 : (uint64_t)info.f_bavail * info.f_frsize;
}

int what_is(const char *path)
{
	struct stat info;

	return stat(path, &info) ? 0 : S_ISDIR(info.st_mode) ? 2 : 1;
}

int folder_look(void **state, const char *path, char *name, int size, int *folder, uint32_t *bytes)
{
	struct dirent *entry;
	struct stat info;
	char whole[1000];

	if (!*state && !(*state = opendir(path)))
		return 0;
	while ((entry = readdir(*state)))
	{
		if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
			continue;
		snprintf(whole, sizeof(whole), "%s/%s", path, entry->d_name);
		if (stat(whole, &info))
			continue;
		snprintf(name, size, "%s", entry->d_name);
		*folder = S_ISDIR(info.st_mode);
		*bytes = (uint32_t)info.st_size;
		return 1;
	}
	folder_stop(state);
	return 0;
}

int file_leave(file handle) { return !fclose(handle); }
