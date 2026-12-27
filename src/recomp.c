/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "recomp.h"
#include "sha256.h"
#include <stdio.h>
#include <string.h>

enum
{
	CHUNK = 64 * 1024, HEADER = 88, INI_SIZE = 4096,
	LONGEST = 64 * 1024 * 1024,		/* an xbe has to fit in memory anyway */
	DEPTH = 3						/* E:\Games\Shooters\Game\default.xbe */
};

static uint8_t chunk[CHUNK], other[CHUNK];

/* ---------- small things */

static uint32_t number(const uint8_t *at)
{
	return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static int same_word(const char *one, const char *two)
{
	for (; *one && *two; one++, two++)
		if ((*one | 32) != (*two | 32))
			return 0;
	return *one == *two;
}

static int join(char *path, const char *folder, const char *name)
{
	return snprintf(path, PATH_SIZE, "%s%s%s", folder, SLASH, name) < PATH_SIZE;
}

/* zeros the masked bytes that are in this piece of the file */
static void mask(const recomp_patch *patch, uint8_t *data, uint32_t at, uint32_t length)
{
	uint32_t i, from, to;

	for (i = 0; i < patch->masks; i++)
	{
		from = patch->mask[i][0];
		to = from + patch->mask[i][1];
		if (from < at)
			from = at;
		if (to > at + length)
			to = at + length;
		if (from < to)
			memset(data + (from - at), 0, to - from);
	}
}

/* of a whole file; with a patch, the way that patch wants the game hashed */
static int hash_file(const char *path, const recomp_patch *patch, uint8_t digest[32],
	recomp_progress progress, const char *what)
{
	sha256 hash;
	uint32_t size, at, length;
	file from = file_open(path);
	int good = from != 0;

	if (!good)
		return 0;
	size = file_size(from);
	sha256_begin(&hash);
	for (at = 0; good && at < size; at += length)
	{
		length = size - at < CHUNK ? size - at : CHUNK;
		good = file_read(from, chunk, length);
		if (patch)
			mask(patch, chunk, at, length);
		sha256_add(&hash, chunk, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / size), what);
	}
	file_close(from);
	sha256_end(&hash, digest);
	return good;
}

/* ---------- the recomps folder */

static int load_patch(recomp_patch *patch, const char *path)
{
	uint8_t header[HEADER], pair[8];
	uint32_t i;
	file from;
	int good;

	if (strlen(path) >= PATH_SIZE || !(from = file_open(path)))
		return 0;
	memset(patch, 0, sizeof(*patch));
	strcpy(patch->path, path);
	good = file_read(from, header, HEADER) && !memcmp(header, "RCP1", 4);
	if (good)
	{
		patch->game_size = number(header + 4);
		memcpy(patch->game_hash, header + 8, 32);
		patch->result_size = number(header + 40);
		memcpy(patch->result_hash, header + 44, 32);
		patch->title = number(header + 76);
		patch->masks = number(header + 80);
		patch->edits = number(header + 84);
		good = patch->title && patch->game_size && patch->game_size <= LONGEST
			&& patch->result_size && patch->result_size <= LONGEST
			&& patch->masks <= RECOMP_MASKS;
	}
	for (i = 0; good && i < patch->masks; i++)
	{
		good = file_read(from, pair, 8);
		patch->mask[i][0] = number(pair);
		patch->mask[i][1] = number(pair + 4);
		good = good && patch->mask[i][0] <= patch->game_size
			&& patch->mask[i][1] <= patch->game_size - patch->mask[i][0];
	}
	file_close(from);
	return good;
}

/* a plain name for a file next to the game's own, that is not the game's own */
static int good_name(const char *name)
{
	size_t i, length = strlen(name);

	/* (42 is the longest name on the console's drive, and ".new" is added) */
	if (length < 5 || length > 38 || name[0] == '.' || !same_word(name + length - 4, ".xbe")
		|| same_word(name, "default.xbe"))
		return 0;
	for (i = 0; i < length; i++)
		if (!strchr("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-", name[i]))
			return 0;
	return 1;
}

static void copy_value(char *to, int size, const char *from)
{
	snprintf(to, size, "%s", from);
}

