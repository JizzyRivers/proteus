/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "recomp.h"
#include "patches.h"
#include "sha256.h"
#include "vcdiff.h"
#include <stdio.h>
#include <stdlib.h>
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

/* a whole xbe, from the drive or out of a disc image */
typedef struct
{
	file from;
	image *disc;
	uint32_t sector, size;
} source;

static image disc;

/* In an image: the player's own default.xbe, or with custom the one that was
added. change: to write in it */
static int open_inside(source *game, const char *folder, const char *image_file, int custom, int change)
{
	char path[PATH_SIZE];

	memset(game, 0, sizeof(*game));
	if (!join(path, folder, image_file) || !(change ? image_change(&disc, path) : image_open(&disc, path)))
		return 0;
	image_look(&disc, custom);
	if (image_find(&disc, "default.xbe", &game->sector, &game->size) && game->size && game->size <= LONGEST)
	{
		game->disc = &disc;
		return 1;
	}
	image_close(&disc);
	return 0;
}

static int open_source(source *game, const char *folder, const char *image_file, const char *name)
{
	char path[PATH_SIZE];

	if (image_file[0])
		return open_inside(game, folder, image_file, 0, 0);
	memset(game, 0, sizeof(*game));
	if (!join(path, folder, name) || !(game->from = file_open(path)))
		return 0;
	game->size = file_size(game->from);
	return 1;
}

static void close_source(source *game)
{
	if (game->disc)
		image_close(game->disc);
	else
		file_close(game->from);
}

/* in order from the start, in whole chunks but for the last */
static int read_source(source *game, uint32_t at, uint32_t length)
{
	return game->disc
		? image_read(game->disc, game->sector + at / SECTOR, (length + SECTOR - 1) / SECTOR, chunk)
		: file_read(game->from, chunk, length);
}

/* with a patch, the way that patch wants the game hashed */
static int hash_source(source *game, const recomp_patch *patch, uint8_t digest[32],
	progress_call progress, const char *what)
{
	sha256 hash;
	uint32_t at, length;
	int good = 1;

	if (game->from)
		good = file_seek(game->from, 0);
	sha256_begin(&hash);
	for (at = 0; good && at < game->size; at += length)
	{
		length = game->size - at < CHUNK ? game->size - at : CHUNK;
		good = read_source(game, at, length);
		if (patch)
			mask(patch, chunk, at, length);
		sha256_add(&hash, chunk, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / game->size), what);
	}
	sha256_end(&hash, digest);
	return good;
}

