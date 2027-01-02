/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

UPDATE.H: new versions of the games in the recomps folder, from their own repos.
A recomp.ini with   repo = who/what   is checked against the newest release there:
its tag has the version in it (build-12, 1.10). The files are the ones in the release,
or with   from = name.jmp folder/the one.jmp   one out of the repo as it was then.
   from = name.xdelta release:their-mod_v*.xdelta   is one in the release that is called something else there, and
   from = name.xdelta release:their-mod-*.zip|*usa/default.xdelta   one inside a .zip of the release. A * is anything.

update_fetch only puts things in <folder>/<game>/new, it can run beside everything else.
update_take looks at what came and puts it in use, when nobody is using the old ones. What nobody took
waits there, and is not got again the next time. */

#ifndef UPDATE_H
#define UPDATE_H

/* gets a file, 1 if all of it is there. link is https */
typedef int (*update_get)(const char *link, const char *path);

/* how many have something new waiting */
int update_fetch(const char *folder, update_get get);
/* how many are in use now */
int update_take(const char *folder);
/* what is waiting in the folder of one game, like "halo dx 3". 0: nothing */
enum { UPDATE_NAME = 68 };
int update_waiting(const char *game, char name[UPDATE_NAME]);

/* the same for the launcher itself: folder is its own, with default.xbe in it, version is what it is. fetch gets
<name>-<version>.zip out of the newest release, if that version is newer (nomad and pharos are in one release, each
with its own). take unpacks it: its default.xbe goes in place of the one there, that is
default.old after it; and recomps that are new or newer than the ones there. 1: start default.xbe again */
int update_fetch_self(const char *folder, const char *repo, const char *name, const char *version, update_get get);
int update_take_self(const char *folder);
/* the version that fetch_self got last */
int update_waiting_self(const char *folder, char *version, int size);

#endif