static int load_recomp(recomp *into, const char *folder)
{
	static char ini[INI_SIZE];
	char path[PATH_SIZE], *line, *next, *value, *end;
	uint32_t size;
	file from;
	int good;

	memset(into, 0, sizeof(*into));
	if (!join(path, folder, "recomp.ini") || !(from = file_open(path)))
		return 0;
	size = file_size(from);
	good = size < INI_SIZE && file_read(from, ini, size);
	file_close(from);
	if (!good)
		return 0;
	ini[size] = 0;

	for (line = ini; line; line = next)
	{
		next = strchr(line, '\n');
		if (next)
			*next++ = 0;
		while (*line == ' ' || *line == '\t')
			line++;
		value = strchr(line, '=');
		if (*line == ';' || *line == '#' || !value)
			continue;
		for (end = value; end > line && (end[-1] == ' ' || end[-1] == '\t'); end--)
			;
		*end = 0;
		for (value++; *value == ' ' || *value == '\t'; value++)
			;
		for (end = value + strlen(value); end > value && strchr(" \t\r", end[-1]); end--)
			;
		*end = 0;

		if (same_word(line, "name"))
			copy_value(into->name, sizeof(into->name), value);
		else if (same_word(line, "play"))
			copy_value(into->play, sizeof(into->play), value);
		else if (same_word(line, "version"))
			copy_value(into->version, sizeof(into->version), value);
		else if (same_word(line, "file") && good_name(value))
			copy_value(into->file, sizeof(into->file), value);
		else if (same_word(line, "patch"))
		{
			if (into->patches == RECOMP_PATCHES || strpbrk(value, "/\\:")
				|| !join(path, folder, value) || !load_patch(&into->patch[into->patches], path))
				return 0;
			into->patches++;
		}
	}
	return into->name[0] && into->play[0] && into->file[0] && into->patches;
}

int recomps_load(recomp *list, int size, const char *folder, int *bad)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state = 0;
	int count = 0;

	*bad = 0;
	while (count < size && folder_next(&state, folder, name, sizeof(name)))
	{
		if (join(path, folder, name) && load_recomp(&list[count], path))
			count++;
		else
			++*bad;
	}
	folder_stop(&state);
	return count;
}

/* ---------- finding the games */

/* an xbe's title id, 0 if it is not one */
static uint32_t xbe_title(const char *path)
{
	uint8_t header[0x1000];
	uint32_t size, certificate, title = 0;
	file from = file_open(path);

	if (!from)
		return 0;
	size = file_size(from);
	if (size > sizeof(header))
		size = sizeof(header);
	if (size >= 0x178 && file_read(from, header, size) && !memcmp(header, "XBEH", 4))
	{
		certificate = number(header + 0x118) - number(header + 0x104);
		if (certificate <= size - 12)
			title = number(header + certificate + 8);
	}
	file_close(from);
	return title;
}

void recomp_xbe_path(const recomp *list, const recomp_install *install, int custom, char *path)
{
	if (!join(path, install->folder, custom ? list[install->recomp].file : "default.xbe"))
		path[0] = 0;
}

int recomp_check(const recomp *list, recomp_install *install, recomp_progress progress)
{
	const recomp *mine = &list[install->recomp];
	char path[PATH_SIZE];
	uint8_t digest[32];
	uint32_t size;
	file from;
	int i;

	install->state = INSTALL_UNKNOWN;
	install->patch = -1;
	recomp_xbe_path(list, install, 0, path);
	if (!(from = file_open(path)))
		return install->state;
	size = file_size(from);
	file_close(from);
	for (i = 0; i < mine->patches; i++)
	{
		if (mine->patch[i].game_size == size
			&& hash_file(path, &mine->patch[i], digest, progress, "CHECKING YOUR GAME")
			&& !memcmp(digest, mine->patch[i].game_hash, 32))
		{
			install->patch = i;
			break;
		}
	}
	if (install->patch < 0)
	{
		/* shown, so that somebody can ask for it to be added */
		if (!hash_file(path, 0, install->hash, progress, "CHECKING YOUR GAME"))
			memset(install->hash, 0, 32);
		return install->state;
	}
	install->state = INSTALL_RETAIL;
	recomp_xbe_path(list, install, 1, path);
	if (file_exists(path))
	{
		install->state = INSTALL_OLD;
		if (hash_file(path, 0, digest, progress, "CHECKING THE CUSTOM VERSION")
			&& !memcmp(digest, mine->patch[install->patch].result_hash, 32))
			install->state = INSTALL_READY;
	}
	return install->state;
}

