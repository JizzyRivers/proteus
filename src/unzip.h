/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

UNZIP.H: files out of a .zip, stored or deflated. */

#ifndef UNZIP_H
#define UNZIP_H

#include "files.h"

typedef struct { uint32_t at, packed, size, sum; int method; } unzip_entry;

/* calls found for every file in it, until that says 0. 0 if it is not a .zip it
can read */
int unzip_list(file zip, int (*found)(void *with, const char *name, const unzip_entry *entry), void *with);

/* the first so many bytes of one (all of it: entry->size) */
int unzip_read(file zip, const unzip_entry *entry, uint8_t *to, uint32_t length);

/* all of one into a file, however big it is: it takes 100 KB of memory. 0: the zip is broken (its sum is looked at too),
the drive is full or progress said stop. progress gets how much of it is out (-1: nothing to say) n can be 0 */
typedef int (*unzip_progress)(void *with, uint32_t more);
int unzip_save(file zip, const unzip_entry *entry, file to, unzip_progress progress, void *with);

#endif