static int hash_file(const char *path, uint8_t digest[32], progress_call progress, const char *what)
{
	source one;
	int good;

	memset(&one, 0, sizeof(one));
	if (!(one.from = file_open(path)))
		return 0;
	one.size = file_size(one.from);
	good = hash_source(&one, 0, digest, progress, what);
	file_close(one.from);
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

/* hexadecimal, exactly so many digits */
static int read_hex(const char *text, uint8_t *to, int bytes)
{
	static const char digits[] = "0123456789abcdef";
	const char *digit;
	int i;

	for (i = 0; i < bytes * 2; i++)
	{
		if (!text[i] || !(digit = strchr(digits, text[i] >= 'A' ? text[i] | 32 : text[i])))
			return 0;
		to[i / 2] = (uint8_t)(to[i / 2] << 4 | (digit - digits));
	}
	return !text[i];
}

/* a complete xbe: only its size is looked at here, its hash when it is used */
static int load_whole(recomp_patch *patch, const char *path, const char *title, const char *hash)
{
	uint8_t number_of[4];
	file from;

	memset(patch, 0, sizeof(*patch));
	if (!read_hex(title, number_of, 4) || !read_hex(hash, patch->result_hash, 32)
		|| !(from = file_open(path)))
		return 0;
	patch->whole = 1;
	patch->title = (uint32_t)number_of[0] << 24 | number_of[1] << 16 | number_of[2] << 8 | number_of[3];
	patch->result_size = file_size(from);
	strcpy(patch->path, path);
	file_close(from);
	return patch->title && patch->result_size && patch->result_size <= LONGEST;
}

/* one of Jay's: what it makes is not known before it was put in */
static int load_jmp(recomp_patch *patch, const char *path)
{
	memset(patch, 0, sizeof(*patch));
	if (strlen(path) >= PATH_SIZE || !patches_jmp_head(path, &patch->title, patch->crc, &patch->crcs))
		return 0;
	strcpy(patch->path, path);
	return patch->jmp = 1;
}

/* somebody's .xdelta: does not say itself what it is for. title is the game's; original, if it is there, the
sha-256 of the xbe it is made for. Without that its own checksums say if it was the right one */
static int load_delta(recomp_patch *patch, const char *path, const char *title, const char *original)
{
	uint8_t number_of[4], *delta = 0;
	uint32_t size = 0;
	file from;
	int good;

	memset(patch, 0, sizeof(*patch));
	if (strlen(path) >= PATH_SIZE || !read_hex(title, number_of, 4) || (original[0] && !read_hex(original, patch->game_hash, 32))
		|| !(from = file_open(path)))
		return 0;
	size = file_size(from);
	good = size && size <= LONGEST && (delta = malloc(size)) != 0 && file_read(from, delta, size)
		&& (good = vcdiff_good(delta, size, LONGEST)) != 0 && (good == 1 || original[0]);
	file_close(from);
	free(delta);
	patch->title = (uint32_t)number_of[0] << 24 | number_of[1] << 16 | number_of[2] << 8 | number_of[3];
	patch->sure = original[0] != 0;
	strcpy(patch->path, path);
	return good && patch->title && (patch->jmp = patch->delta = 1);
}

/* a plain name for a file next to the game's own, that is not the game's own */
static int good_name(const char *name)
{
	size_t i, length = strlen(name);

	/* (42 is the longest name on the console's drive, and ".new" is added) */
	if (length < 5 || length > 38 || name[0] == '.' || !same_word(name + length - 4, ".xbe")
		|| same_word(name, "default.xbe") || same_word(name, RECOMP_ORIGINAL))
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

/* only for show, so one too many is no reason to refuse the recomp */
static void add_line(char (*lines)[RECOMP_LINE], int *count, int most, const char *value)
{
	if (*value && *count < most)
		copy_value(lines[(*count)++], RECOMP_LINE, value);
}

static int load_recomp(recomp *into, const char *folder)
{
	static char ini[INI_SIZE];
	char path[PATH_SIZE], xbe[PATH_SIZE] = "", title[12] = "", hash[68] = "", original[68] = "", *line, *next, *value, *end;
	uint32_t size;
	file from;
	int good, repo = 0, length;
	recomp_patch *patch;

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

		if (same_word(line, "repo"))
			repo = 1;
		else if (same_word(line, "name"))
			copy_value(into->name, sizeof(into->name), value);
		else if (same_word(line, "play"))
			copy_value(into->play, sizeof(into->play), value);
		else if (same_word(line, "version"))
			copy_value(into->version, sizeof(into->version), value);
		else if (same_word(line, "file") && good_name(value))
			copy_value(into->file, sizeof(into->file), value);
		else if (same_word(line, "feature"))
			add_line(into->feature, &into->features, RECOMP_FEATURES, value);
		else if (same_word(line, "next"))
			add_line(into->next, &into->nexts, RECOMP_NEXT, value);
		else if (same_word(line, "title"))
			copy_value(title, sizeof(title), value);
		else if (same_word(line, "sha256"))
			copy_value(hash, sizeof(hash), value);
		else if (same_word(line, "original"))
			copy_value(original, sizeof(original), value);
		else if (same_word(line, "instead"))
			copy_value(into->instead, sizeof(into->instead), value);
		else if (same_word(line, "xbe"))
		{
			if (strpbrk(value, "/\\:") || !join(xbe, folder, value))
				return 0;
		}
		else if (same_word(line, "patch"))
		{
			if (into->patches == RECOMP_PATCHES || strpbrk(value, "/\\:") || !join(path, folder, value))
				return 0;
			length = (int)strlen(value);
			patch = &into->patch[into->patches];
			good = length > 7 && same_word(value + length - 7, ".xdelta") ? load_delta(patch, path, title, original)
				: length > 4 && same_word(value + length - 4, ".jmp") ? load_jmp(patch, path) : load_patch(patch, path);
			if (!good)
				return repo && !file_exists(path) ? -1 : 0;
			into->patches++;
			/* (that was the one of this patch) */
			original[0] = 0;
		}
	}
	if (xbe[0])
	{
		if (into->patches || !load_whole(&into->patch[0], xbe, title, hash))
			return 0;
		into->patches = 1;
	}
	return into->name[0] && into->play[0] && into->file[0] && into->patches;
}

int recomps_load(recomp *list, int size, const char *folder, int *bad)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state = 0;
	int count = 0;

	*bad = 0;
	while (count < size && folder_next(&state, folder, 0, name, sizeof(name)))
	{
		int good = join(path, folder, name) ? load_recomp(&list[count], path) : 0;

		/* (-1: only its recomp.ini, update.c gets the rest) */
		count += good == 1;
		*bad += !good;
	}
	folder_stop(&state);
	return count;
}

/* are all the edits there, and nothing behind them? */
static int whole_patch(const recomp_patch *patch)
{
	file from = file_open(patch->path);
	uint32_t size = from ? file_size(from) : 0, at = HEADER + patch->masks * 8, i;
	uint8_t *data = size && size <= LONGEST ? malloc(size) : 0;
	int good = data && file_read(from, data, size);

	for (i = 0; good && i < patch->edits; i++)
	{
		good = at <= size && size - at >= 8 && number(data + at + 4) <= size - at - 8;
		if (good)
			at += 8 + number(data + at + 4);
	}
	good = good && at == size;
	free(data);
	if (from)
		file_close(from);
	return good;
}

int recomp_good(const char *folder)
{
	static recomp one;
	int i, good = load_recomp(&one, folder) == 1;

	for (i = 0; good && i < one.patches; i++)
		good = one.patch[i].jmp || one.patch[i].whole || whole_patch(&one.patch[i]);
	return good;
}

/* ---------- finding the games */

/* an xbe's title id, 0 if it is not one */
static uint32_t title_in(const uint8_t *xbe, uint32_t size)
{
	uint32_t certificate;

	if (size < 0x178 || memcmp(xbe, "XBEH", 4))
		return 0;
	certificate = number(xbe + 0x118) - number(xbe + 0x104);
	return certificate <= size - 12 ? number(xbe + certificate + 8) : 0;
}

static uint32_t xbe_title(source *game)
{
	uint32_t size = game->size < 0x1000 ? game->size : 0x1000;

	return size >= 0x178 && read_source(game, 0, size) ? title_in(chunk, size) : 0;
}

uint32_t recomp_title(const char *folder, const char *image_file)
{
	source game;
	uint32_t title;
	char path[PATH_SIZE], note[PATH_SIZE];
	/* (a custom version can have another title id than the game it is made from) */
	int away = !image_file[0] && join(path, folder, RECOMP_ORIGINAL) && file_exists(path) && join(note, folder, RECOMP_NOTE) && file_exists(note);

	if (!open_source(&game, folder, image_file, away ? RECOMP_ORIGINAL : "default.xbe"))
		return 0;
	title = xbe_title(&game);
	close_source(&game);
	return title;
}

