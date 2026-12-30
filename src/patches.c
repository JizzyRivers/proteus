/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "patches.h"
#include "sha256.h"
#include "trainer.h"
#include "unzip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* in the game's folder: which switches are on */
#define PATCHES_NOTE "proteus-patches.txt"

enum
{
	CONTAINERS = 256, TITLES = 4, CRCS = 8, HEAD = 1024,
	BIGGEST_PATCH = 4 * 1024 * 1024, FILE_DEPTH = 3, GAME_DEPTH = 3,
	SURE = 8		/* so many bytes are not found somewhere by accident */
};

/* ---------- the patches folder */

enum { IS_JMP, IS_PF, IS_ETM, IS_XBTF };

typedef struct
{
	uint32_t title[TITLES];
	unzip_entry where;		/* at = 0 and size = 0: a loose file */
	uint16_t from;			/* which container */
	uint8_t is_pf, bad;		/* is_pf: IS_ */
	uint32_t disc;			/* the version its maker says it is for, 0 if they do not */
	char region[24];
	char name[PATCH_NAME], kind[24], author[PATCH_AUTHOR];
	uint32_t key;			/* of its file's name, for the note */
} patch_file;

static patch_file files[PATCH_FILES];
static char containers[CONTAINERS][PATH_SIZE];		/* a .zip, or a loose file */
static int file_count, container_count;

static const recomp *versions;		/* patches_with() */
static int version_count;
static const char *versions_folder;

static char *copy(char *to, int size, const char *from, int length)
{
	if (length < 0 || length > size - 1)
		length = size - 1;
	snprintf(to, size, "%.*s", length, from);
	for (length = (int)strlen(to); length && to[length - 1] == ' '; length--)
		to[length - 1] = 0;
	/* (what the letters here do not have, and a new line would end one in the note) */
	for (length = 0; to[length]; length++)
		if ((unsigned char)to[length] < ' ' || (unsigned char)to[length] > '~')
			to[length] = (unsigned char)to[length] == 0x92 ? '\'' : ' ';
	return to;
}

static int same_letters(const char *one, const char *two, int length)
{
	int i;

	for (i = 0; i < length; i++)
		if (!one[i] || (one[i] >= 'A' && one[i] <= 'Z' ? one[i] | 32 : one[i])
			!= (two[i] >= 'A' && two[i] <= 'Z' ? two[i] | 32 : two[i]))
			return 0;
	return 1;
}

static int ends_with(const char *name, const char *end)
{
	size_t length = strlen(name), size = strlen(end);

	return length > size && same_letters(name + length - size, end, (int)size);
}

static int is_xbe(const char *part, int length, const char *name)
{
	return length == (int)strlen(name) && same_letters(part, name, length);
}

static uint32_t key_of(const char *name)
{
	uint32_t key = 2166136261u;

	for (; *name; name++)
		key = (key ^ (uint8_t)*name) * 16777619u;
	return key;
}

static int digit(char one)
{
	return one >= '0' && one <= '9' ? one - '0' : one >= 'a' && one <= 'f' ? one - 'a' + 10
		: one >= 'A' && one <= 'F' ? one - 'A' + 10 : -1;
}

/* the numbers of eight digits in a line, between { } or not */
static int eights(const char *line, int length, int braces, uint32_t *to, int most)
{
	int i, run = 0, inside = 0, count = 0;
	uint32_t value = 0;

	for (i = 0; i <= length; i++)
	{
		if (i < length && digit(line[i]) >= 0)
		{
			value = value << 4 | (uint32_t)digit(line[i]);
			run++;
			continue;
		}
		if (run == 8 && inside == braces && count < most)
			to[count++] = value;
		run = 0;
		value = 0;
		if (i < length && line[i] == '{')
			inside = 1;
		else if (i < length && line[i] == '}')
			inside = 0;
	}
	return count;
}

/* the next line, without spaces around it. Goes on in *text, 0 at the end */
static char *next_line(char **text, int *length)
{
	char *line = *text, *end;

	if (!line || !*line)
		return 0;
	end = strchr(line, '\n');
	*text = end ? end + 1 : 0;
	if (!end)
		end = line + strlen(line);
	while (line < end && (*line == ' ' || *line == '\t' || *line == '\r'))
		line++;
	while (end > line && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r'))
		end--;
	*length = (int)(end - line);
	return line;
}

/* what is behind "word=" (or for a .pf "# word:"), 0 when it is another line */
static char *value_of(char *line, int *length, const char *word, char sign)
{
	int size = (int)strlen(word), at = 0;

	if (sign == ':')
	{
		if (*length < 2 || line[0] != '#')
			return 0;
		for (at = 1; at < *length && line[at] == ' '; at++)
			;
	}
	if (*length - at <= size || !same_letters(line + at, word, size))
		return 0;
	for (at += size; at < *length && line[at] == ' '; at++)
		;
	if (at == *length || line[at] != sign)
		return 0;
	for (at++; at < *length && line[at] == ' '; at++)
		;
	*length -= at;
	return line + at;
}

/* text is the start of the file */
static int read_head(patch_file *to, const char *name, char *text)
{
	const char *only = strrchr(name, '/'), *back = strrchr(name, '\\'), *from, *end;
	char *line, *value;
	int length, size, titles = 0, i, j;

	only = only ? only + 1 : name;
	if (back && back + 1 > only)
		only = back + 1;
	to->key = key_of(only);
	if (*(unsigned char *)text == 0xEF && strlen(text) > 3)
		text += 3;
	while ((line = next_line(&text, &length)))
	{
		if (to->is_pf ? length && line[0] != '#' : titles && !length)
			break;
		size = length;
		if ((value = value_of(line, &size, to->is_pf ? "titleid" : "version", to->is_pf ? ':' : '='))
			|| (to->is_pf && (value = value_of(line, &size, "title id", ':'))))
			titles = eights(value, size, 0, to->title, TITLES);
		size = length;
		if ((value = value_of(line, &size, to->is_pf ? "title" : "game-title", to->is_pf ? ':' : '=')))
			copy(to->name, sizeof(to->name), value, size);
		size = length;
		if ((value = value_of(line, &size, "author", to->is_pf ? ':' : '=')))
			copy(to->author, sizeof(to->author), value, size);
		size = length;
		if ((value = value_of(line, &size, "region", to->is_pf ? ':' : '=')))
			copy(to->region, sizeof(to->region), value, size);
		size = length;
		if (to->is_pf && (value = value_of(line, &size, "type", ':')))
			copy(to->kind, sizeof(to->kind), value, size);
	}
	/* (some say which version of a title it is for: 00000001 is not a title) */
	for (i = j = 0; i < TITLES; i++)
		if (!to->disc && !(to->title[i] >> 24))
			to->disc = to->title[i];
	for (i = 0; i < TITLES; i++)
		if (to->title[i] >> 24)
			to->title[j++] = to->title[i];
	titles = j;
	while (j < TITLES)
		to->title[j++] = 0;
	/* Game {720p} (NTSC) [Author].jmp */
	if (!to->is_pf && (from = strchr(only, '{')) && (end = strchr(from, '}')))
		copy(to->kind, sizeof(to->kind), from + 1, (int)(end - from - 1));
	if (!to->is_pf && !to->kind[0])
		strcpy(to->kind, "patch");
	if (ends_with(to->kind, " patch"))
		to->kind[strlen(to->kind) - 6] = 0;
	return titles && to->name[0];
}

static int wanted(const char *name)
{
	return (ends_with(name, ".jmp") || ends_with(name, ".pf") || ends_with(name, ".etm") || ends_with(name, ".xbtf")) && !strstr(name, "buggy patches");
}

static uint8_t kind_of(const char *name)
{
	return ends_with(name, ".pf") ? IS_PF : ends_with(name, ".etm") ? IS_ETM : ends_with(name, ".xbtf") ? IS_XBTF : IS_JMP;
}

/* a trainer has no lines to read: it needs all of it */
static uint8_t whole[TRAINER_MOST + 1];

static int read_trainer_head(patch_file *to, const char *name, uint32_t length)
{
	const char *only = strrchr(name, '/'), *back = strrchr(name, '\\');
	trainer one;
	int i;

	only = only ? only + 1 : name;
	if (back && back + 1 > only)
		only = back + 1;
	if (!trainer_read(&one, whole, length, to->is_pf == IS_XBTF))
		return 0;
	to->key = key_of(only);
	for (i = 0; i < TRAINER_IDS; i++)
		to->title[i] = one.title[i];
	copy(to->name, sizeof(to->name), one.name, -1);
	strcpy(to->kind, "trainer");
	return to->name[0] != 0;
}

typedef struct { file zip; progress_call progress; } loading;

static int fetched;		/* so many are from the zip Proteus got itself. That is loaded first */

/* the same one, in an older zip that was put there by hand */
static int again(const patch_file *one)
{
	int i;

	for (i = 0; i < fetched; i++)
		if (files[i].key == one->key)
			return 1;
	return 0;
}

static int from_zip(void *with, const char *name, const unzip_entry *entry)
{
	loading *work = with;
	patch_file *to = &files[file_count];
	char head[HEAD + 1];
	uint32_t length = entry->size < HEAD ? entry->size : HEAD;

	if (file_count == PATCH_FILES)
		return 0;
	if (!wanted(name) || !entry->size || entry->size > BIGGEST_PATCH)
		return 1;
	memset(to, 0, sizeof(*to));
	to->where = *entry;
	to->from = (uint16_t)container_count;
	to->is_pf = kind_of(name);
	if (to->is_pf >= IS_ETM)
	{
		if (entry->size <= TRAINER_MOST && unzip_read(work->zip, entry, whole, entry->size)
			&& read_trainer_head(to, name, entry->size) && !again(to))
			file_count++;
		return 1;
	}
	if (!unzip_read(work->zip, entry, (uint8_t *)head, length))
		return 1;
	head[length] = 0;
	if (read_head(to, name, head) && !again(to))
		file_count++;
	return !(file_count % 16 == 0 && work->progress && work->progress(-1, "reading the patches"));
}

static void loose(const char *path)
{
	patch_file *to = &files[file_count];
	char head[HEAD + 1];
	uint32_t length;
	file from = file_open(path);
	int good;

	if (!from)
		return;
	length = file_size(from);
	good = length && length <= BIGGEST_PATCH;
	length = length < HEAD ? length : HEAD;
	memset(to, 0, sizeof(*to));
	to->from = (uint16_t)container_count;
	to->is_pf = kind_of(path);
	if (to->is_pf >= IS_ETM)
	{
		length = file_size(from);
		good = length && length <= TRAINER_MOST && file_read(from, whole, length);
		file_close(from);
		if (good && read_trainer_head(to, path, length) && !again(to))
		{
			strcpy(containers[container_count++], path);
			file_count++;
		}
		return;
	}
	good = good && file_read(from, head, length);
	file_close(from);
	if (!good)
		return;
	head[length] = 0;
	if (read_head(to, path, head) && !again(to))
	{
		strcpy(containers[container_count++], path);
		file_count++;
	}
}

static void from_container(const char *path, progress_call progress)
{
	loading work = { file_open(path), progress };

	if (!work.zip)
		return;
	strcpy(containers[container_count], path);
	unzip_list(work.zip, from_zip, &work);
	file_close(work.zip);
	container_count++;
}

static void load(const char *folder, int depth, progress_call progress)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state = 0;

	while (container_count < CONTAINERS && file_count < PATCH_FILES
		&& folder_next(&state, folder, 1, name, sizeof(name)))
	{
		if (snprintf(path, sizeof(path), "%s%s%s", folder, SLASH, name) >= PATH_SIZE)
			continue;
		if (wanted(path))
			loose(path);
		else if (ends_with(name, ".zip") && !(fetched && !strcmp(path, containers[0])))
			from_container(path, progress);
	}
	folder_stop(&state);
	while (depth && folder_next(&state, folder, 0, name, sizeof(name)))
		if (snprintf(path, sizeof(path), "%s%s%s", folder, SLASH, name) < PATH_SIZE)
			load(path, depth - 1, progress);
	folder_stop(&state);
}

int patches_load(const char *folder, progress_call progress)
{
	char path[PATH_SIZE];

	file_count = container_count = fetched = 0;
	if (snprintf(path, sizeof(path), "%s%s" PATCHES_JAY_FILE, folder, SLASH) < PATH_SIZE)
		from_container(path, progress);
	fetched = file_count;
	load(folder, FILE_DEPTH, progress);
	return file_count;
}

int patches_load_more(const char *folder, progress_call progress)
{
	load(folder, FILE_DEPTH, progress);
	return file_count;
}

/* all of its text, to be freed */
static char *read_patch(const patch_file *one, uint32_t *length)
{
	file from = file_open(containers[one->from]);
	char *text = 0;
	int good = 0;

	if (!from)
		return 0;
	*length = one->where.size ? one->where.size : file_size(from);
	if (*length && *length <= BIGGEST_PATCH && (text = malloc(*length + 1)))
		good = one->where.size ? unzip_read(from, &one->where, (uint8_t *)text, *length)
			: file_read(from, text, *length);
	file_close(from);
	if (good)
		text[*length] = 0;
	else
	{
		free(text);
		text = 0;
	}
	return text;
}

