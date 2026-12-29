/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

NEWEST.H: is there a newer version of something? The store answers with a line
for each project, tabs in between: its name (play in recomp.ini), its version.
What is behind that does not matter here. The answer comes over plain http, so
it is only good for telling somebody, never for getting something. */

#ifndef NEWEST_H
#define NEWEST_H

#define NEWEST_PATH "/api/recomps/v1/latest"

enum { NEWEST_VERSION = 16 };

/* 1 and the version, if the answer has a newer one of name than mine */
int newest_find(const char *answer, const char *name, const char *mine, char version[NEWEST_VERSION]);

/* are both versions, and is the first one the newer? A second one that is none counts as older */
int newest_newer(const char *one, const char *two);

#endif