int recomp_own(const recomp_install *install, const char *name, uint32_t more, uint8_t **data, uint32_t *size,
	uint32_t *room, progress_call progress)
{
	source game;
	uint32_t at, length;
	int error = RECOMP_OK;

	*data = 0;
	if (!open_source(&game, install->folder, install->image, name ? name : install->away ? RECOMP_ORIGINAL : "default.xbe"))
		return RECOMP_CANT_READ;
	if (name && game.disc && !image_find(game.disc, name, &game.sector, &game.size))
		game.size = 0;
	if (game.size < 0x178 || game.size > LONGEST || more > LONGEST)
		error = RECOMP_CANT_READ;
	else if (!(*data = malloc(game.size + more)))
		error = RECOMP_NO_MEMORY;
	for (at = 0; !error && at < game.size; at += length)
	{
		length = game.size - at < CHUNK ? game.size - at : CHUNK;
		if (!read_source(&game, at, length))
			error = RECOMP_CANT_READ;
		else
			memcpy(*data + at, chunk, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / game.size), "reading your game");
	}
	*size = game.size;
	*room = game.size + more;
	close_source(&game);
	if (error)
	{
		free(*data);
		*data = 0;
	}
	return error;
}

/* its xbe while that is not default.xbe */
static const char *file_of(const recomp *list, const recomp_install *install)
{
	return install->both ? PATCHES_XBE : list[install->recomp].file;
}

void recomp_xbe_path(const recomp *list, const recomp_install *install, int custom, char *path)
{
	const char *name = install->image[0] ? "default.xbe" : custom ? install->on ? "default.xbe" : file_of(list, install)
		: install->away ? RECOMP_ORIGINAL : "default.xbe";

	if (!join(path, install->folder, name))
		path[0] = 0;
}

/* the power went out halfway a switch: the player's own one comes back */
void recomp_mend(const char *folder)
{
	char path[PATH_SIZE], original[PATH_SIZE];

	if (join(path, folder, "default.xbe") && join(original, folder, RECOMP_ORIGINAL)
		&& !file_exists(path) && file_exists(original))
		file_move(original, path);
}

/* Is default.xbe a custom version that was put there? And what was its own
name. The note has its hash too: when somebody has copied another default.xbe
over it, that one is theirs */
static int switched(const char *folder, char name[RECOMP_FILE], progress_call progress)
{
	static const char digits[] = "0123456789abcdef";
	char path[PATH_SIZE], text[RECOMP_FILE + 66];
	uint8_t digest[32];
	uint32_t size;
	file note;
	int i, length, good;

	if (!join(path, folder, RECOMP_ORIGINAL) || !file_exists(path)
		|| !join(path, folder, RECOMP_NOTE) || !(note = file_open(path)))
		return 0;
	size = file_size(note);
	size = size < sizeof(text) - 1 ? size : sizeof(text) - 1;
	good = file_read(note, text, size);
	file_close(note);
	text[good ? size : 0] = 0;
	for (length = 0; text[length] && text[length] != ' '; length++)
		;
	if (length >= RECOMP_FILE || strlen(text + length) < 65)
		return 0;
	memcpy(name, text, length);
	name[length] = 0;
	if (!good_name(name) || !join(path, folder, "default.xbe")
		|| !hash_file(path, digest, progress, "checking your game"))
		return 0;
	for (i = 0; i < 64; i++)
		if (text[length + 1 + i] != digits[digest[i / 2] >> (i & 1 ? 0 : 4) & 15])
			return 0;
	return 1;
}

static void see_names(const recomp *list, recomp_install *install, int away, const char *name)
{
	install->away = away;
	install->on = away && same_word(name, list[install->recomp].file);
	install->patched = away && same_word(name, PATCHES_XBE);
	install->both = 0;
}

/* the custom version in an image, as far as there is one. game is the image, and
looks at the custom one after this */
static int check_inside(const recomp *mine, recomp_install *install, source *game, progress_call progress)
{
	const recomp_patch *patch = &mine->patch[install->patch];
	uint8_t digest[32], made[32];
	uint32_t size = patch->result_size;
	int both = 0;

	install->patched = install->away && same_word(image_grown_name(game->disc), PATCHES_XBE);
	install->both = install->on = 0;
	memcpy(made, patch->result_hash, 32);
	if (!same_word(image_grown_name(game->disc), mine->file))
	{
		if (same_word(image_grown_name(game->disc), PATCHES_XBE))
			both = patches_both(install->folder, mine->play, patch, made, &size);
		if (!both)
			return image_fits(game->disc, patch->result_size) ? INSTALL_RETAIL : INSTALL_PACKED;
		install->both = 1;
	}
	install->on = install->away;
	image_look(game->disc, 1);
	return both != 2 && image_find(game->disc, "default.xbe", &game->sector, &game->size)
		&& game->size == size
		&& hash_source(game, 0, digest, progress, "checking the custom version")
		&& !memcmp(digest, made, 32) ? INSTALL_READY : INSTALL_OLD;
}