static int find(const recomp *list, int count, const char *folder, int depth,
	recomp_install *installs, int found, int size, recomp_progress progress)
{
	char path[PATH_SIZE], name[PATH_SIZE];
	void *state = 0;
	uint32_t title;
	int i, j;

	if (!join(path, folder, "default.xbe"))
		return found;
	if (file_exists(path))
	{
		title = xbe_title(path);
		for (i = 0; title && i < count && found < size; i++)
		{
			for (j = 0; j < list[i].patches && list[i].patch[j].title != title; j++)
				;
			if (j == list[i].patches)
				continue;
			memset(&installs[found], 0, sizeof(installs[found]));
			installs[found].recomp = i;
			strcpy(installs[found].folder, folder);
			recomp_check(list, &installs[found], progress);
			found++;
		}
		return found;		/* a game: no more games inside it */
	}
	if (!depth)
		return found;
	while (found < size && folder_next(&state, folder, name, sizeof(name)))
	{
		/* saves and caches: many folders, no games */
		if (same_word(name, "TDATA") || same_word(name, "UDATA") || same_word(name, "CACHE"))
			continue;
		if (progress)
			progress(-1, name);
		if (join(path, folder, name))
			found = find(list, count, path, depth - 1, installs, found, size, progress);
	}
	folder_stop(&state);
	return found;
}

int recomps_find(const recomp *list, int count, const char *root,
	recomp_install *installs, int found, int size, recomp_progress progress)
{
	return find(list, count, root, DEPTH, installs, found, size, progress);
}

/* ---------- building */

/* the edits, read through a small buffer: most are five bytes */
typedef struct
{
	file from;
	uint32_t left, used, length;	/* left in the file; in the buffer */
	uint8_t data[4096];
} reader;

static int take(reader *in, uint8_t *to, uint32_t length)
{
	uint32_t part;

	while (length)
	{
		if (in->used == in->length)
		{
			in->length = in->left < sizeof(in->data) ? in->left : sizeof(in->data);
			in->used = 0;
			if (!in->length || !file_read(in->from, in->data, in->length))
				return 0;
			in->left -= in->length;
		}
		part = in->length - in->used < length ? in->length - in->used : length;
		memcpy(to, in->data + in->used, part);
		in->used += part;
		to += part;
		length -= part;
	}
	return 1;
}

typedef struct
{
	reader in;
	uint32_t edits, at, left, size;
} edits;

/* the next edit's place; edits are in order and never overlap */
static int next_edit(edits *todo)
{
	uint8_t pair[8];
	uint32_t at, length, end = todo->at;

	todo->at = 0xFFFFFFFF;
	todo->left = 0;
	if (!todo->edits)
		return 1;
	todo->edits--;
	if (!take(&todo->in, pair, 8))
		return 0;
	at = number(pair);
	length = number(pair + 4);
	if (at < end || at >= todo->size || !length || length > todo->size - at)
		return 0;
	todo->at = at;
	todo->left = length;
	return 1;
}

static int apply_edits(edits *todo, uint8_t *data, uint32_t at, uint32_t length)
{
	uint32_t part;

	while (todo->left && todo->at < at + length)
	{
		part = at + length - todo->at < todo->left ? at + length - todo->at : todo->left;
		if (!take(&todo->in, data + (todo->at - at), part))
			return 0;
		todo->at += part;
		todo->left -= part;
		if (!todo->left && !next_edit(todo))
			return 0;
	}
	return 1;
}