/* ---------- the games */

static const patch_file *for_title(uint32_t title)
{
	int i, j;

	for (i = 0; title && i < file_count; i++)
		for (j = 0; j < TITLES; j++)
			if (files[i].title[j] == title)
				return &files[i];
	return 0;
}

/* what the player calls it: E:\\Games\\Whatever (Usa) is Whatever. The names in the
patches are not always the right ones */
static void name_of(char *to, const char *folder, const char *other)
{
	const char *name = folder, *at, *end;

	for (at = folder; *at; at++)
		if (*at == '\\' || *at == '/' || *at == ':')
			name = at + 1;
	/* E:\\TDATA\\4d530064\\$u is an update of a game */
	if (name[0] == '$')
	{
		snprintf(to, PATCH_NAME, "%.38s update", other);
		return;
	}
	end = strstr(name, " (");
	copy(to, PATCH_NAME, *name && end != name ? name : other, *name && end ? (int)(end - name) : -1);
	if (!to[0])
		copy(to, PATCH_NAME, other, -1);
}

static void see_note(patch_game *game)
{
	char path[PATH_SIZE];

	game->on = snprintf(path, sizeof(path), "%s%s" PATCHES_NOTE, game->folder, SLASH) < PATH_SIZE && file_exists(path);
}

static int add_game(patch_game *games, int found, int size, uint32_t title, const char *folder, const char *image_file)
{
	const patch_file *one = for_title(title);

	if (!one || found == size || strlen(folder) >= PATH_SIZE || strlen(image_file) >= sizeof(games->image))
		return found;
	games[found].title = title;
	name_of(games[found].name, folder, one->name);
	strcpy(games[found].folder, folder);
	strcpy(games[found].image, image_file);
	games[found].update = strstr(folder, SLASH "$") != 0;
	see_note(&games[found]);
	return found + 1;
}

/* is there a game in this folder? first: its image, "" if it has none */
static int game_in(const char *folder, char first[PATH_SIZE], uint32_t *title)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state = 0;

	first[0] = 0;
	*title = 0;
	while (!first[0] && folder_next(&state, folder, 1, name, sizeof(name)))
		if (image_name(name))
			strcpy(first, name);
	folder_stop(&state);
	if (snprintf(path, sizeof(path), "%s%sdefault.xbe", folder, SLASH) >= PATH_SIZE)
		return 0;
	/* (after a power cut the player's own one may have its other name) */
	if (!first[0] && !file_exists(path))
		recomp_mend(folder);
	if (!first[0] && !file_exists(path))
		return 0;
	/* the xbe that starts an image mostly knows its game. If not, the image does */
	*title = file_exists(path) ? recomp_title(folder, "") : 0;
	if (first[0] && !*title)
		*title = recomp_title(folder, first);
	return 1;
}

int patches_game(const char *folder, const char *name, patch_game *game)
{
	char first[PATH_SIZE];
	uint32_t title;

	memset(game, 0, sizeof(*game));
	if (!game_in(folder, first, &title) || !title || strlen(folder) >= PATH_SIZE || strlen(first) >= sizeof(game->image))
		return 0;
	game->title = title;
	copy(game->name, sizeof(game->name), name, -1);
	strcpy(game->folder, folder);
	strcpy(game->image, first);
	see_note(game);
	return 1;
}

static int find_games(const char *folder, int depth, patch_game *games, int found, int size, progress_call progress)
{
	char name[PATH_SIZE], path[PATH_SIZE], first[PATH_SIZE];
	void *state = 0;
	uint32_t title;

	/* (a drive is never a game itself: the default.xbe there is the dashboard) */
	if (game_in(folder, first, &title) && depth < GAME_DEPTH)
		return add_game(games, found, size, title, folder, first);
	if (!depth)
		return found;
	while (found < size && folder_next(&state, folder, 0, name, sizeof(name)))
	{
		/* (saves, and what games put down for a while. In TDATA are updates of games too) */
		if (!name[5] && (same_letters(name, "UDATA", 5) || same_letters(name, "CACHE", 5)))
			continue;
		if (progress && progress(-1, name))
			break;
		if (snprintf(path, sizeof(path), "%s%s%s", folder, SLASH, name) < PATH_SIZE)
			found = find_games(path, depth - 1, games, found, size, progress);
	}
	folder_stop(&state);
	return found;
}

int patches_find(const char *root, patch_game *games, int found, int size, progress_call progress)
{
	return find_games(root, GAME_DEPTH, games, found, size, progress);
}

static int by_name(const void *one, const void *two)
{
	const patch_game *a = one, *b = two;
	int i, x, y;

	for (i = 0; ; i++)
	{
		x = a->name[i] >= 'a' && a->name[i] <= 'z' ? a->name[i] & ~32 : a->name[i];
		y = b->name[i] >= 'a' && b->name[i] <= 'z' ? b->name[i] & ~32 : b->name[i];
		if (x != y)
			return x - y;
		if (!x)
			return strcmp(a->folder, b->folder);
	}
}

void patches_sort(patch_game *games, int found)
{
	char name[PATCH_NAME];
	int i, j;

	/* an update is called what its game is called */
	for (i = 0; i < found; i++)
		for (j = 0; games[i].update && j < found; j++)
			if (!games[j].update && games[j].title == games[i].title)
			{
				strcpy(name, games[j].name);
				snprintf(games[i].name, sizeof(games[i].name), "%.38s update", name);
				break;
			}
	qsort(games, found, sizeof(*games), by_name);
}

/* the list is good as long as the patches are for the same games */
static uint32_t titles_key(void)
{
	uint32_t key = (uint32_t)file_count * 2654435761u;
	int i, j;

	for (i = 0; i < file_count; i++)
		for (j = 0; j < TITLES; j++)
			key += files[i].title[j] * 2654435761u;
	return key;
}

int patches_remember(const patch_game *games, int found, const char *path)
{
	char line[PATH_SIZE + 100];
	file to = file_create(path);
	int i, good, length = snprintf(line, sizeof(line), "PPG2 %08X\n", (unsigned)titles_key());

	if (!to)
		return 0;
	good = file_write(to, line, length);
	for (i = 0; good && i < found; i++)
	{
		length = snprintf(line, sizeof(line), "%08X|%s|%s\n", (unsigned)games[i].title, games[i].folder, games[i].image);
		good = file_write(to, line, length);
	}
	return file_close(to) && good;
}

int patches_recall(patch_game *games, int size, const char *path)
{
	file from = file_open(path);
	char *text = 0, *at, *line, *folder, *image_file, head[20], where[PATH_SIZE];
	uint32_t length, title;
	int found = 0, good = 0, line_length;

	if (!from)
		return -1;
	length = file_size(from);
	if (length < 512 * 1024 && (text = malloc(length + 1)))
		good = file_read(from, text, length);
	file_close(from);
	snprintf(head, sizeof(head), "PPG2 %08X", (unsigned)titles_key());
	if (good)
		text[length] = 0;
	at = text;
	if (!good || !(line = next_line(&at, &line_length)) || line_length != 13 || memcmp(line, head, 13))
	{
		free(text);
		return -1;
	}
	while ((line = next_line(&at, &line_length)))
	{
		line[line_length] = 0;
		folder = strchr(line, '|');
		image_file = folder ? strchr(folder + 1, '|') : 0;
		if (!image_file || eights(line, 8, 0, &title, 1) != 1 || image_file - folder > PATH_SIZE)
			continue;
		*image_file = 0;
		/* gone, or put somewhere else */
		where[0] = 0;
		if (snprintf(where, sizeof(where), "%s%s%s", folder + 1, SLASH, image_file[1] ? image_file + 1 : "default.xbe")
			< PATH_SIZE && file_exists(where))
			found = add_game(games, found, size, title, folder + 1, image_file + 1);
	}
	free(text);
	return found;
}

/* ---------- what is in a patch */

enum { SEARCH, OFFSET, APPEND, MEDIA, REGION, TRAINER, CHEAT };

typedef struct
{
	int what, off;			/* off: its maker left it off */
	uint32_t at, length, count;
	const uint8_t *find, *put;
	const char *label;
	int label_length;
	uint32_t where;		/* which of the names it is for, a bit each. 0: what the notes say */
} record;

enum { NAMES = 24, EVERY = 1 << NAMES };

typedef struct
{
	char *text;
	record *all;
	int count, room, crcs, bad;
	int elsewhere, more, memory;	/* what its notes say: for another xbe, needs other files too, 128 MB */
	char link[PATCH_LINK];
	char name[NAMES][44];		/* the xbes it talks about, name 0 is always default.xbe */
	int names, aside;			/* aside: what it makes has to be put next to the game with another name, or
								2: it is for another xbe and does not say which */
	uint32_t where;				/* the ones it is for, for records that do not say it themselves */
	uint32_t crc[CRCS];
	char about[PATCH_ABOUT];
	trainer cheats;				/* for the TRAINER record */
} patch;

static record *add_record(patch *to, int what)
{
	record *more;

	if (to->count == to->room)
	{
		more = realloc(to->all, (to->room + 64) * sizeof(*more));
		if (!more)
		{
			to->bad = 1;
			return 0;
		}
		to->all = more;
		to->room += 64;
	}
	more = &to->all[to->count++];
	memset(more, 0, sizeof(*more));
	more->what = what;
	more->count = 1;
	return more;
}

/* digits to bytes, in their own place. How many, 0 when it is something else */
static uint32_t bytes_of(char *from, int length)
{
	uint8_t *to = (uint8_t *)from;
	uint32_t count = 0;
	int i, high = -1, value;

	for (i = 0; i < length; i++)
	{
		if (from[i] == ' ' || from[i] == '\t')
			continue;
		if ((value = digit(from[i])) < 0)
			return 0;
		if (high < 0)
			high = value;
		else
		{
			to[count++] = (uint8_t)(high << 4 | value);
			high = -1;
		}
	}
	return high < 0 ? count : 0;
}

static int read_number(const char *from, int length, int base, uint32_t *to)
{
	uint32_t value = 0;
	int i, one;

	if (base == 16 && length > 2 && from[0] == '0' && (from[1] | 32) == 'x')
		from += 2, length -= 2;
	if (length < 1 || length > 9)
		return 0;
	for (i = 0; i < length; i++)
	{
		one = digit(from[i]);
		if (one < 0 || one >= base || value > 0x0FFFFFFF)
			return 0;
		value = value * base + one;
	}
	*to = value;
	return 1;
}

/* the notes are for people, and some have html in them. What they say about files
matters: a game can have more xbes than default.xbe, and that is the one patched here */
static int link_letter(char one) { return one > ' ' && !strchr("<>\"'", one); }

/* the first file there that can be fetched: an https page or a video cannot */
static void read_link(patch *to, const char *from, int length)
{
	int i, size;

	for (i = 0; i + 8 < length; i++)
	{
		if (!same_letters(from + i, "http://", 7) && !same_letters(from + i, "https://", 8))
			continue;
		for (size = 0; i + size < length && link_letter(from[i + size]); size++)
			;
		while (size && (from[i + size - 1] == '.' || from[i + size - 1] == ','))
			size--;
		if (size < PATCH_LINK)
		{
			copy(to->link, sizeof(to->link), from + i, size);
			if (ends_with(to->link, ".ini") || ends_with(to->link, ".cfg") || ends_with(to->link, ".zip"))
				return;
		}
		to->link[0] = 0;
		i += size;
	}
}

/* the bit of a name, 0 if there are too many */
static uint32_t bit_of(patch *to, const char *name, int length)
{
	int i;

	if (!to->names)
		strcpy(to->name[to->names++], "default.xbe");
	for (i = 0; i < to->names; i++)
		if (is_xbe(name, length, to->name[i]))
			return 1u << i;
	if (length >= (int)sizeof(to->name[0]) || i == NAMES)
	{
		to->bad = 1;
		return 0;
	}
	copy(to->name[to->names++], sizeof(to->name[0]), name, length);
	return 1u << i;
}