int recomp_put(const recomp_patch *patch, uint8_t **data, uint32_t *size)
{
	uint8_t *delta = 0, *made = 0, digest[32];
	uint32_t length = 0, made_size;
	sha256 hash;
	file from;

	if (!patch->delta)
		return patches_jmp_put(patch->path, data, size);
	if (patch->sure)
	{
		sha256_begin(&hash);
		sha256_add(&hash, *data, *size);
		sha256_end(&hash, digest);
		if (memcmp(digest, patch->game_hash, 32))
			return 0;
	}
	if (!(from = file_open(patch->path)))
		return 0;
	length = file_size(from);
	if (length && length <= LONGEST && (delta = malloc(length)) && file_read(from, delta, length))
		made = vcdiff_make(delta, length, *data, *size, LONGEST, patch->sure, &made_size);
	file_close(from);
	free(delta);
	if (made && (made_size < 0x178 || memcmp(made, "XBEH", 4)))
	{
		free(made);
		made = 0;
	}
	if (!made)
		return 0;
	free(*data);
	*data = made;
	*size = made_size;
	return 1;
}

/* a .jmp or .xdelta: is this the xbe it is for? Then what it makes of it is put in memory once, to know
that when it is seen again */
static int fits_jmp(const recomp_patch *patch, source *game, progress_call progress)
{
	recomp_patch *known = (recomp_patch *)patch;
	uint8_t *data;
	uint32_t at, length, size = game->size, crc = 0;
	sha256 hash;
	int i, good = size >= 0x178 && size <= LONGEST && (!game->from || file_seek(game->from, 0)) && (data = malloc(size)) != 0;

	if (!good)
		return 0;
	for (at = 0; good && at < size; at += length)
	{
		length = size - at < CHUNK ? size - at : CHUNK;
		good = read_source(game, at, length);
		memcpy(data + at, chunk, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / size), "checking your game");
	}
	if (good)
		crc = patches_crc(data, size);
	for (i = 0; i < patch->crcs && patch->crc[i] != crc; i++)
		;
	good = good && (i < patch->crcs || (patch->delta && title_in(data, size) == patch->title));
	if (good && (!patch->result_size || patch->made_of != crc))
	{
		good = recomp_put(patch, &data, &size) && size <= LONGEST;
		if (good)
		{
			sha256_begin(&hash);
			sha256_add(&hash, data, size);
			sha256_end(&hash, known->result_hash);
			known->result_size = size;
			known->made_of = crc;
		}
	}
	free(data);
	return good;
}

static int check(const recomp *list, recomp_install *install, source *game, progress_call progress)
{
	const recomp *mine = &list[install->recomp];
	char path[PATH_SIZE];
	uint8_t digest[32], made[32];
	uint32_t size;
	int i, both;

	install->state = INSTALL_UNKNOWN;
	install->patch = -1;
	if (install->image[0])
		install->away = game->disc->on;
	for (i = 0; i < mine->patches; i++)
	{
		/* a complete xbe goes with any version of the game, but never with
		itself: then the player's own one is gone, and this is not it */
		if (mine->patch[i].whole && (install->image[0] || (hash_source(game, 0, digest, progress, "checking your game")
			&& memcmp(digest, mine->patch[i].result_hash, 32))))
		{
			install->patch = i;
			break;
		}
		if (mine->patch[i].jmp && fits_jmp(&mine->patch[i], game, progress))
		{
			install->patch = i;
			break;
		}
		if (!mine->patch[i].whole && !mine->patch[i].jmp && mine->patch[i].game_size == game->size
			&& hash_source(game, &mine->patch[i], digest, progress, "checking your game")
			&& !memcmp(digest, mine->patch[i].game_hash, 32))
		{
			install->patch = i;
			break;
		}
	}
	if (install->patch < 0)
	{
		/* shown, so that somebody can ask for it to be added */
		if (!hash_source(game, 0, install->hash, progress, "checking your game"))
			memset(install->hash, 0, 32);
		return install->state;
	}
	if (install->image[0])
		return install->state = check_inside(mine, install, game, progress);
	install->state = INSTALL_RETAIL;
	memcpy(made, mine->patch[install->patch].result_hash, 32);
	both = install->on || mine->patch[install->patch].whole ? 0
		: patches_both(install->folder, mine->play, &mine->patch[install->patch], made, &size);
	if (both && (install->patched || (join(path, install->folder, PATCHES_XBE) && file_exists(path))))
	{
		install->both = 1;
		install->on = install->patched;
	}
	else
		memcpy(made, mine->patch[install->patch].result_hash, 32);
	recomp_xbe_path(list, install, 1, path);
	if (file_exists(path))
	{
		install->state = INSTALL_OLD;
		if (!(install->both && both == 2) && hash_file(path, digest, progress, "checking the custom version")
			&& !memcmp(digest, made, 32))
			install->state = INSTALL_READY;
	}
	return install->state;
}

int recomp_check(const recomp *list, recomp_install *install, progress_call progress)
{
	source game;
	char name[RECOMP_FILE];

	install->state = INSTALL_UNKNOWN;
	install->patch = -1;
	if (!install->image[0])
		recomp_mend(install->folder);
	see_names(list, install, !install->image[0] && switched(install->folder, name, progress), name);
	if (open_source(&game, install->folder, install->image, install->away ? RECOMP_ORIGINAL : "default.xbe"))
	{
		check(list, install, &game, progress);
		close_source(&game);
	}
	return install->state;
}

/* is this one of the games? image_file is "" for a normal folder */
static int look_at(const recomp *list, int count, const char *folder, const char *image_file,
	recomp_install *installs, int found, int size, progress_call progress)
{
	source game;
	uint32_t title;
	char name[RECOMP_FILE];
	uint32_t sector, length;
	int i, j, away;

	if (strlen(image_file) >= sizeof(installs->image))
		return found;
	if (!image_file[0])
		recomp_mend(folder);
	away = !image_file[0] && switched(folder, name, progress);
	if (!open_source(&game, folder, image_file, away ? RECOMP_ORIGINAL : "default.xbe"))
		return found;
	title = xbe_title(&game);
	sector = game.sector;
	length = game.size;
	for (i = 0; title && i < count && found < size; i++)
	{
		for (j = 0; j < list[i].patches && list[i].patch[j].title != title; j++)
			;
		if (j == list[i].patches)
			continue;
		memset(&installs[found], 0, sizeof(installs[found]));
		installs[found].recomp = i;
		strcpy(installs[found].folder, folder);
		strcpy(installs[found].image, image_file);
		see_names(list, &installs[found], away, name);
		if (game.disc)
			image_look(game.disc, 0);
		game.sector = sector;
		game.size = length;
		check(list, &installs[found], &game, progress);
		found++;
	}
	close_source(&game);
	return found;
}