static int write_result(const recomp_patch *patch, file game, file result, recomp_progress progress)
{
	static edits todo;
	uint8_t digest[32];
	sha256 game_hash, result_hash;
	uint32_t at, length, end, part;
	int error = RECOMP_OK;

	memset(&todo, 0, sizeof(todo));
	if (!(todo.in.from = file_open(patch->path)))
		return RECOMP_BAD_PATCH;
	todo.in.left = file_size(todo.in.from);
	todo.edits = patch->edits;
	todo.size = patch->result_size;
	/* past the header, which load_patch has read */
	if (!take(&todo.in, chunk, HEADER + patch->masks * 8) || !next_edit(&todo))
		error = RECOMP_BAD_PATCH;

	sha256_begin(&game_hash);
	sha256_begin(&result_hash);
	end = patch->game_size > patch->result_size ? patch->game_size : patch->result_size;
	for (at = 0; !error && at < end; at += CHUNK)
	{
		length = end - at < CHUNK ? end - at : CHUNK;
		memset(chunk, 0, length);
		if (at < patch->game_size)
		{
			part = patch->game_size - at < length ? patch->game_size - at : length;
			if (!file_read(game, chunk, part))
			{
				error = RECOMP_CANT_READ;
				break;
			}
			memcpy(other, chunk, part);
			mask(patch, other, at, part);
			sha256_add(&game_hash, other, part);
		}
		if (at < patch->result_size)
		{
			part = patch->result_size - at < length ? patch->result_size - at : length;
			if (!apply_edits(&todo, chunk, at, part))
				error = RECOMP_BAD_PATCH;
			else if (!file_write(result, chunk, part))
				error = RECOMP_CANT_WRITE;
			else
				sha256_add(&result_hash, chunk, part);
		}
		if (progress)
			progress((int)((uint64_t)at * 100 / end), "BUILDING THE CUSTOM VERSION");
	}
	file_close(todo.in.from);
	if (error)
		return error;
	sha256_end(&game_hash, digest);
	if (memcmp(digest, patch->game_hash, 32))
		return RECOMP_WRONG_GAME;
	sha256_end(&result_hash, digest);
	return memcmp(digest, patch->result_hash, 32) ? RECOMP_BAD_PATCH : RECOMP_OK;
}

int recomp_build(const recomp *list, const recomp_install *install, recomp_progress progress)
{
	const recomp_patch *patch;
	char game_path[PATH_SIZE], path[PATH_SIZE], new_path[PATH_SIZE];
	uint8_t digest[32];
	file game, result;
	int error;

	if (install->patch < 0)
		return RECOMP_WRONG_GAME;
	patch = &list[install->recomp].patch[install->patch];
	recomp_xbe_path(list, install, 0, game_path);
	recomp_xbe_path(list, install, 1, path);
	if (!path[0] || snprintf(new_path, sizeof(new_path), "%s.new", path) >= PATH_SIZE)
		return RECOMP_CANT_WRITE;
	if (!(game = file_open(game_path)))
		return RECOMP_CANT_READ;
	if (file_size(game) != patch->game_size)
	{
		file_close(game);
		return RECOMP_WRONG_GAME;
	}
	if (!(result = file_create(new_path)))
	{
		file_close(game);
		return RECOMP_CANT_WRITE;
	}
	error = write_result(patch, game, result, progress);
	file_close(game);
	if (!file_close(result) && !error)
		error = RECOMP_CANT_WRITE;
	/* what the drive has, not what was sent to it */
	if (!error && (!hash_file(new_path, 0, digest, progress, "CHECKING IT")
		|| memcmp(digest, patch->result_hash, 32)))
		error = RECOMP_CANT_WRITE;
	if (!error && !file_move(new_path, path))
		error = RECOMP_CANT_WRITE;
	if (error)
		file_delete(new_path);
	return error;
}

int recomp_remove(const recomp *list, const recomp_install *install)
{
	char path[PATH_SIZE];

	recomp_xbe_path(list, install, 1, path);
	return path[0] && file_delete(path);
}

const char *recomp_error(int error)
{
	switch (error)
	{
	case RECOMP_OK: return "done";
	case RECOMP_CANT_READ: return "could not read your game";
	case RECOMP_CANT_WRITE: return "could not write it. is the drive full?";
	case RECOMP_WRONG_GAME: return "this is not the version of the game it needs";
	default: return "the patch is broken. install the launcher again";
	}
}