/* which xbes a line for people is about: Bond.xbe - 60 fps, [Apply only to "sc3.xbe"],
"PD1.xbe", not "default.xbe". Each is written another way */
static uint32_t names_in(patch *to, const char *text, int length)
{
	uint32_t found = 0;
	int at, from, end, i;

	for (at = 0; at + 4 <= length; at++)
	{
		if (!same_letters(text + at, ".xbe", 4))
			continue;
		end = at + 4;
		if (end < length && link_letter(text[end]) && !strchr(".,;:)]|-", text[end]))
			continue;
		for (from = at; from && link_letter(text[from - 1]) && !strchr("[]|,/\\:=", text[from - 1]); from--)
			;
		/* ((this.xbe) but TopSpin(Game).xbe) */
		if (from < at && text[from] == '(' && !memchr(text + from, ')', at - from))
			from++;
		/* every .xbe file */
		if (from == at)
		{
			if (at >= 4 && same_letters(text + at - 4, "all ", 4))
				found |= EVERY;
			continue;
		}
		for (i = from; i && (text[i - 1] == ' ' || text[i - 1] == '"' || text[i - 1] == '\'' || text[i - 1] == '('); i--)
			;
		i = i >= 3 && same_letters(text + i - 3, "not", 3) && (i == 3 || !link_letter(text[i - 4]) || text[i - 4] == '(');
		if (!i)
			found |= bit_of(to, text + from, end - from);
	}
	return found;
}

static void read_notes(patch *to, const char *from, int length)
{
	char plain[1024], small[1024];
	int i, size = 0, count = 0, tag = 0, ours;
	uint32_t others;
	const char *name;

	for (i = 0; i < length && size < (int)sizeof(plain) - 1; i++)
	{
		char one = from[i];

		tag = tag || (one == '<' && i + 1 < length && (from[i + 1] == '/' || (from[i + 1] | 32) == 'b' || (from[i + 1] | 32) == 'h'));
		if (tag)
		{
			tag = one != '>';
			one = ' ';
		}
		if (one != ' ' || (size && plain[size - 1] != ' '))
			plain[size++] = one;
	}
	plain[size] = 0;
	copy(to->about, sizeof(to->about), plain, size);
	for (i = 0; i < size; i++)
		if (plain[i] != '"')
			small[count++] = plain[i] >= 'A' && plain[i] <= 'Z' ? plain[i] | 32 : plain[i];
	small[count] = 0;
	to->aside = (name = strstr(small, "should be named ")) && strncmp(name + 16, "default.xbe", 11);
	ours = strstr(small, "default.xbe") != 0;
	others = names_in(to, plain, size) & ~1u & (EVERY - 1);
	to->elsewhere = strstr(small, "not default.xbe") || strstr(small, "not patch default.xbe") || (others && !ours);
	/* the first one it names, or all of them */
	if (strstr(small, "to both default.xbe") || strstr(small, "all of the following xbe"))
		to->where = others | 1;
	else if (to->elsewhere)
		to->where = others & (0 - others);
	read_link(to, from, length);
	to->more = strstr(small, "should be named ") || strstr(small, "download") || strstr(small, "config file");
	to->memory = strstr(small, "128") != 0;
}

static void read_jmp(patch *to, char *text)
{
	char *line, *label = "", *value, *sign, *mark;
	int length, label_length = 0, heads = 0, off = 0, size;
	uint32_t where = 0;
	record *one;

	while (!to->bad && (line = next_line(&text, &length)))
	{
		if (!length)
			continue;
		if (heads < 6)
		{
			if (line[0] == '#')
				continue;
			heads++;
			size = length;
			if ((value = value_of(line, &size, "version", '=')))
				to->crcs = eights(value, size, 1, to->crc, CRCS);
			size = length;
			if ((value = value_of(line, &size, "notes", '=')))
				read_notes(to, value, size);
			continue;
		}
		if (line[0] == '#')
		{
			for (label = line + 1, label_length = length - 1; label_length && *label == ' '; label++)
				label_length--;
			where = names_in(to, label, label_length);
			off = 0;
			for (mark = label; mark + 3 <= label + label_length; mark++)
				if (!memcmp(mark, "[-]", 3))
				{
					off = 1;
					if (mark == label)
						for (label += 3, label_length -= 3; label_length && *label == ' '; label++)
							label_length--;
					else
						label_length = (int)(mark - label);
					break;
				}
			/* (off so that people do one xbe at a time. Here they all go in at once) */
			if (where & ~1u)
				off = 0;
			continue;
		}
		sign = memchr(line, ':', length);
		if (!(one = add_record(to, sign ? OFFSET : SEARCH)))
			return;
		one->off = off;
		one->label = label;
		one->label_length = label_length;
		one->where = where;
		if (sign)
		{
			if (sign - line == 6 && same_letters(line, "APPEND", 6))
				one->what = APPEND;
			else if (!read_number(line, (int)(sign - line), 16, &one->at))
				to->bad = 1;
			one->put = (uint8_t *)sign + 1;
			one->length = bytes_of(sign + 1, length - (int)(sign - line) - 1);
		}
		else
		{
			one->find = (uint8_t *)line;
			one->length = bytes_of(line, length);
			do
				line = next_line(&text, &length);
			while (line && !length);
			if (!line || bytes_of(line, length) != one->length)
				to->bad = 1;
			one->put = (uint8_t *)line;
		}
		if (!one->length)
			to->bad = 1;
	}
}

/* These work on files. Here everything is for the one xbe the game gets: a copy
of default.xbe that is patched is that one, and nothing else in the game's folder
is touched. One that has to rename the game's files is not for here */
static void read_pf(patch *to, char *text)
{
	char *line, *part[64], *value, *end, target[44] = "", made[44] = "";
	int length, size[64], parts, i, size_of, count;
	uint32_t number;
	record *one;

	while (!to->bad && (line = next_line(&text, &length)))
	{
		size_of = length;
		if ((value = value_of(line, &size_of, "info", ':')))
			read_notes(to, value, size_of);
		if (!length || line[0] == '#')
			continue;
		for (parts = 0, end = line + length; parts < 64 && line <= end; parts++)
		{
			part[parts] = line;
			value = memchr(line, '|', end - line);
			size[parts] = (int)((value ? value : end) - line);
			line = (value ? value : end) + 1;
		}
		if (line <= end || parts < 2 || size[0] != 2)
		{
			to->bad = 1;
			return;
		}
		if (same_letters(part[0], "CP", 2))
		{
			if (parts != 3 || !is_xbe(part[1], size[1], "default.xbe") || made[0] || size[2] >= (int)sizeof(made))
				to->bad = 1;
			else
				copy(made, sizeof(made), part[2], size[2]);
			continue;
		}
		if (same_letters(part[0], "RM", 2))
		{
			/* (updates of the dashboard: they do no harm where they are) */
			for (i = 1; i < parts; i++)
				if (!is_xbe(part[i], size[i], "dashupdate.xbe") && !is_xbe(part[i], size[i], "update.xbe"))
					to->bad = 1;
			continue;
		}
		if (size[1] >= (int)sizeof(target) || (target[0] && !is_xbe(part[1], size[1], target)))
		{
			to->bad = 1;
			return;
		}
		copy(target, sizeof(target), part[1], size[1]);
		if (same_letters(part[0], "HR", 2) && parts >= 5 && (parts - 2) % 3 == 0)
			for (i = 2; i < parts && !to->bad; i += 3)
			{
				if (!(one = add_record(to, SEARCH)))
					return;
				one->find = (uint8_t *)part[i + 1];
				one->put = (uint8_t *)part[i + 2];
				one->length = bytes_of(part[i + 1], size[i + 1]);
				count = read_number(part[i], size[i], 10, &one->count);
				/* (longer or shorter moves everything behind it) */
				if (!count || !one->count || !one->length || bytes_of(part[i + 2], size[i + 2]) != one->length)
					to->bad = 1;
			}
		else if (same_letters(part[0], "OF", 2) && parts >= 4 && parts % 2 == 0)
			for (i = 2; i < parts && !to->bad; i += 2)
			{
				if (!(one = add_record(to, OFFSET)))
					return;
				one->put = (uint8_t *)part[i + 1];
				one->length = bytes_of(part[i + 1], size[i + 1]);
				if (!one->length || !read_number(part[i], size[i], 10, &one->at))
					to->bad = 1;
			}
		else if ((same_letters(part[0], "SM", 2) || same_letters(part[0], "SR", 2)) && parts >= 3
			&& size[2] == 8 && eights(part[2], 8, 0, &number, 1) == 1)
		{
			if (!(one = add_record(to, same_letters(part[0], "SM", 2) ? MEDIA : REGION)))
				return;
			one->at = number;
			one->length = 4;
		}
		else
			to->bad = 1;
	}
	if (target[0] && !is_xbe(target, (int)strlen(target), "default.xbe")
		&& !is_xbe(target, (int)strlen(target), made))
		to->bad = 1;
}

static void patch_free(patch *one)
{
	free(one->text);
	free(one->all);
	memset(one, 0, sizeof(*one));
}

/* the trainer itself, and its cheats: off till somebody wants them. One with a single cheat is that cheat */
static void read_trainer(patch *to, uint32_t length, int kind)
{
	record *one;
	int i;

	if (length > TRAINER_MOST || !trainer_read(&to->cheats, (uint8_t *)to->text, length, kind == IS_XBTF) || !add_record(to, TRAINER))
	{
		to->bad = 1;
		return;
	}
	for (i = 0; i < to->cheats.cheats; i++)
	{
		if (!(one = add_record(to, CHEAT)))
			return;
		one->at = i;
		one->off = to->cheats.cheats > 1;
		one->label = to->cheats.cheat[i];
		one->label_length = (int)strlen(one->label);
	}
	copy(to->about, sizeof(to->about), to->cheats.cheats > 1 ? to->cheats.by : to->cheats.cheat[0], -1);
}

/* text is its own from now on */
static int patch_take(patch *to, char *text, uint32_t length, int is_pf)
{
	int i;

	memset(to, 0, sizeof(*to));
	if (!(to->text = text))
		return 0;
	if (is_pf >= IS_ETM)
		read_trainer(to, length, is_pf);
	else if (is_pf)
		read_pf(to, to->text);
	else
		read_jmp(to, (uint8_t)to->text[0] == 0xEF && length > 3 ? to->text + 3 : to->text);
	bit_of(to, "default.xbe", 11);
	for (i = 0; i < to->count; i++)
	{
		record *one = &to->all[i];

		/* (not for default.xbe, and it does not say for which) */
		if (!one->where && !to->where && to->elsewhere)
			to->aside = 2;
		one->where = one->where & EVERY ? (1u << to->names) - 1 : one->where ? one->where : to->where ? to->where : 1;
	}
	if (!to->bad && to->count)
		return 1;
	patch_free(to);
	return 0;
}

static int patch_read(patch *to, const patch_file *from)
{
	uint32_t length = 0;
	char *text = read_patch(from, &length);

	return patch_take(to, text, length, from->is_pf);
}

/* ---------- putting them in, in memory */

/* what was there before, so that it can be taken out again */
typedef struct { uint32_t at, length; int owner; uint8_t *old; } step;

typedef struct
{
	uint8_t *data;
	uint32_t size, room;
	step *steps;
	int count, most;
	int clash;		/* the owner it got in the way of, -1 none */
	int base;		/* 1 + the owner that is a recomp, 0 none */
} body;

static int change(body *xbe, uint32_t at, const uint8_t *put, uint32_t length, int owner)
{
	step *more;
	int i;

	for (i = 0; i < xbe->count; i++)
		if (xbe->steps[i].owner != owner && at < xbe->steps[i].at + xbe->steps[i].length
			&& xbe->steps[i].at < at + length && memcmp(xbe->data + at, put, length))
		{
			xbe->clash = xbe->steps[i].owner;
			return 0;
		}
	if (xbe->count == xbe->most)
	{
		if (!(more = realloc(xbe->steps, (xbe->most + 128) * sizeof(*more))))
			return 0;
		xbe->steps = more;
		xbe->most += 128;
	}
	more = &xbe->steps[xbe->count];
	if (!(more->old = malloc(length)))
		return 0;
	memcpy(more->old, xbe->data + at, length);
	memcpy(xbe->data + at, put, length);
	more->at = at;
	more->length = length;
	more->owner = owner;
	xbe->count++;
	return 1;
}

static void take_out(body *xbe, int count, uint32_t size)
{
	while (xbe->count > count)
	{
		step *last = &xbe->steps[--xbe->count];

		memcpy(xbe->data + last->at, last->old, last->length);
		free(last->old);
	}
	xbe->size = size;
}

/* the place of the next one from there on, size when there is none. Skips as
far as the last byte allows */
static uint32_t search(const body *xbe, uint32_t from, const uint8_t *find, uint32_t length)
{
	uint32_t skip[256], i;
	const uint8_t *at, *end;
	uint8_t last = find[length - 1];

	if (length > xbe->size || from > xbe->size - length)
		return xbe->size;
	if (length == 1)
	{
		at = memchr(xbe->data + from, last, xbe->size - from);
		return at ? (uint32_t)(at - xbe->data) : xbe->size;
	}
	for (i = 0; i < 256; i++)
		skip[i] = length;
	for (i = 0; i < length - 1; i++)
		skip[find[i]] = length - 1 - i;
	end = xbe->data + xbe->size;
	for (at = xbe->data + from + length - 1; at < end; at += skip[*at])
		if (*at == last && !memcmp(at - (length - 1), find, length - 1))
			return (uint32_t)(at - (length - 1) - xbe->data);
	return xbe->size;
}