/* does the small default.xbe beside an image say it is one of the games? */
static int stub_fits(const recomp *list, int count, const char *folder)
{
	source stub;
	uint32_t title;
	int i, j;

	if (!open_source(&stub, folder, "", "default.xbe"))
		return 1;		/* nothing there to say no */
	title = xbe_title(&stub);
	close_source(&stub);
	if (!title)
		return 1;		/* some do not know their game */
	for (i = 0; i < count; i++)
		for (j = 0; j < list[i].patches; j++)
			if (list[i].patch[j].title == title)
				return 1;
	return 0;
}

int recomps_seen;

static int find(const recomp *list, int count, const char *folder, int depth, int thorough,
	recomp_install *installs, int found, int size, progress_call progress)
{
	char path[PATH_SIZE], name[PATH_SIZE];
	void *state = 0;
	int images = 0;

	if (!join(path, folder, "default.xbe"))
		return found;
	/* first: beside an image, default.xbe only starts the image */
	while (found < size && folder_next(&state, folder, 1, name, sizeof(name)))
	{
		if (!image_name(name))
			continue;
		if (!images++ && !thorough && !stub_fits(list, count, folder))
			break;
		found = look_at(list, count, folder, name, installs, found, size, progress);
	}
	folder_stop(&state);
	recomps_seen += images || file_exists(path);
	if (!images)
		recomp_mend(folder);
	/* a game: no more games inside it. (but the default.xbe on a drive itself is the dashboard) */
	if (file_exists(path) && depth < DEPTH)
		return images ? found : look_at(list, count, folder, "", installs, found, size, progress);
	if (!depth)
		return found;
	while (found < size && folder_next(&state, folder, 0, name, sizeof(name)))
	{
		/* saves and caches: many folders, no games */
		if (same_word(name, "TDATA") || same_word(name, "UDATA") || same_word(name, "CACHE"))
			continue;
		if (progress && progress(-1, name))
			break;
		if (join(path, folder, name))
			found = find(list, count, path, depth - 1, thorough, installs, found, size, progress);
	}
	folder_stop(&state);
	return found;
}

/* ---------- unpacking */

uint64_t recomp_room(const recomp_install *install)
{
	source game;
	uint64_t room;

	if (!install->image[0] || !open_source(&game, install->folder, install->image, "default.xbe"))
		return 0;
	room = image_room(game.disc);
	close_source(&game);
	return room;
}

int recomp_unpack(const recomp *list, recomp_install *install, const char *where,
	progress_call progress)
{
	recomp_install made = *install;
	source game;
	char name[sizeof(install->image)], *end;
	int error;

	/* named after the image, without ".cci", ".1" and " (USA)": 42 is the
	longest name on the console's drive */
	strcpy(name, install->image);
	name[strlen(name) > 4 ? strlen(name) - 4 : 0] = 0;
	if ((end = strstr(name, ".1")) && !end[2])
		*end = 0;
	if ((end = strstr(name, " (")) && end > name)
		*end = 0;
	if (snprintf(made.folder, sizeof(made.folder), "%s%s%.32s Unpacked", where, SLASH, name) >= PATH_SIZE)
		return RECOMP_CANT_WRITE;
	made.image[0] = 0;
	if (!install->image[0] || !open_source(&game, install->folder, install->image, "default.xbe"))
		return RECOMP_BAD_IMAGE;
	error = folder_make(where) ? image_unpack(game.disc, made.folder, progress) : UNPACK_CANT_WRITE;
	close_source(&game);
	if (error)
		return error == UNPACK_BROKEN ? RECOMP_BAD_IMAGE
			: error == UNPACK_STOPPED ? RECOMP_STOPPED : RECOMP_CANT_WRITE;
	recomp_check(list, &made, 0);
	*install = made;
	return RECOMP_OK;
}

int recomps_find(const recomp *list, int count, const char *root, int thorough,
	recomp_install *installs, int found, int size, progress_call progress)
{
	return find(list, count, root, DEPTH, thorough, installs, found, size, progress);
}

/* ---------- the list of what it found: a line that says for which recomps,
then <folder>|<image> for each */

static void titles_line(const recomp *list, int count, char *line, int size)
{
	int i, j, length = snprintf(line, size, "RCF3");

	for (i = 0; i < count; i++)
		for (j = 0; j < list[i].patches && length < size; j++)
			length += snprintf(line + length, size - length, " %08X", (unsigned)list[i].patch[j].title);
}

static char list_text[16 * 1024], titles[RECOMPS * RECOMP_PATCHES * 9 + 8];

int recomps_remember(const recomp *list, int count, const recomp_install *installs, int found,
	const char *path)
{
	int i, length, good;
	file to;

	titles_line(list, count, titles, sizeof(titles));
	length = snprintf(list_text, sizeof(list_text), "%s\n", titles);
	for (i = 0; i < found && length < (int)sizeof(list_text); i++)
		if (!i || strcmp(installs[i].folder, installs[i - 1].folder)
			|| strcmp(installs[i].image, installs[i - 1].image))
			length += snprintf(list_text + length, sizeof(list_text) - length, "%s|%s\n",
				installs[i].folder, installs[i].image);
	if (length >= (int)sizeof(list_text) || !(to = file_create(path)))
		return 0;
	good = file_write(to, list_text, length);
	return file_close(to) && good;
}

