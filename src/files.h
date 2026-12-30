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

/* called now and then with how far it is, 0 to 100 or -1 for no idea, and what
it is busy with. It says 1 to stop (finding and unpacking listen to that) */
typedef int (*progress_call)(int percent, const char *what);

/* 0 if it could not */
file file_open(const char *path);
file file_create(const char *path);
/* one that is there, to read and to write in */
file file_change(const char *path);
/* exactly this many bytes, or 0 */
int file_read(file handle, void *data, uint32_t length);
int file_write(file handle, const void *data, uint32_t length);
int file_seek(file handle, uint64_t at);
/* what was written is on the disk after it, 0 if it may not be */
int file_flush(file handle);
/* the file ends here now */
int file_cut(file handle, uint32_t size);
uint32_t file_size(file handle);
/* 0 if what was written may not be on the disk */
int file_close(file handle);
int file_exists(const char *path);
int file_delete(const char *path);
/* over whatever is there */
int file_move(const char *from, const char *to);

/* what is inside a folder, one call each: the folders, or with files = 1 the
files. 0 when there are no more. Start with *state = 0 and go on until it says
0, or call folder_stop */
int folder_next(void **state, const char *path, int files, char *name, int size);
void folder_stop(void **state);
/* fine if it is there already */
int folder_make(const char *path);
/* only an empty one */
int folder_remove(const char *path);
/* the same with everything in one go: folders n files, also the ones that begin with a dot */
int folder_look(void **state, const char *path, char *name, int size, int *folder, uint32_t *bytes);
/* 0: nothing there, 1: a file, 2: a folder */
int what_is(const char *path);
/* closes it without waiting till the drive has it. For many in a row, file_close the last one */
int file_leave(file handle);
/* another number when somebody wrote in it, 0 if its not there (only in files_xbox.c) */
uint32_t file_stamp(const char *path);
/* free bytes on the drive that has this folder, 0 if there is no such drive */
uint64_t drive_room(const char *path);

/* the debug monitor of a devkit is running (only in files_xbox.c). The network card is
its own then: whoever starts it again cuts off the pc that is looking in */
int monitor_there(void);
/* how big the drive is, 0 if there is none. Like "F" (files_xbox.c) */
uint64_t drive_size(char letter, uint64_t *free_);

#endif