static uint32_t number(const uint8_t *at)
{
	return at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

enum { FITS, FITS_PARTLY, FITS_NOT, NOBODY_KNOWS };

/* wanted: which of the parts that are off are on: the labels. One that says how
it fits; what it changed stays in */
typedef struct { const char *label[PATCH_ROWS]; int count; } extras;

static int is_on(const record *one, const extras *also)
{
	char label[PATCH_NAME];
	int i;

	if (!one->off)
		return 1;
	copy(label, sizeof(label), one->label, one->label_length);
	for (i = 0; also && i < also->count; i++)
		if (!strcmp(label, also->label[i]))
			return 1;
	return 0;
}

/* the last ones to go in, so what is there is right already: it may go over it */
static int put_over(void *with, uint32_t at, const uint8_t *data, uint32_t length)
{
	body *xbe = with;
	step *steps = xbe->steps;
	int count = xbe->count, good;

	xbe->count = 0, xbe->steps = 0;
	if (count == xbe->most)
	{
		step *more = realloc(steps, (xbe->most + 128) * sizeof(*more));

		if (!more)
		{
			xbe->count = count, xbe->steps = steps;
			return 0;
		}
		steps = more;
		xbe->most += 128;
	}
	/* (change looks at nothing when there are no steps) */
	xbe->steps = steps + count;
	xbe->most -= count;
	good = change(xbe, at, data, length, PATCH_ROWS);
	xbe->most += count;
	xbe->steps = steps;
	xbe->count = count + good;
	return good;
}

/* how much of a patch was found, in all of the xbes it is for */
typedef struct { int found, missing, already; } tally;

/* FITS or why not. which: of the names of the patch, this is that xbe. version: it is
sure that this is the very xbe the patch was made for */
static int put_in(body *xbe, const patch *from, int which, int version, const extras *also, int owner, tally *all)
{
	uint32_t at, next, hits, field, certificate, longest = 0;
	int i, loose_ones = 0;
	uint8_t four[4];

	xbe->clash = -1;
	for (i = 0; !version && i < from->count; i++)
	{
		if (!(from->all[i].where >> which & 1))
			continue;
		if (from->all[i].what == OFFSET || from->all[i].what == APPEND)
			loose_ones = 1;
		if (from->all[i].what == SEARCH && from->all[i].length > longest)
			longest = from->all[i].length;
	}
	/* bytes at a fixed place: only when it is certain that this is that xbe */
	if (loose_ones)
		return from->crcs ? FITS_NOT : NOBODY_KNOWS;
	for (i = 0; i < from->count; i++)
	{
		const record *one = &from->all[i];

		if (!(one->where >> which & 1) || !is_on(one, also))
			continue;
		switch (one->what)
		{
		case APPEND:
			/* (it counts on where the end of the game's own is) */
			if (xbe->base && xbe->base != owner + 1)
			{
				xbe->clash = xbe->base - 1;
				return FITS_NOT;
			}
			if (one->length > xbe->room - xbe->size)
				return FITS_NOT;
			memcpy(xbe->data + xbe->size, one->put, one->length);
			xbe->size += one->length;
			break;
		case OFFSET:
			if (one->at > xbe->size || one->length > xbe->size - one->at)
				return FITS_NOT;
			if (!change(xbe, one->at, one->put, one->length, owner))
				return FITS_NOT;
			break;
		case TRAINER:
		{
			uint8_t on[TRAINER_CHEATS] = { 0 };
			int k;

			for (k = i + 1; k < from->count; k++)
				if (from->all[k].what == CHEAT)
					on[from->all[k].at] = (uint8_t)is_on(&from->all[k], also);
			if (!trainer_put(&from->cheats, on, xbe->data, &xbe->size, xbe->room, put_over, xbe))
				return FITS_NOT;
			break;
		}
		case CHEAT:
			break;
		case MEDIA:
		case REGION:
			certificate = number(xbe->data + 0x118) - number(xbe->data + 0x104);
			field = certificate + (one->what == MEDIA ? 0x9C : 0xA0);
			if (certificate > 0x10000 || field + 4 > xbe->size)
				return FITS_NOT;
			four[0] = (uint8_t)one->at, four[1] = (uint8_t)(one->at >> 8);
			four[2] = (uint8_t)(one->at >> 16), four[3] = (uint8_t)(one->at >> 24);
			if (!change(xbe, field, four, 4, xbe->base ? xbe->base - 1 : owner))
				return FITS_NOT;
			break;
		default:
			at = 0;
			for (hits = 0; hits < one->count; hits++)
			{
				next = search(xbe, at, one->find, one->length);
				if (next == xbe->size)
					break;
				/* a few bytes can be anywhere: then there has to be only one such place */
				if (!version && longest < SURE && search(xbe, next + 1, one->find, one->length) != xbe->size)
					return NOBODY_KNOWS;
				if (!change(xbe, next, one->put, one->length, owner))
					return FITS_NOT;
				at = next + one->length;
			}
			if (hits)
				all->found++;
			/* (what it puts there is there: some copies of a game have a piece of it in them) */
			else if (one->length >= SURE && search(xbe, 0, one->put, one->length) != xbe->size)
				all->already++;
			else
				all->missing++;
			break;
		}
	}
	return FITS;
}

/* (some have a part for each version of the game. But a scrap of it is not that patch) */
static int how_it_fits(const tally *all)
{
	return !all->missing ? all->already && !all->found ? FITS_NOT : FITS : all->found > all->missing ? FITS_PARTLY : FITS_NOT;
}

/* ---------- one game */

static uint32_t crc_of(const uint8_t *data, uint32_t length)
{
	static uint32_t table[256];
	uint32_t crc = 0xFFFFFFFF, i, j;

	for (i = 0; !table[1] || (i && i < 256); i++)
		for (table[i] = i, j = 0; j < 8; j++)
			table[i] = table[i] >> 1 ^ (table[i] & 1 ? 0xEDB88320 : 0);
	for (i = 0; i < length; i++)
		crc = table[(crc ^ data[i]) & 255] ^ crc >> 8;
	return ~crc;
}

uint32_t patches_crc(const uint8_t *data, uint32_t length) { return crc_of(data, length); }

static int note_path(const patch_sheet *sheet, char *path)
{
	return snprintf(path, PATH_SIZE, "%s%s" PATCHES_NOTE, sheet->install.folder, SLASH) < PATH_SIZE;
}

static uint32_t row_key(const patch_row *row) { return row->base ? key_of(versions[row->base - 1].play) : files[row->file].key; }

/* the switch of the recomp that is on, 0 for none */
static const patch_row *base_on(const patch_sheet *sheet)
{
	int i;

	for (i = 0; i < sheet->rows; i++)
		if (sheet->row[i].base && sheet->row[i].on)
			return &sheet->row[i];
	return 0;
}

static uint32_t base_key(const recomp_patch *patch) { return number(patch->result_hash) | 1; }

/* which of its patches is for this game: from recomp_check, when the sheet was opened */
static const recomp_patch *base_patch(const patch_sheet *sheet)
{
	const patch_row *row = base_on(sheet);

	return row ? &versions[row->base - 1].patch[row->file] : 0;
}

/* turns the switches the note names on, and says what the xbe of then was */
static int read_note(patch_sheet *sheet, uint32_t *files_then, uint32_t *base_then)
{
	char path[PATH_SIZE], text[4096], *at = text, *line, *bar;
	uint32_t size, key, hash[8], then[2] = { 0, 0 };
	file note;
	int length, i, good, all = 1, found;

	if (!note_path(sheet, path) || !(note = file_open(path)))
		return 0;
	size = file_size(note);
	good = size < sizeof(text) && file_read(note, text, size);
	file_close(note);
	if (!good)
		return 0;
	text[size] = 0;
	/* size, and the hash as eight numbers */
	line = next_line(&at, &length);
	if (!line || length < 80 || eights(line, length, 0, &size, 1) != 1
		|| eights(line + 9, length - 9, 0, hash, 8) != 8)
		return 0;
	sheet->plain = !size;
	sheet->custom.patch[0].result_size = size;
	eights(line + 80, length - 80, 0, then, 2);
	*files_then = then[0];
	*base_then = then[1];
	for (i = 0; i < 32; i++)
		sheet->custom.patch[0].result_hash[i] = (uint8_t)(hash[i / 4] >> (24 - i % 4 * 8));
	while ((line = next_line(&at, &length)) && length)
	{
		line[length] = 0;
		if (!memcmp(line, "xbe ", 4))
			continue;
		if (!(bar = strchr(line, '|')) || eights(line, 8, 0, &key, 1) != 1)
			break;
		for (i = found = 0; i < sheet->fit; i++)
			if (row_key(&sheet->row[i]) == key && (bar[1] ? sheet->row[i].parent >= 0
				&& !strcmp(sheet->row[i].label, bar + 1) : sheet->row[i].parent < 0))
				sheet->row[i].on = found = 1;
		all = all && found;
	}
	return all;
}

/* one of the xbes the patches are for: its number, -1 if there are too many */
static int add_xbe(patch_sheet *sheet, const char *name)
{
	int i, length = (int)strlen(name);

	for (i = 0; i < sheet->xbes; i++)
		if (is_xbe(name, length, sheet->xbe[i].name))
			return i;
	/* (there has to be a place for -original in it too) */
	if (i == PATCH_XBES || length < 5 || length > 42 - 9 || strpbrk(name, "/\\:") || !ends_with(name, ".xbe"))
		return -1;
	memset(&sheet->xbe[i], 0, sizeof(sheet->xbe[i]));
	strcpy(sheet->xbe[i].name, name);
	return sheet->xbes++;
}

/* which other xbes were patched, from the note */
static void read_note_xbes(patch_sheet *sheet)
{
	char path[PATH_SIZE], text[4096], *at = text, *line;
	uint32_t size, crc;
	file note;
	int length, i, good;

	if (!note_path(sheet, path) || !(note = file_open(path)))
		return;
	size = file_size(note);
	good = size < sizeof(text) && file_read(note, text, size);
	file_close(note);
	text[good ? size : 0] = 0;
	while ((line = next_line(&at, &length)) && length)
	{
		line[length] = 0;
		if (length > 13 && !memcmp(line, "xbe ", 4) && eights(line + 4, 8, 0, &crc, 1) == 1
			&& (i = add_xbe(sheet, line + 13)) > 0)
			sheet->xbe[i].made = crc;
	}
}

static int write_note(const patch_sheet *sheet, uint32_t files_now)
{
	char path[PATH_SIZE], text[4096];
	const recomp_patch *made = &sheet->custom.patch[0];
	int i, length, good;
	file note;

	length = snprintf(text, sizeof(text), "%08X", (unsigned)made->result_size);
	for (i = 0; i < 32; i++)
		length += snprintf(text + length, sizeof(text) - length, "%s%02X", i % 4 ? "" : " ", made->result_hash[i]);
	length += snprintf(text + length, sizeof(text) - length, " %08X", (unsigned)files_now);
	if (base_patch(sheet))
		length += snprintf(text + length, sizeof(text) - length, " %08X", (unsigned)base_key(base_patch(sheet)));
	length += snprintf(text + length, sizeof(text) - length, "\n");
	for (i = 1; i < sheet->xbes; i++)
		if (sheet->xbe[i].made)
			length += snprintf(text + length, sizeof(text) - length, "xbe %08X %s\n", (unsigned)sheet->xbe[i].made, sheet->xbe[i].name);
	for (i = 0; i < sheet->rows && length < (int)sizeof(text); i++)
		if (sheet->row[i].on && (sheet->row[i].parent < 0 || sheet->row[sheet->row[i].parent].on))
			length += snprintf(text + length, sizeof(text) - length, "%08X|%s\n",
				(unsigned)row_key(&sheet->row[i]), sheet->row[i].parent < 0 ? "" : sheet->row[i].label);
	if (length < (int)sizeof(text))
		length += snprintf(text + length, sizeof(text) - length,
			"\nwhich patches Proteus has put in this game. It can take them out again.\n");
	if (length >= (int)sizeof(text) || !note_path(sheet, path) || !(note = file_create(path)))
		return 0;
	good = file_write(note, text, length);
	return file_close(note) && good;
}

/* says which files there are and roughly what is in them, 0 for none */
static uint32_t files_key(const char *path, int depth)
{
	char *name = malloc(PATH_SIZE), *inside = malloc(PATH_SIZE);
	uint8_t head[256];
	uint32_t key = 0, size, i, one;
	void *state = 0;
	file from;
	int kind;

	for (kind = 0; name && inside && depth && kind < 2; kind++)
		while (folder_next(&state, path, kind, name, PATH_SIZE))
		{
			if (snprintf(inside, PATH_SIZE, "%s%s%s", path, SLASH, name) >= PATH_SIZE)
				continue;
			one = key_of(name);
			if (!kind)
				one = one * 31 + files_key(inside, depth - 1);
			else if ((from = file_open(inside)))
			{
				size = file_size(from);
				one = one * 31 + size;
				size = size < sizeof(head) ? size : sizeof(head);
				if (file_read(from, head, size))
					for (i = 0; i < size; i++)
						one = (one ^ head[i]) * 16777619u;
				file_close(from);
			}
			/* (in whatever order they come) */
			key += (one ^ one >> 15) * 2654435761u | 1;
		}
	free(name);
	free(inside);
	return key;
}

/* the files that go in an image: path, or 0 if there are none */
static const char *extra_files(const patch_sheet *sheet, char *path, uint32_t *key)
{
	*key = 0;
	if (!sheet->install.image[0]
		|| snprintf(path, PATH_SIZE, "%s%s" PATCH_FILES_FOLDER, sheet->install.folder, SLASH) >= PATH_SIZE)
		return 0;
	*key = files_key(path, 8);
	return *key ? path : 0;
}

/* bond.xbe -> bond-original.xbe, and the paths of both */
static int second_paths(const patch_sheet *sheet, int which, char *path, char *original)
{
	const char *name = sheet->xbe[which].name;

	return snprintf(path, PATH_SIZE, "%s%s%s", sheet->install.folder, SLASH, name) < PATH_SIZE
		&& snprintf(original, PATH_SIZE, "%s%s%.*s-original.xbe", sheet->install.folder, SLASH, (int)strlen(name) - 4, name) < PATH_SIZE;
}

/* the player's own one of these xbes, with room behind it */
static int open_body(body *xbe, patch_sheet *sheet, int which, uint32_t more, progress_call progress)
{
	const patch_xbe *one = &sheet->xbe[which];
	char name[64];

	memset(xbe, 0, sizeof(*xbe));
	snprintf(name, sizeof(name), one->put ? "%.*s-original.xbe" : "%.*s.xbe", (int)strlen(one->name) - 4, one->name);
	return recomp_own(&sheet->install, which ? name : 0, more, &xbe->data, &xbe->size, &xbe->room, progress);
}

static void close_body(body *xbe)
{
	take_out(xbe, 0, 0);
	free(xbe->steps);
	free(xbe->data);
}

/* Is the one with its name in the folder the patched one? The note says what that was: when
somebody has copied another over it, that is theirs. And after a power cut halfway
the player's own one comes back */
static int look_for_original(patch_sheet *sheet, int which, progress_call progress)
{
	char path[PATH_SIZE], original[PATH_SIZE];
	body xbe;

	if (!which || sheet->install.image[0] || !second_paths(sheet, which, path, original) || !file_exists(original))
		return RECOMP_OK;
	if (!file_exists(path))
		return file_move(original, path) ? RECOMP_OK : RECOMP_CANT_WRITE;
	if (!sheet->xbe[which].made || open_body(&xbe, sheet, which, 0, progress))
		return RECOMP_OK;
	sheet->xbe[which].put = crc_of(xbe.data, xbe.size) == sheet->xbe[which].made;
	close_body(&xbe);
	return RECOMP_OK;
}

/* in a normal folder: the player's own ones get their names back */
static int put_back_seconds(patch_sheet *sheet)
{
	char path[PATH_SIZE], original[PATH_SIZE];
	int i, good = 1;

	for (i = 1; i < sheet->xbes; i++)
		if (sheet->xbe[i].put)
		{
			if (second_paths(sheet, i, path, original) && file_move(original, path))
				sheet->xbe[i].put = 0;
			else
				good = 0;
		}
	return good;
}

/* the patched ones wait here until all of them are good */
#define WAITING "proteus-xbes"

static int waiting_path(const patch_sheet *sheet, const char *name, char *path)
{
	return snprintf(path, PATH_SIZE, "%s%s" WAITING "%s%s", sheet->install.folder, SLASH, name[0] ? SLASH : "", name) < PATH_SIZE;
}

static void clean_waiting(const patch_sheet *sheet)
{
	char folder[PATH_SIZE], path[PATH_SIZE], name[PATH_SIZE];
	void *state = 0;

	if (!waiting_path(sheet, "", folder))
		return;
	while (folder_next(&state, folder, 1, name, sizeof(name)))
	{
		folder_stop(&state);
		if (!waiting_path(sheet, name, path) || !file_delete(path))
			break;
	}
	folder_remove(folder);
}

static int let_wait(const patch_sheet *sheet, int which, const body *xbe)
{
	char path[PATH_SIZE];
	uint8_t *back;
	uint32_t at, length, size = 64 * 1024;
	file one;
	int good;

	if (!waiting_path(sheet, "", path) || !folder_make(path) || !waiting_path(sheet, sheet->xbe[which].name, path)
		|| !(one = file_create(path)))
		return RECOMP_CANT_WRITE;
	good = file_write(one, xbe->data, xbe->size);
	if (!file_close(one) || !good)
		return RECOMP_CANT_WRITE;
	/* what the drive has, not what was sent to it */
	if (!(back = malloc(size)))
		return RECOMP_NO_MEMORY;
	one = file_open(path);
	good = one && file_size(one) == xbe->size;
	for (at = 0; good && at < xbe->size; at += length)
	{
		length = xbe->size - at < size ? xbe->size - at : size;
		good = file_read(one, back, length) && !memcmp(back, xbe->data + at, length);
	}
	if (one)
		file_close(one);
	free(back);
	return good ? RECOMP_OK : RECOMP_CANT_WRITE;
}

/* from there to their places. The note is there already: so it is always clear which is which */
static int put_seconds(patch_sheet *sheet)
{
	char path[PATH_SIZE], original[PATH_SIZE], from[PATH_SIZE];
	body old;
	int i, same;

	for (i = 1; i < sheet->xbes; i++)
	{
		if (!sheet->xbe[i].made)
			continue;
		if (!second_paths(sheet, i, path, original) || !waiting_path(sheet, sheet->xbe[i].name, from))
			return RECOMP_CANT_WRITE;
		if (file_exists(original))
		{
			/* one that is not in use: only fine if it is the same */
			sheet->xbe[i].put = 1;
			same = !open_body(&old, sheet, i, 0, 0);
			sheet->xbe[i].put = 0;
			if (same)
			{
				same = crc_of(old.data, old.size) == sheet->xbe[i].crc;
				close_body(&old);
			}
			if (!same)
				return RECOMP_IN_THE_WAY;
			if (!file_delete(original))
				return RECOMP_CANT_WRITE;
		}
		if (!file_move(path, original))
			return RECOMP_CANT_WRITE;
		if (!file_move(from, path))
		{
			file_move(original, path);
			return RECOMP_CANT_WRITE;
		}
		sheet->xbe[i].put = 1;
	}
	return RECOMP_OK;
}

static uint32_t appended(const patch *one)
{
	uint32_t all = 0;
	int i;

	for (i = 0; i < one->count; i++)
		all += one->all[i].what == APPEND ? one->all[i].length : one->all[i].what == TRAINER ? trainer_room(&one->cheats) : 0;
	return all;
}

/* bit for bit: the xbes the patch has something for */
static uint32_t is_for(const patch *from)
{
	uint32_t all = 0;
	int i;

	for (i = 0; i < from->count; i++)
		all |= from->all[i].where;
	return all;
}

/* its notes are about how to do it by hand when there is more than default.xbe */
static void changes(patch_row *row, const patch *from)
{
	uint32_t where = is_for(from);
	int i, length = 0, more = 0;

	strcpy(row->about, from->about);
	if (where == 1)
		return;
	for (i = 0; i < from->names; i++)
		if (where >> i & 1)
		{
			if (length + strlen(from->name[i]) + 12 < sizeof(row->about))
				length += snprintf(row->about + length, sizeof(row->about) - length, "%s%s", length ? " + " : "goes in ", from->name[i]);
			else
				more++;
		}
	if (more)
		snprintf(row->about + length, sizeof(row->about) - length, " +%d more", more);
}

/* [Apply to "bo3gm.xbe"]60 FPS: the 60 FPS of it. The xbe is said below it */
static void name_label(char *to, const record *one)
{
	const char *text = one->label, *end = memchr(text, ']', one->label_length);
	int length = one->label_length, skip = 0;

	if (text[0] == '[' && end && end + 1 < text + length)
		for (skip = (int)(end + 1 - text); skip < length && text[skip] == ' '; skip++)
			;
	copy(to, PATCH_NAME, text + (skip < length ? skip : 0), length - (skip < length ? skip : 0));
}

static void add_rows(patch_sheet *sheet, int which, const patch *from, int fits)
{
	const patch_file *one = &files[which];
	patch_row *row;
	char label[PATCH_NAME];
	int i, j, parent = sheet->rows, small = 0;

	if (sheet->rows == PATCH_ROWS)
		return;
	row = &sheet->row[sheet->rows++];
	memset(row, 0, sizeof(*row));
	row->file = which;
	row->parent = -1;
	row->partly = fits == FITS_PARTLY;
	strcpy(row->author, one->author);
	changes(row, from);
	strcpy(row->label, one->kind);
	/* "misc" says nothing */
	if (same_letters(one->kind, "misc", 4) && !one->kind[4])
	{
		if (from->about[0] && strlen(from->about) < 32)
			copy(row->label, sizeof(row->label), from->about, -1);
		else if (from->all[0].label_length)
			name_label(row->label, &from->all[0]);
	}
	row->heavy = strstr(one->kind, "720") || from->memory;
	row->more = from->more;
	strcpy(row->link, from->link);
	for (i = 0; i < from->count; i++)
	{
		if (!from->all[i].off || sheet->rows == PATCH_ROWS)
			continue;
		copy(label, sizeof(label), from->all[i].label, from->all[i].label_length);
		/* (some have a web page there) */
		if (!label[0] || strstr(label, "http"))
			continue;
		for (j = parent + 1; j < sheet->rows && strcmp(sheet->row[j].label, label); j++)
			;
		if (j < sheet->rows || (small++ >= 6 && from->all[0].what != TRAINER))
			continue;
		row = &sheet->row[sheet->rows++];
		memset(row, 0, sizeof(*row));
		row->file = which;
		row->parent = parent;
		strcpy(row->label, label);
		strcpy(row->author, one->author);
	}
}

/* 55EA3A03, v1, all regions */
static void my_version(patch_sheet *sheet, const body *xbe)
{
	uint32_t at = number(xbe->data + 0x118) - number(xbe->data + 0x104), region;
	char disc[12] = "";
	const char *where = "";

	if (at < 0x10000 && at + 0xB0 <= xbe->size)
	{
		region = number(xbe->data + at + 0xA0) & 7;
		where = region == 7 ? ", all regions" : region == 4 ? ", PAL" : region == 2 ? ", japan" : region == 1 ? ", NTSC"
			: region == 3 ? ", NTSC + japan" : region ? ", PAL + other" : "";
		if (number(xbe->data + at + 0xAC) < 0x10000)
			snprintf(disc, sizeof(disc), ", v%u", (unsigned)(number(xbe->data + at + 0xAC) & 0xFFFF));
	}
	snprintf(sheet->mine, sizeof(sheet->mine), "urs is %08X%s%s", (unsigned)sheet->crc, disc, where);
}

/* the first other xbe it is for, -1 if it is not in the list */
static int second_of(const patch_sheet *sheet, const patch *one)
{
	uint32_t where = is_for(one);
	int i, j;

	for (i = 1; i < one->names; i++)
		for (j = 1; where >> i & 1 && j < sheet->xbes; j++)
			if (is_xbe(one->name[i], (int)strlen(one->name[i]), sheet->xbe[j].name))
				return j;
	return -1;
}

/* why it is not one to switch on. one: 0 if it could not be read */
static void left_out(patch_row *row, const patch_sheet *sheet, int which, const patch *one, int fits)
{
	const patch_file *from = &files[which];
	char region[32] = "", disc[12] = "";
	int second = 0;

	memset(row, 0, sizeof(*row));
	row->file = which;
	row->parent = -1;
	row->out = 1;
	strcpy(row->author, from->author);
	strcpy(row->label, from->kind);
	if (from->region[0])
		snprintf(region, sizeof(region), ", %s", from->region);
	if (from->disc && from->disc < 0x10000)
		snprintf(disc, sizeof(disc), ", v%u", (unsigned)from->disc);
	if (!one)
		strcpy(row->about, "changes more than the xbe, cant do that");
	else if (one->aside)
		strcpy(row->about, one->aside == 2 ? "for another xbe, does not say which" : "makes one more xbe, cant do that");
	else if (!(is_for(one) & 1) && (second = second_of(sheet, one)) >= 0 && !sheet->xbe[second].there)
		snprintf(row->about, sizeof(row->about), "for %s, urs does not have that", sheet->xbe[second].name);
	else if (second > 0 && fits == FITS_NOT && one->crcs)
		snprintf(row->about, sizeof(row->about), "for %s %08X. thats %08X here", sheet->xbe[second].name, (unsigned)one->crc[0],
			(unsigned)sheet->xbe[second].crc);
	else if (fits == NOBODY_KNOWS)
		snprintf(row->about, sizeof(row->about), "no way to check it%s%s", disc, region);
	else if (one->crcs > 1)
		snprintf(row->about, sizeof(row->about), "for %08X +%d more%s", (unsigned)one->crc[0], one->crcs - 1, region);
	else if (one->crcs)
		snprintf(row->about, sizeof(row->about), "for %08X%s%s", (unsigned)one->crc[0], disc, region);
	else
		snprintf(row->about, sizeof(row->about), "for another version%s%s", disc, region);
}

static int by_kind(const patch_file *one)
{
	return one->is_pf >= IS_ETM ? 4 : strstr(one->kind, "480") ? 0 : strstr(one->kind, "720") ? 1
		: same_letters(one->kind, "wide", 4) || strstr(one->kind, "21x9") ? 2 : 3;
}

/* which name of the patch is this xbe of the game? -1 if it has nothing for it */
static int name_for(const patch_sheet *sheet, int which, const patch *one)
{
	uint32_t where = is_for(one);
	int i;

	for (i = 0; i < one->names; i++)
		if (where >> i & 1 && is_xbe(one->name[i], (int)strlen(one->name[i]), sheet->xbe[which].name))
			return i;
	return -1;
}

/* Is it made for this very xbe? The code is that of the xbe itself. Some that are only for another
one have that of default.xbe: then that says which disc it is */
static int is_version(const patch_sheet *sheet, int which, const patch *one)
{
	int i;

	for (i = 0; i < one->crcs; i++)
		if (one->crc[i] == sheet->xbe[which].crc || (one->crc[i] == sheet->xbe[0].crc && !(is_for(one) & 1)))
			return 1;
	return 0;
}

/* it says where to put bytes and not for which version: no need to look */
static int hopeless(const patch *one)
{
	int i;

	for (i = 0; i < one->count; i++)
		if (one->all[i].what == OFFSET || one->all[i].what == APPEND)
			return !one->crcs;
	return 0;
}

typedef struct { patch is; int file, fits; tally all; } candidate;

/* tries all of them on each of the xbes: one xbe in memory at a time */
static int try_them(patch_sheet *sheet, candidate *list, int count, progress_call progress)
{
	uint32_t more, size;
	body xbe;
	int i, j, which, name, needed, error;

	for (which = 0; which < sheet->xbes; which++)
	{
		patch_xbe *one = &sheet->xbe[which];

		for (i = needed = 0, more = 0; i < count; i++)
			if (list[i].fits == FITS && name_for(sheet, which, &list[i].is) >= 0)
			{
				needed = 1;
				more = appended(&list[i].is) > more ? appended(&list[i].is) : more;
			}
		if (which && !needed && !one->made)
			continue;
		if ((error = look_for_original(sheet, which, progress)))
			return error;
		error = open_body(&xbe, sheet, which, more, progress);
		if (error && (!which || error == RECOMP_NO_MEMORY))
			return error;
		if (!error)
		{
			one->there = 1;
			one->crc = crc_of(xbe.data, xbe.size);
			if (!which)
			{
				sheet->crc = one->crc;
				my_version(sheet, &xbe);
			}
		}
		if (progress)
			progress(-1, "trying the patches");
		for (i = 0; i < count; i++)
		{
			if (list[i].fits != FITS || (name = name_for(sheet, which, &list[i].is)) < 0)
				continue;
			if (one->there)
			{
				size = xbe.size;
				list[i].fits = put_in(&xbe, &list[i].is, name, is_version(sheet, which, &list[i].is), 0, i, &list[i].all);
				take_out(&xbe, 0, size);
				continue;
			}
			for (j = 0; j < list[i].is.count; j++)
				list[i].all.missing += list[i].is.all[j].where >> name & 1;
		}
		if (!error)
			close_body(&xbe);
	}
	return RECOMP_OK;
}

/* the recomps that are for this very game */
static void add_bases(patch_sheet *sheet, const patch_game *game, progress_call progress)
{
	recomp_install one;
	patch_row *row;
	int i, j;

	for (i = 0; i < version_count && !game->update; i++)
	{
		for (j = 0; j < versions[i].patches && (versions[i].patch[j].title != game->title || versions[i].patch[j].whole); j++)
			;
		if (j == versions[i].patches)
			continue;
		memset(&one, 0, sizeof(one));
		one.recomp = i;
		strcpy(one.folder, game->folder);
		strcpy(one.image, game->image);
		recomp_check(versions, &one, progress);
		if (one.patch < 0 || one.state == INSTALL_PACKED || versions[i].patch[one.patch].whole)
			continue;
		row = &sheet->row[sheet->rows++];
		memset(row, 0, sizeof(*row));
		row->file = one.patch;
		row->parent = -1;
		row->base = i + 1;
		row->on = one.on;
		sheet->base_was |= one.on;
		copy(row->label, sizeof(row->label), versions[i].play, -1);
		strcpy(row->about, "ur patches go on top of it");
	}
}

/* is this the same thing as a recomp that is in the list already? */
static int instead(const patch_sheet *sheet, const patch *one)
{
	const char *words, *at;
	int i;

	for (i = 0; i < sheet->rows && sheet->row[i].base; i++)
		if ((words = versions[sheet->row[i].base - 1].instead)[0])
			for (at = one->about; *at; at++)
				if (same_letters(at, words, (int)strlen(words)))
					return 1;
	return 0;
}

void patches_turn(patch_sheet *sheet, int row)
{
	patch_row *one = &sheet->row[row];
	int i;

	if (one->out)
		return;
	one->on = !one->on;
	if (one->on && one->parent >= 0)
		sheet->row[one->parent].on = 1;
	for (i = 0; one->on && one->base && i < sheet->rows; i++)
		if (i != row && sheet->row[i].base)
			sheet->row[i].on = 0;
	sheet->changed = 1;
}

int patches_open(const patch_game *game, patch_sheet *sheet, progress_call progress)
{
	static patch_row outs[PATCH_ROWS];
	candidate *list = calloc(PATCH_ROWS, sizeof(*list)), *one;
	char path[PATH_SIZE];
	uint32_t files_now, files_then = 0, base_then = 0;
	int i, j, kind, error, on, was, out = 0, count = 0;

	memset(sheet, 0, sizeof(*sheet));
	if (!list)
		return RECOMP_NO_MEMORY;
	copy(sheet->custom.name, sizeof(sheet->custom.name), game->name, -1);
	strcpy(sheet->custom.play, "the patched one");
	strcpy(sheet->custom.file, PATCHES_XBE);
	sheet->custom.patches = 1;
	sheet->custom.patch[0].whole = 1;
	sheet->custom.patch[0].title = game->title;
	strcpy(sheet->install.folder, game->folder);
	strcpy(sheet->install.image, game->image);
	add_bases(sheet, game, progress);
	recomp_check(&sheet->custom, &sheet->install, progress);
	add_xbe(sheet, "default.xbe");
	read_note_xbes(sheet);
	for (kind = 0; kind < 5; kind++)
		for (i = 0; i < file_count; i++)
		{
			for (j = 0; j < TITLES && files[i].title[j] != game->title; j++)
				;
			if (j == TITLES || by_kind(&files[i]) != kind)
				continue;
			if (count == PATCH_ROWS)
			{
				sheet->unsure++;
				continue;
			}
			one = &list[count++];
			one->file = i;
			if (!patch_read(&one->is, &files[i]))
			{
				one->fits = NOBODY_KNOWS;
				continue;
			}
			if (instead(sheet, &one->is))
			{
				patch_free(&one->is);
				memset(one, 0, sizeof(*one));
				count--;
				continue;
			}
			one->fits = one->is.aside ? FITS_NOT : hopeless(&one->is) ? NOBODY_KNOWS : FITS;
			for (j = 1; j < one->is.names && one->fits == FITS; j++)
				if (is_for(&one->is) >> j & 1 && add_xbe(sheet, one->is.name[j]) < 0)
					one->fits = FITS_NOT;
		}
	error = try_them(sheet, list, count, progress);
	for (i = 0; !error && i < count; i++)
	{
		one = &list[i];
		if (one->fits == FITS)
			one->fits = how_it_fits(&one->all);
		if (one->fits == FITS || one->fits == FITS_PARTLY)
		{
			add_rows(sheet, one->file, &one->is, one->fits);
			continue;
		}
		if (one->fits == FITS_NOT)
			sheet->other++;
		else
			sheet->unsure++;
		left_out(&outs[out++], sheet, one->file, one->is.count ? &one->is : 0, one->fits);
	}
	for (i = 0; i < count; i++)
		patch_free(&list[i].is);
	free(list);
	if (error)
		return error;
	sheet->fit = sheet->rows;
	for (i = 0; i < out && sheet->rows < PATCH_ROWS; i++)
		sheet->row[sheet->rows++] = outs[i];
	/* several 720p ones: then the name goes with it. From the end, so that the
	ones before it still have their own label */
	for (j = sheet->rows - 1; j > 0; j--)
	{
		int like = 0, mine = 0, length = (int)strlen(sheet->row[j].label);
		char author[PATCH_AUTHOR];

		for (i = 0; i < j && sheet->row[j].parent < 0; i++)
			if (sheet->row[i].parent < 0 && !strcmp(sheet->row[i].label, sheet->row[j].label))
			{
				like++;
				mine += !strcmp(sheet->row[i].author, sheet->row[j].author);
			}
		strcpy(author, sheet->row[j].author);
		if (like && !mine)
			snprintf(sheet->row[j].label + length, sizeof(sheet->row[j].label) - length, ", %s", author);
		else if (like)
			snprintf(sheet->row[j].label + length, sizeof(sheet->row[j].label) - length, " %d", like + 1);
	}
	on = read_note(sheet, &files_then, &base_then);
	sheet->extras = extra_files(sheet, path, &files_now) != 0;
	recomp_check(&sheet->custom, &sheet->install, progress);
	for (i = j = was = 0; i < sheet->rows; i++)
		if (sheet->row[i].base)
			was |= sheet->row[i].on;
		else
			j += sheet->row[i].on;
	kind = sheet->install.state == INSTALL_READY || sheet->install.state == INSTALL_OLD;
	/* (the note says so, but is it?) */
	if (j)
		sheet->changed = !on || (sheet->plain ? kind : sheet->install.state != INSTALL_READY || !sheet->install.on)
			|| files_now != files_then || (base_patch(sheet) ? base_key(base_patch(sheet)) : 0) != base_then;
	else	/* one without its note, from a power cut: all off takes it out */
		sheet->changed = kind || was != sheet->base_was;
	for (i = 1; i < sheet->xbes; i++)
		if (j ? !sheet->install.image[0] && sheet->xbe[i].made && !sheet->xbe[i].put : sheet->xbe[i].put)
			sheet->changed = 1;
	return RECOMP_OK;
}

/* why two of them do not go together */
static void say_clash(const patch_sheet *sheet, int row, int clash, char *why, int size)
{
	int j, others = 0, before = -1;

	/* the one in the way, or the only one it can be */
	for (j = 0; j < row; j++)
		if (sheet->row[j].parent < 0 && sheet->row[j].on)
		{
			before = j;
			others++;
		}
	j = clash < 0 ? before : clash;
	if (clash < 0 && others > 1)
		snprintf(why, size, "%.30s does not go with the others that are on", sheet->row[row].label);
	else if (j >= 0)
		snprintf(why, size, "%.30s and %.30s do not go together", sheet->row[j].label, sheet->row[row].label);
	else
		snprintf(why, size, "%.40s does not go in with all its parts", sheet->row[row].label);
}

static int put_piece(void *with, uint32_t at, const uint8_t *data, uint32_t length)
{
	body *xbe = with;

	return at <= xbe->size && length <= xbe->size - at && change(xbe, at, data, length, xbe->base - 1);
}

/* what an .xdelta makes of it, in the pieces that are different: so the patches know what is taken */
static int put_delta(body *xbe, const recomp_patch *base)
{
	uint8_t *made = malloc(xbe->size);
	uint32_t size = xbe->size, at, last, end;
	int good = made != 0;

	if (good)
		memcpy(made, xbe->data, size);
	good = good && recomp_put(base, &made, &size) && size <= xbe->room;
	if (good && size > xbe->size)
		memset(xbe->data + xbe->size, 0, size - xbe->size);
	if (good)
		xbe->size = size;
	for (at = 0; good && at < size; at = end)
	{
		for (; at < size && made[at] == xbe->data[at]; at++)
			;
		/* (one that is close by goes in the same piece, like tools/make_patch.py does it) */
		for (last = end = at; end < size && end - last <= 8; end++)
			if (made[end] != xbe->data[end])
				last = end;
		if (at < size)
			good = put_piece(xbe, at, made + at, last + 1 - at);
	}
	free(made);
	return good;
}

/* the recomp goes in first, as if it was the first of the patches */
static int put_base(body *xbe, const recomp_patch *base, int row)
{
	uint8_t digest[32];
	uint32_t length;
	sha256 hash;
	patch one;
	file from;
	char *text = 0;
	tally all = { 0, 0, 0 };
	int good;

	xbe->base = row + 1;
	if (base->delta)
		good = put_delta(xbe, base);
	else if (base->jmp)
	{
		if ((from = file_open(base->path)))
		{
			length = file_size(from);
			if (length && length <= BIGGEST_PATCH && (text = malloc(length + 1)) && file_read(from, text, length))
				text[length] = 0;
			else if (text)
				text[0] = 0;
			file_close(from);
		}
		good = text && patch_take(&one, text, length, 0) && put_in(xbe, &one, 0, 1, 0, row, &all) == FITS;
		if (text)
			patch_free(&one);
	}
	else
	{
		if (base->result_size > xbe->room)
			return 0;
		if (base->result_size > xbe->size)
			memset(xbe->data + xbe->size, 0, base->result_size - xbe->size);
		xbe->size = base->result_size;
		good = recomp_pieces(base, xbe, put_piece);
	}
	sha256_begin(&hash);
	sha256_add(&hash, xbe->data, xbe->size);
	sha256_end(&hash, digest);
	return good && xbe->size == base->result_size && !memcmp(digest, base->result_hash, 32);
}

/* one of the xbes with everything that is on. touched: there was something for it */
static int patch_one(patch_sheet *sheet, int which, const patch *parts, tally *all, body *xbe, int *touched,
	char *why, int size, progress_call progress)
{
	const recomp_patch *base = which ? 0 : base_patch(sheet);
	uint32_t more = base ? base->result_size : 0;
	extras also;
	int i, j, name, error;

	*touched = base != 0;
	for (i = 0; i < sheet->rows; i++)
		if (parts[i].count && name_for(sheet, which, &parts[i]) >= 0)
		{
			more += appended(&parts[i]);
			*touched = 1;
		}
	/* (an image gets its default.xbe anyway) */
	if (!*touched && (which || !sheet->install.image[0]))
		return RECOMP_OK;
	if (!sheet->xbe[which].there)
	{
		for (i = 0; i < sheet->rows; i++)
			if (parts[i].count && (name = name_for(sheet, which, &parts[i])) >= 0)
				for (j = 0; j < parts[i].count; j++)
					all[i].missing += parts[i].all[j].where >> name & 1;
		*touched = 0;
		return RECOMP_OK;
	}
	if ((error = open_body(xbe, sheet, which, more, progress)))
		return error;
	if (crc_of(xbe->data, xbe->size) != sheet->xbe[which].crc)
		return RECOMP_WRONG_GAME;
	if (base && !put_base(xbe, base, (int)(base_on(sheet) - sheet->row)))
		return RECOMP_BAD_PATCH;
	for (i = 0; i < sheet->rows; i++)
	{
		if (!parts[i].count || (name = name_for(sheet, which, &parts[i])) < 0)
			continue;
		also.count = 0;
		for (j = i + 1; j < sheet->rows && sheet->row[j].parent == i; j++)
			if (sheet->row[j].on)
				also.label[also.count++] = sheet->row[j].label;
		/* it fitted alone: then another one was there first */
		if (put_in(xbe, &parts[i], name, is_version(sheet, which, &parts[i]), &also, i, &all[i]) != FITS)
		{
			say_clash(sheet, i, xbe->clash, why, size);
			return PATCHES_CLASH;
		}
	}
	/* (nothing for this version of it: it stays what it was) */
	*touched = crc_of(xbe->data, xbe->size) != sheet->xbe[which].crc;
	return RECOMP_OK;
}

/* puts what is ready in its place. xbe: default.xbe, with nothing in it if that one stays the player's own */
static int put_all(patch_sheet *sheet, const body *xbe, int seconds, progress_call progress)
{
	recomp_patch *made = &sheet->custom.patch[0];
	char extra[PATH_SIZE], over[PATH_SIZE];
	uint32_t files_now;
	sha256 hash;
	int error = RECOMP_OK, image = sheet->install.image[0] != 0;

	made->files = extra_files(sheet, extra, &files_now);
	made->over = image && seconds && waiting_path(sheet, "", over) ? over : 0;
	made->data = xbe->data;
	made->result_size = xbe->size;
	memset(made->result_hash, 0, sizeof(made->result_hash));
	sheet->install.patch = 0;
	if (xbe->data)
	{
		sha256_begin(&hash);
		sha256_add(&hash, xbe->data, xbe->size);
		sha256_end(&hash, made->result_hash);
		error = recomp_build(&sheet->custom, &sheet->install, progress);
	}
	else if (sheet->install.state == INSTALL_READY || sheet->install.state == INSTALL_OLD)
		error = recomp_remove(&sheet->custom, &sheet->install) ? RECOMP_OK : RECOMP_CANT_WRITE;
	if (!image)
	{
		/* first all as it was, then the note, then the new ones: whenever the power goes, it is clear what is what */
		if (!error && (!put_back_seconds(sheet) || !write_note(sheet, files_now)))
			error = RECOMP_CANT_WRITE;
		if (!error && (error = put_seconds(sheet)))
			put_back_seconds(sheet);
	}
	if (!error && xbe->data)
		error = recomp_use(&sheet->custom, &sheet->install, 1, progress);
	if (!error && image && !write_note(sheet, files_now))
		error = RECOMP_CANT_WRITE;
	made->data = 0;
	made->files = made->over = 0;
	return error;
}

/* the recomp without any patches is just the recomp, as its own screen makes it. passes 1: only take out the ones that are off now */
static int only_base(patch_sheet *sheet, int passes, progress_call progress)
{
	recomp_install one;
	int i, error = RECOMP_OK, on;

	/* the one that goes first */
	for (on = 0; !error && on < passes; on++)
		for (i = 0; !error && i < sheet->rows; i++)
		{
			if (!sheet->row[i].base || sheet->row[i].on != on || (!on && !sheet->base_was))
				continue;
			memset(&one, 0, sizeof(one));
			one.recomp = sheet->row[i].base - 1;
			strcpy(one.folder, sheet->install.folder);
			strcpy(one.image, sheet->install.image);
			recomp_check(versions, &one, progress);
			if (!on)
			{
				if ((one.state == INSTALL_READY || one.state == INSTALL_OLD) && !one.both && !recomp_remove(versions, &one))
					error = RECOMP_CANT_WRITE;
				continue;
			}
			if (one.state != INSTALL_READY)
				error = recomp_build(versions, &one, progress);
			if (!error)
				error = recomp_use(versions, &one, 1, progress);
		}
	sheet->base_was = base_on(sheet) != 0;
	return error;
}

static int take_all_out(patch_sheet *sheet)
{
	char path[PATH_SIZE];
	int error = RECOMP_OK;

	if (sheet->install.state == INSTALL_READY || sheet->install.state == INSTALL_OLD)
		error = recomp_remove(&sheet->custom, &sheet->install) ? RECOMP_OK : RECOMP_CANT_WRITE;
	else if (sheet->install.image[0])	/* what a power cut has left, if anything */
		recomp_remove(&sheet->custom, &sheet->install);
	if (!error && !put_back_seconds(sheet))
		error = RECOMP_CANT_WRITE;
	/* (half of one, from a power cut) */
	if (snprintf(path, PATH_SIZE, "%s%s" PATCHES_XBE ".new", sheet->install.folder, SLASH) < PATH_SIZE && file_exists(path))
		file_delete(path);
	/* (and a note about nothing) */
	if (snprintf(path, PATH_SIZE, "%s%s" RECOMP_ORIGINAL, sheet->install.folder, SLASH) < PATH_SIZE && !file_exists(path)
		&& snprintf(path, PATH_SIZE, "%s%s" RECOMP_NOTE, sheet->install.folder, SLASH) < PATH_SIZE && file_exists(path))
		file_delete(path);
	if (!error && note_path(sheet, path) && file_exists(path) && !file_delete(path))
		error = RECOMP_CANT_WRITE;
	return error;
}

int patches_apply(patch_sheet *sheet, char *why, int size, progress_call progress)
{
	patch *parts = calloc(PATCH_ROWS, sizeof(*parts));
	tally all[PATCH_ROWS] = { { 0, 0, 0 } };
	uint32_t made[PATCH_XBES] = { 0 };
	body xbe;
	int i, count = 0, error = RECOMP_OK, touched, seconds = 0;

	why[0] = 0;
	memset(&xbe, 0, sizeof(xbe));
	if (!parts)
		return RECOMP_NO_MEMORY;
	for (i = 0; !error && i < sheet->rows; i++)
	{
		if (sheet->row[i].parent >= 0 || !sheet->row[i].on || sheet->row[i].base)
			continue;
		count++;
		if (!patch_read(&parts[i], &files[sheet->row[i].file]))
			error = RECOMP_BAD_PATCH;
	}
	clean_waiting(sheet);
	/* default.xbe last, that one stays in memory */
	for (i = sheet->xbes - 1; !error && count && i >= 0; i--)
	{
		error = patch_one(sheet, i, parts, all, &xbe, &touched, why, size, progress);
		if (!xbe.data || (!i && (error || touched || sheet->install.image[0])))
			continue;
		if (i && !error && touched && !(error = let_wait(sheet, i, &xbe)))
		{
			made[i] = crc_of(xbe.data, xbe.size);
			seconds = 1;
		}
		close_body(&xbe);
		memset(&xbe, 0, sizeof(xbe));
	}
	for (i = 0; !error && i < sheet->rows; i++)
		if (parts[i].count && how_it_fits(&all[i]) != FITS && !(how_it_fits(&all[i]) == FITS_PARTLY && sheet->row[i].partly))
		{
			say_clash(sheet, i, -1, why, size);
			error = PATCHES_CLASH;
		}
	if (!error && count)
	{
		for (i = 1; i < sheet->xbes; i++)
			sheet->xbe[i].made = made[i];
		error = put_all(sheet, &xbe, seconds, progress);
		if (!error)		/* (one that was on and is not any more) */
			error = only_base(sheet, 1, progress);
	}
	else if (!error && !(error = take_all_out(sheet)))
		error = only_base(sheet, 2, progress);
	clean_waiting(sheet);
	for (i = 0; i < sheet->rows; i++)
		patch_free(&parts[i]);
	free(parts);
	if (xbe.data)
		close_body(&xbe);
	recomp_check(&sheet->custom, &sheet->install, progress);
	if (!error)
		sheet->changed = 0;
	return error;
}

/* ---------- together with recomps */

static char join_why[100];

const char *patches_why(void) { return join_why[0] ? join_why : "it does not go with the patches that are in"; }

void patches_with(const recomp *list, int count, const char *folder)
{
	versions = list;
	version_count = count;
	versions_folder = folder;
}

/* the first line of the note, and is there a patch in it */
static char *note_of(const char *folder, char *text, int size, uint32_t *made_size, uint8_t made[32], uint32_t *base, int *any)
{
	char path[PATH_SIZE], *at = text, *line;
	uint32_t length, hash[8], then[2] = { 0, 0 };
	int i, line_length, good;
	file note;

	if (snprintf(path, sizeof(path), "%s%s" PATCHES_NOTE, folder, SLASH) >= PATH_SIZE || !(note = file_open(path)))
		return 0;
	length = file_size(note);
	good = length < (uint32_t)size && file_read(note, text, length);
	file_close(note);
	if (!good)
		return 0;
	text[length] = 0;
	line = next_line(&at, &line_length);
	if (!line || line_length < 80 || eights(line, line_length, 0, made_size, 1) != 1
		|| eights(line + 9, line_length - 9, 0, hash, 8) != 8)
		return 0;
	eights(line + 80, line_length - 80, 0, then, 2);
	*base = then[1];
	for (i = 0; i < 32; i++)
		made[i] = (uint8_t)(hash[i / 4] >> (24 - i % 4 * 8));
	line = at;
	for (*any = 0; line && *line && *line != '\n' && *line != '\r'; line = strchr(line, '\n') ? strchr(line, '\n') + 1 : 0)
		*any = 1;
	return at;
}

int patches_there(const recomp_install *install)
{
	char text[4096], path[PATH_SIZE];
	uint8_t made[32];
	uint32_t size, base;
	int any;

	if (!versions_folder || !note_of(install->folder, text, sizeof(text), &size, made, &base, &any) || !any || !size)
		return 0;
	return install->patched || install->both || (!install->image[0]
		&& snprintf(path, sizeof(path), "%s%s" PATCHES_XBE, install->folder, SLASH) < PATH_SIZE && file_exists(path));
}

int patches_both(const char *folder, const char *play, const recomp_patch *patch, uint8_t made[32], uint32_t *size)
{
	char text[4096], *at, key[16];
	uint8_t hash[32];
	uint32_t made_size, base;
	int any;

	snprintf(key, sizeof(key), "%08X|", (unsigned)key_of(play));
	if (!(at = note_of(folder, text, sizeof(text), &made_size, hash, &base, &any)) || !base || !strstr(at, key))
		return 0;
	memcpy(made, hash, 32);
	*size = made_size;
	return base == base_key(patch) ? 1 : 2;
}

int patches_join(const recomp *list, const recomp_install *install, int with, progress_call progress)
{
	static patch_sheet sheet;
	patch_game game;
	uint32_t files_then, base_then;
	int i, mine = -1, any = 0, error;

	join_why[0] = 0;
	if (list != versions || install->patch < 0)
		return RECOMP_WRONG_GAME;
	if (!file_count && versions_folder)
		patches_load(versions_folder, progress);
	memset(&game, 0, sizeof(game));
	game.title = list[install->recomp].patch[install->patch].title;
	copy(game.name, sizeof(game.name), list[install->recomp].name, -1);
	strcpy(game.folder, install->folder);
	strcpy(game.image, install->image);
	if ((error = patches_open(&game, &sheet, progress)))
		return error;
	/* (one that is not there any more would just go out) */
	if (!read_note(&sheet, &files_then, &base_then))
		return RECOMP_NO_PATCHES;
	for (i = 0; i < sheet.rows; i++)
		if (sheet.row[i].base == install->recomp + 1)
			mine = i;
		else
			any |= sheet.row[i].on && !sheet.row[i].base;
	if (mine < 0 || !any)
		return RECOMP_NO_PATCHES;
	if (sheet.row[mine].on != with)
		patches_turn(&sheet, mine);
	return patches_apply(&sheet, join_why, sizeof(join_why), progress);
}

/* ---------- all of it out for a while

PPR1, then for every game
   game <title>|<folder>|<image>
   recomp <key> <1: it was in use>
   patch <key>|<label, for a part of one>
The keys are those of the note. */

enum { REST_SIZE = 256 * 1024 };
static const char rest_head[] = "PPR1\n";

/* the list, 0 terminated, with some room behind it. A new one when there is none; 0: cannot be read */
static char *rest_read(const char *path)
{
	file from = file_open(path);
	char *text = malloc(REST_SIZE);
	uint32_t length;

	if (!text)
	{
		if (from)
			file_close(from);
		return 0;
	}
	strcpy(text, rest_head);
	if (!from)
	{
		if (!file_exists(path))
			return text;
		free(text);
		return 0;
	}
	length = file_size(from);
	if (length < 5 || length >= REST_SIZE - 8192 || !file_read(from, text, length) || memcmp(text, rest_head, 5))
	{
		file_close(from);
		free(text);
		return 0;
	}
	file_close(from);
	text[length] = 0;
	return text;
}

/* the old list is there until the new one is */
static int rest_write(const char *path, const char *text)
{
	char other[PATH_SIZE];
	file to;
	int good;

	if (!strstr(text, "\ngame "))
		return !file_exists(path) || file_delete(path);
	if (snprintf(other, sizeof(other), "%s.new", path) >= PATH_SIZE || !(to = file_create(other)))
		return 0;
	good = file_write(to, text, (uint32_t)strlen(text));
	good = file_close(to) && good && file_move(other, path);
	if (!good)
		file_delete(other);
	return good;
}

int patches_resting(const char *path)
{
	char *text = file_exists(path) ? rest_read(path) : 0, *at = text;
	int count = 0;

	while (at && (at = strstr(at, "\ngame ")))
	{
		count++;
		at++;
	}
	free(text);
	return count;
}

static int one_recomp(recomp_install *one, int which, const patch_game *game, progress_call progress)
{
	memset(one, 0, sizeof(*one));
	one->recomp = which;
	strcpy(one->folder, game->folder);
	strcpy(one->image, game->image);
	recomp_check(versions, one, progress);
	return one->patch >= 0 && (one->state == INSTALL_READY || one->state == INSTALL_OLD);
}

/* what is in this game, in words of the list */
static int rest_line(const patch_game *game, patch_sheet *sheet, char *to, int size, progress_call progress)
{
	char path[PATH_SIZE], text[4096], *at = text, *line;
	int i, any = 0, length = snprintf(to, size, "game %08X|%s|%s\n", (unsigned)game->title, game->folder, game->image), long_;
	recomp_install one;
	uint32_t bytes, key;
	file note;

	for (i = 0; i < version_count && length < size; i++)
		if (one_recomp(&one, i, game, progress))
		{
			length += snprintf(to + length, size - length, "recomp %08X %d\n", (unsigned)key_of(versions[i].play), one.on);
			any = 1;
		}
	strcpy(sheet->install.folder, game->folder);
	if (note_path(sheet, path) && (note = file_open(path)))
	{
		bytes = file_size(note);
		text[bytes < sizeof(text) && file_read(note, text, bytes) ? bytes : 0] = 0;
		file_close(note);
		next_line(&at, &long_);
		/* (straight from the note: one can be gone from the patches folder for now) */
		while ((line = next_line(&at, &long_)) && long_ && length < size)
		{
			line[long_] = 0;
			if (!memcmp(line, "xbe ", 4))
				continue;
			if (long_ < 9 || line[8] != '|' || eights(line, 8, 0, &key, 1) != 1)
				break;
			for (i = 0; i < version_count && key_of(versions[i].play) != key; i++)
				;
			any = 1;
			if (i == version_count)
				length += snprintf(to + length, size - length, "patch %s\n", line);
		}
	}
	return length >= size ? -1 : any;
}

int patches_rest(const patch_game *game, patch_sheet *sheet, const char *path, progress_call progress)
{
	char line[8192], why[100], *text, *there;
	recomp_install one;
	int i, any, error;

	memset(sheet, 0, sizeof(*sheet));
	any = rest_line(game, sheet, line, sizeof(line), progress);
	if (any <= 0)
		return any ? RECOMP_NO_MEMORY : RECOMP_OK;
	if (!(text = rest_read(path)))
		return RECOMP_CANT_READ;
	/* already in it: the power went out halfway. What it says there is all of it */
	*strchr(line, '\n') = 0;
	there = strstr(text, line);
	line[strlen(line)] = '\n';
	if (!there)
		strcat(text, line);
	i = there || rest_write(path, text);
	free(text);
	if (!i)
		return RECOMP_CANT_WRITE;
	error = patches_open(game, sheet, progress);
	for (i = 0; !error && i < sheet->rows; i++)
		sheet->row[i].on = 0;
	if (!error)
		error = patches_apply(sheet, why, sizeof(why), progress);
	/* one that was there without being in use */
	for (i = 0; !error && i < version_count; i++)
		if (one_recomp(&one, i, game, progress) && !recomp_remove(versions, &one))
			error = RECOMP_CANT_WRITE;
	return error;
}

/* one game of the list, from the line behind its name to the next game */
static int wake_one(const patch_game *game, patch_sheet *sheet, char *lines, progress_call progress)
{
	char why[100], *at = lines, *line;
	int length, i, error = RECOMP_OK, found, patches = 0;
	recomp_install one;
	uint32_t key;

	while (!error && (line = next_line(&at, &length)))
	{
		line[length] = 0;
		if (length < 17 || memcmp(line, "recomp ", 7) || eights(line + 7, 8, 0, &key, 1) != 1)
		{
			patches |= length > 14 && !memcmp(line, "patch ", 6);
			line[length] = '\n';
			continue;
		}
		for (i = 0; i < version_count && key_of(versions[i].play) != key; i++)
			;
		found = line[16] == '1';
		line[length] = '\n';
		if (i == version_count)
			return RECOMP_BAD_PATCH;
		if (!one_recomp(&one, i, game, progress) || one.state != INSTALL_READY)
		{
			if (one.patch < 0)
				return RECOMP_WRONG_GAME;
			error = recomp_build(versions, &one, progress);
		}
		if (!error && found && !one.on)
			error = recomp_use(versions, &one, 1, progress);
	}
	if (error || !patches)
		return error;
	error = patches_open(game, sheet, progress);
	at = lines;
	while (!error && (line = next_line(&at, &length)))
	{
		if (length < 15 || memcmp(line, "patch ", 6) || eights(line + 6, 8, 0, &key, 1) != 1)
			continue;
		for (i = found = 0; i < sheet->fit; i++)
			if (!sheet->row[i].base && row_key(&sheet->row[i]) == key && (length > 15 ? sheet->row[i].parent >= 0
				&& (int)strlen(sheet->row[i].label) == length - 15 && !memcmp(sheet->row[i].label, line + 15, length - 15)
				: sheet->row[i].parent < 0))
				sheet->row[i].on = found = 1;
		if (!found)
			error = RECOMP_NO_PATCHES;
	}
	return error ? error : patches_apply(sheet, why, sizeof(why), progress);
}

int patches_awake(patch_sheet *sheet, const char *path, int *left, progress_call progress)
{
	char *text = rest_read(path), *keep, *at, *next, *bar, *other, *end;
	patch_game game;
	int done = 0, error;

	*left = 0;
	if (!text)
		return 0;
	if (!(keep = malloc(REST_SIZE)))
	{
		free(text);
		return 0;
	}
	strcpy(keep, rest_head);
	for (at = strstr(text, "\ngame "); at; at = next)
	{
		at++;
		next = strstr(at, "\ngame ");
		if (next)
			*next = 0;
		memset(&game, 0, sizeof(game));
		end = strchr(at, '\n');
		bar = strchr(at, '|');
		other = bar ? strchr(bar + 1, '|') : 0;
		error = RECOMP_CANT_READ;
		if (end && other && other < end && eights(at + 5, 8, 0, &game.title, 1) == 1
			&& other - bar <= PATH_SIZE && end - other <= (int)sizeof(game.image))
		{
			copy(game.folder, sizeof(game.folder), bar + 1, (int)(other - bar - 1));
			copy(game.image, sizeof(game.image), other + 1, (int)(end - other - 1));
			game.update = strstr(game.folder, SLASH "$") != 0;
			name_of(game.name, game.folder, "");
			error = wake_one(&game, sheet, end + 1, progress);
		}
		if (error)
		{
			strcat(keep, at);
			if (next)
				strcat(keep, "\n");
			++*left;
		}
		else
			done++;
		if (next)
			*next = '\n';
		/* (a power cut now, and the ones that are done are done) */
		if (!error && next)
		{
			size_t length = strlen(keep);

			strcat(keep, next + 1);
			rest_write(path, keep);
			keep[length] = 0;
		}
	}
	rest_write(path, keep);
	free(keep);
	free(text);
	return done;
}

int patches_jmp_head(const char *path, uint32_t *title, uint32_t crc[8], int *crcs)
{
	static patch_file one;
	static char head[HEAD + 1];
	char *at = head, *line, *value;
	uint32_t length;
	file from = file_open(path);
	int good, size;

	if (!from)
		return 0;
	length = file_size(from);
	good = length && length <= BIGGEST_PATCH;
	length = length < HEAD ? length : HEAD;
	good = good && file_read(from, head, length);
	file_close(from);
	if (!good)
		return 0;
	head[length] = 0;
	memset(&one, 0, sizeof(one));
	if (!read_head(&one, path, head))
		return 0;
	*title = one.title[0];
	*crcs = 0;
	while (!*crcs && (line = next_line(&at, &size)))
		if ((value = value_of(line, &size, "version", '=')))
			*crcs = eights(value, size, 1, crc, CRCS);
	return *crcs > 0;
}

int patches_jmp_put(const char *path, uint8_t **data, uint32_t *size)
{
	tally all = { 0, 0, 0 };
	uint32_t length = 0, more;
	file from = file_open(path);
	char *text = 0;
	uint8_t *bigger;
	patch one;
	body xbe;
	int good = 0;

	if (!from)
		return 0;
	length = file_size(from);
	if (length && length <= BIGGEST_PATCH && (text = malloc(length + 1)))
		good = file_read(from, text, length);
	file_close(from);
	if (!good)
	{
		free(text);
		return 0;
	}
	text[length] = 0;
	if (!patch_take(&one, text, length, 0))
		return 0;
	more = appended(&one);
	if ((bigger = realloc(*data, *size + more)))
		*data = bigger;
	memset(&xbe, 0, sizeof(xbe));
	xbe.data = *data;
	xbe.size = *size;
	xbe.room = *size + more;
	good = bigger && one.names == 1 && !one.aside && put_in(&xbe, &one, 0, 1, 0, 0, &all) == FITS && !all.missing;
	*size = xbe.size;
	/* (it keeps what it did, without what was there before) */
	while (xbe.count)
		free(xbe.steps[--xbe.count].old);
	free(xbe.steps);
	patch_free(&one);
	return good;
}

static int count_one(void *with, const char *name, const unzip_entry *entry)
{
	*(int *)with += wanted(name) && entry->size && entry->size <= BIGGEST_PATCH;
	return 1;
}

int patches_count(const char *path)
{
	file zip = file_open(path);
	int count = 0;

	if (!zip)
		return 0;
	unzip_list(zip, count_one, &count);
	file_close(zip);
	return count;
}