int recomps_recall(const recomp *list, int count, recomp_install *installs, int size,
	const char *path, progress_call progress)
{
	char *line, *next, *image_file;
	uint32_t length;
	int found = 0, good;
	file from = file_open(path);

	if (!from)
		return -1;
	length = file_size(from);
	good = length < sizeof(list_text) && file_read(from, list_text, length);
	file_close(from);
	if (!good)
		return -1;
	list_text[length] = 0;
	titles_line(list, count, titles, sizeof(titles));
	next = strchr(list_text, '\n');
	if (!next || (size_t)(next - list_text) != strlen(titles) || memcmp(list_text, titles, strlen(titles)))
		return -1;
	for (line = next + 1; (next = strchr(line, '\n')); line = next + 1)
	{
		*next = 0;
		image_file = strchr(line, '|');
		if (!image_file || image_file - line >= PATH_SIZE)
			return -1;
		*image_file++ = 0;
		found = look_at(list, count, line, image_file, installs, found, size, progress);
	}
	return found;
}

int recomps_tidy(recomp_install *installs, int found)
{
	int i, j, kept = 0;

	for (i = 0; i < found; i++)
		for (j = 0; installs[i].state == INSTALL_PACKED && j < found; j++)
			if (!installs[j].image[0] && installs[j].recomp == installs[i].recomp
				&& installs[j].patch == installs[i].patch)
				installs[i].recomp = -1;
	for (i = 0; i < found; i++)
		if (installs[i].recomp >= 0)
			installs[kept++] = installs[i];
	return kept;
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

/* where the custom version goes: a file, or into the image */
typedef struct
{
	file to;
	image *disc;
} target;

static int put(const target *result, const void *data, uint32_t length)
{
	return result->disc ? image_put(result->disc, data, length) : file_write(result->to, data, length);
}

int recomp_pieces(const recomp_patch *patch, void *with, int (*put_it)(void *with, uint32_t at, const uint8_t *data, uint32_t length))
{
	static edits todo;
	uint32_t part;
	int good;

	memset(&todo, 0, sizeof(todo));
	if (!(todo.in.from = file_open(patch->path)))
		return 0;
	todo.in.left = file_size(todo.in.from);
	todo.edits = patch->edits;
	todo.size = patch->result_size;
	good = take(&todo.in, chunk, HEADER + patch->masks * 8) && next_edit(&todo);
	while (good && todo.left)
	{
		part = todo.left < CHUNK ? todo.left : CHUNK;
		good = take(&todo.in, chunk, part) && put_it(with, todo.at, chunk, part);
		todo.at += part;
		todo.left -= part;
		if (good && !todo.left)
			good = next_edit(&todo);
	}
	file_close(todo.in.from);
	return good;
}

static int write_result(const recomp_patch *patch, source *game, const target *result, progress_call progress)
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
		part = 0;
		if (at < patch->game_size)
		{
			part = patch->game_size - at < length ? patch->game_size - at : length;
			if (!read_source(game, at, part))
			{
				error = RECOMP_CANT_READ;
				break;
			}
			memcpy(other, chunk, part);
			mask(patch, other, at, part);
			sha256_add(&game_hash, other, part);
		}
		memset(chunk + part, 0, length - part);
		if (at < patch->result_size)
		{
			part = patch->result_size - at < length ? patch->result_size - at : length;
			if (!apply_edits(&todo, chunk, at, part))
				error = RECOMP_BAD_PATCH;
			else if (!put(result, chunk, part))
				error = RECOMP_CANT_WRITE;
			else
				sha256_add(&result_hash, chunk, part);
		}
		if (progress)
			progress((int)((uint64_t)at * 100 / end), "building the custom version");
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

static int copy_whole(const recomp_patch *patch, const target *result, progress_call progress)
{
	uint8_t digest[32];
	uint32_t at, length;
	sha256 hash;
	file from = patch->data ? 0 : file_open(patch->path);
	int error = patch->data || (from && file_size(from) == patch->result_size) ? RECOMP_OK : RECOMP_BAD_PATCH;

	sha256_begin(&hash);
	for (at = 0; !error && at < patch->result_size; at += length)
	{
		length = patch->result_size - at < CHUNK ? patch->result_size - at : CHUNK;
		if (patch->data)
			memcpy(chunk, patch->data + at, length);
		if (!patch->data && !file_read(from, chunk, length))
			error = RECOMP_BAD_PATCH;
		else if (!put(result, chunk, length))
			error = RECOMP_CANT_WRITE;
		sha256_add(&hash, chunk, length);
		if (progress)
			progress((int)((uint64_t)at * 100 / patch->result_size), "copying the custom version");
	}
	if (from)
		file_close(from);
	sha256_end(&hash, digest);
	return error ? error : memcmp(digest, patch->result_hash, 32) ? RECOMP_BAD_PATCH : RECOMP_OK;
}

static int build(const recomp *list, const recomp_install *install, progress_call progress)
{
	const recomp_patch *patch;
	char game_path[PATH_SIZE], path[PATH_SIZE], new_path[PATH_SIZE];
	uint8_t digest[32];
	source game;
	target result = { 0, 0 };
	int error;

	if (install->patch < 0 || install->image[0])
		return RECOMP_WRONG_GAME;
	patch = &list[install->recomp].patch[install->patch];
	recomp_xbe_path(list, install, 0, game_path);
	recomp_xbe_path(list, install, 1, path);
	if (!path[0] || snprintf(new_path, sizeof(new_path), "%s.new", path) >= PATH_SIZE)
		return RECOMP_CANT_WRITE;
	memset(&game, 0, sizeof(game));
	if (!(game.from = file_open(game_path)))
		return RECOMP_CANT_READ;
	if (!patch->whole && file_size(game.from) != patch->game_size)
	{
		file_close(game.from);
		return RECOMP_WRONG_GAME;
	}
	if (!(result.to = file_create(new_path)))
	{
		file_close(game.from);
		return RECOMP_CANT_WRITE;
	}
	error = patch->whole ? copy_whole(patch, &result, progress)
		: write_result(patch, &game, &result, progress);
	file_close(game.from);
	if (!file_close(result.to) && !error)
		error = RECOMP_CANT_WRITE;
	/* what the drive has, not what was sent to it */
	if (!error && (!hash_file(new_path, digest, progress, "checking it")
		|| memcmp(digest, patch->result_hash, 32)))
		error = RECOMP_CANT_WRITE;
	if (!error && !file_move(new_path, path))
		error = RECOMP_CANT_WRITE;
	if (error)
		file_delete(new_path);
	return error;
}

/* The same in an image. The game's own xbe is never written to: whatever goes
wrong, the image gets its old end back */
static int build_inside(const recomp *list, const recomp_install *install, progress_call progress)
{
	const recomp_patch *patch;
	uint8_t digest[32];
	source game;
	target result = { 0, &disc };
	int error = RECOMP_OK, good;

	if (install->patch < 0)
		return RECOMP_WRONG_GAME;
	patch = &list[install->recomp].patch[install->patch];
	/* an older one, and what a power cut has left */
	if (!open_inside(&game, install->folder, install->image, 0, 1))
		return RECOMP_CANT_WRITE;
	good = image_shrink(&disc);
	image_close(&disc);
	if (!good || !open_inside(&game, install->folder, install->image, 0, 1))
		return RECOMP_CANT_WRITE;
	if (!patch->whole && game.size != patch->game_size)
		error = RECOMP_WRONG_GAME;
	else if (!image_grow(&disc, list[install->recomp].file, patch->result_size, patch->files, patch->over))
		error = RECOMP_CANT_WRITE;
	if (!error)
		error = patch->whole ? copy_whole(patch, &result, progress)
			: write_result(patch, &game, &result, progress);
	if (!error && !image_finish(&disc))
		error = RECOMP_CANT_WRITE;
	if (error)
		image_shrink(&disc);
	image_close(&disc);
	if (error)
		return error;
	/* what the drive has, the way the game will find it */
	good = open_inside(&game, install->folder, install->image, 1, 0);
	if (good)
	{
		good = disc.grown && game.size == patch->result_size && hash_source(&game, 0, digest, progress, "checking it")
			&& !memcmp(digest, patch->result_hash, 32) && image_has(&disc, patch->files, patch->over);
		image_close(&disc);
	}
	if (good && !install->on)
		return RECOMP_OK;
	if (!open_inside(&game, install->folder, install->image, 0, 1))
		return RECOMP_CANT_WRITE;
	if (!good)
		image_shrink(&disc);
	else
		good = image_switch(&disc, 1);
	image_close(&disc);
	return good ? RECOMP_OK : RECOMP_CANT_WRITE;
}

static int use_inside(const recomp *list, const recomp_install *install, int custom)
{
	source game;
	int error = RECOMP_OK;

	if (!open_inside(&game, install->folder, install->image, 0, 1))
		return RECOMP_CANT_WRITE;
	if (custom && !same_word(image_grown_name(&disc), file_of(list, install)))
		error = RECOMP_CANT_READ;
	else if ((custom || disc.on) && !image_switch(&disc, custom))
		error = RECOMP_CANT_WRITE;
	image_close(&disc);
	return error;
}

static int remove_inside(const recomp *list, const recomp_install *install)
{
	source game;
	int good;

	if (!open_inside(&game, install->folder, install->image, 0, 1))
		return 0;
	/* (or what a power cut has left) */
	good = (disc.left_over || same_word(image_grown_name(&disc), list[install->recomp].file)) && image_shrink(&disc);
	image_close(&disc);
	return good;
}

/* ---------- which one is default.xbe */

static int put_back(const char *folder, const char *name)
{
	char path[PATH_SIZE], original[PATH_SIZE], custom[PATH_SIZE], note[PATH_SIZE];

	if (!join(path, folder, "default.xbe") || !join(original, folder, RECOMP_ORIGINAL)
		|| !join(custom, folder, name) || !join(note, folder, RECOMP_NOTE)
		|| !file_move(path, custom))
		return RECOMP_CANT_WRITE;
	if (!file_move(original, path))
	{
		file_move(custom, path);
		return RECOMP_CANT_WRITE;
	}
	file_delete(note);
	return RECOMP_OK;
}

static int write_note(const char *path, const char *name, const uint8_t digest[32])
{
	char text[512];
	int i, length = snprintf(text, sizeof(text), "%s ", name), good;
	file note = file_create(path);

	if (!note)
		return 0;
	for (i = 0; i < 32; i++)
		length += snprintf(text + length, sizeof(text) - length, "%02x", digest[i]);
	length += snprintf(text + length, sizeof(text) - length,
		"\r\n\r\ndefault.xbe is a custom version, put there by Proteus.\r\n"
		"Your own one is " RECOMP_ORIGINAL ", nothing in it was changed.\r\n"
		"Proteus can switch them. By hand: rename default.xbe to %s\r\n"
		"and " RECOMP_ORIGINAL " to default.xbe.\r\n", name);
	good = file_write(note, text, length);
	return file_close(note) && good;
}

int recomp_use(const recomp *list, const recomp_install *install, int custom, progress_call progress)
{
	const char *folder = install->folder, *file = file_of(list, install);
	char name[RECOMP_FILE], path[PATH_SIZE], original[PATH_SIZE], mine[PATH_SIZE], note[PATH_SIZE];
	uint8_t digest[32], other_digest[32];
	int error;

	if (install->image[0])
		return use_inside(list, install, custom);
	recomp_mend(folder);
	if (switched(folder, name, progress))
	{
		if (custom && same_word(name, file))
			return RECOMP_OK;
		if ((error = put_back(folder, name)))
			return error;
	}
	if (!custom)
		return RECOMP_OK;
	if (install->patch < 0)
		return RECOMP_WRONG_GAME;
	if (!join(path, folder, "default.xbe") || !join(original, folder, RECOMP_ORIGINAL)
		|| !join(mine, folder, file) || !join(note, folder, RECOMP_NOTE))
		return RECOMP_CANT_WRITE;
	if (file_exists(original))
	{
		/* one that is not in use: only fine if it is the same */
		if (!hash_file(path, digest, progress, "checking your game")
			|| !hash_file(original, other_digest, progress, "checking your game")
			|| memcmp(digest, other_digest, 32))
			return RECOMP_IN_THE_WAY;
		if (!file_delete(original))
			return RECOMP_CANT_WRITE;
	}
	if (!hash_file(mine, digest, progress, "checking the custom version"))
		return RECOMP_CANT_READ;
	/* the note first: without the original beside it, it means nothing */
	if (!write_note(note, file, digest) || !file_move(path, original))
	{
		file_delete(note);
		return RECOMP_CANT_WRITE;
	}
	if (!file_move(mine, path))
	{
		file_move(original, path);
		file_delete(note);
		return RECOMP_CANT_WRITE;
	}
	return RECOMP_OK;
}

/* a .jmp goes in in memory, and from there it is a complete xbe */
static int build_jmp(const recomp *list, const recomp_install *install, progress_call progress)
{
	static recomp one;
	recomp_install same = *install;
	recomp_patch *made = &one.patch[install->patch];
	uint8_t *data = 0;
	uint32_t size, room;
	sha256 hash;
	int error = recomp_own(install, 0, 0, &data, &size, &room, progress);

	if (error)
		return error;
	one = list[install->recomp];
	same.recomp = 0;
	if (patches_crc(data, size) != made->made_of)
		error = RECOMP_WRONG_GAME;
	else if (!recomp_put(made, &data, &size) || size > LONGEST)
		error = RECOMP_BAD_PATCH;
	else
	{
		sha256_begin(&hash);
		sha256_add(&hash, data, size);
		sha256_end(&hash, made->result_hash);
		made->result_size = size;
		made->data = data;
		made->whole = 1;
		made->jmp = 0;
		error = recomp_build(&one, &same, progress);
	}
	free(data);
	return error;
}

int recomp_build(const recomp *list, const recomp_install *install, progress_call progress)
{
	recomp_install beside = *install;
	const recomp *mine = &list[install->recomp];
	char path[PATH_SIZE], made[PATH_SIZE], note[PATH_SIZE];
	int error;

	if (install->patch >= 0 && !mine->patch[install->patch].whole)
	{
		if (patches_there(install))
			return patches_join(list, install, 1, progress);
		if (mine->patch[install->patch].jmp)
			return build_jmp(list, install, progress);
	}
	if (install->image[0])
		return build_inside(list, install, progress);
	if (!install->on)
		return build(list, install, progress);
	/* an update of the one in use. First next to it: until that is good, nothing
	changes. From the moment the old one is gone, recomp_mend() gives the original back */
	beside.on = 0;
	if ((error = build(list, &beside, progress)))
		return error;
	if (join(path, install->folder, "default.xbe") && join(made, install->folder, mine->file)
		&& join(note, install->folder, RECOMP_NOTE) && file_delete(path)
		&& write_note(note, mine->file, mine->patch[install->patch].result_hash) && file_move(made, path))
		return RECOMP_OK;
	recomp_mend(install->folder);
	return RECOMP_CANT_WRITE;
}

int recomp_remove(const recomp *list, const recomp_install *install)
{
	char path[PATH_SIZE];

	if (install->both)
		/* (and the one without patches, if that is still there) */
		return !patches_join(list, install, 0, 0) && (install->image[0] || !join(path, install->folder, list[install->recomp].file)
			|| !file_exists(path) || file_delete(path));
	if (install->image[0])
		return remove_inside(list, install);
	if (install->on && recomp_use(list, install, 0, 0))
		return 0;
	return join(path, install->folder, list[install->recomp].file) && file_delete(path);
}

const char *recomp_error(int error)
{
	switch (error)
	{
	case RECOMP_OK: return "done";
	case RECOMP_CANT_READ: return "could not read your game";
	case RECOMP_CANT_WRITE: return "could not write it. is the drive full?";
	case RECOMP_WRONG_GAME: return "this is not the version of the game it needs";
	case RECOMP_BAD_IMAGE: return "the game's image is damaged or a part is missing";
	case RECOMP_IN_THE_WAY: return "another ...-original.xbe is in the way";
	case RECOMP_NO_MEMORY: return "this game is too big for the memory";
	case RECOMP_NO_PATCHES: return "the patches in it are gone from the patches folder";
	case RECOMP_CLASH: return patches_why();
	case RECOMP_STOPPED: return "stopped, and cleaned up";
	default: return "the custom version is broken. install the launcher again";
	}
}
