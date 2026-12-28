/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0 */

#include "patches.h"
#include "sha256.h"
#include "unzip.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* in the game's folder: which switches are on */
#define PATCHES_NOTE "proteus-patches.txt"
/* the name its xbe has while the original is in use */
#define PATCHES_XBE "patched.xbe"

enum
{
	CONTAINERS = 256, TITLES = 4, CRCS = 8, HEAD = 1024,
	BIGGEST_PATCH = 4 * 1024 * 1024, FILE_DEPTH = 3, GAME_DEPTH = 3,
	SURE = 8		/* so many bytes are not found somewhere by accident */
};

/* ---------- the patches folder */

typedef struct
{
	uint32_t title[TITLES];
	unzip_entry where;		/* at = 0 and size = 0: a loose file */
	uint16_t from;			/* which container */
	uint8_t is_pf, bad;
	uint32_t disc;			/* the version its maker says it is for, 0 if they do not */
	char region[24];
	char name[PATCH_NAME], kind[24], author[PATCH_AUTHOR];
	uint32_t key;			/* of its file's name, for the note */
} patch_file;

static patch_file files[PATCH_FILES];
static char containers[CONTAINERS][PATH_SIZE];		/* a .zip, or a loose file */
static int file_count, container_count;

static char *copy(char *to, int size, const char *from, int length)
{
	if (length < 0 || length > size - 1)
		length = size - 1;
	snprintf(to, size, "%.*s", length, from);
	for (length = (int)strlen(to); length && to[length - 1] == ' '; length--)
		to[length - 1] = 0;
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
	return (ends_with(name, ".jmp") || ends_with(name, ".pf")) && !strstr(name, "buggy patches");
}

typedef struct { file zip; progress_call progress; } loading;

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
	to->is_pf = (uint8_t)ends_with(name, ".pf");
	if (!unzip_read(work->zip, entry, (uint8_t *)head, length))
		return 1;
	head[length] = 0;
	if (read_head(to, name, head))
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
	to->is_pf = (uint8_t)ends_with(path, ".pf");
	good = good && file_read(from, head, length);
	file_close(from);
	if (!good)
		return;
	head[length] = 0;
	if (read_head(to, path, head))
	{
		strcpy(containers[container_count++], path);
		file_count++;
	}
}

static void load(const char *folder, int depth, progress_call progress)
{
	char name[PATH_SIZE], path[PATH_SIZE];
	void *state = 0;
	loading work = { 0, progress };

	while (container_count < CONTAINERS && file_count < PATCH_FILES
		&& folder_next(&state, folder, 1, name, sizeof(name)))
	{
		if (snprintf(path, sizeof(path), "%s%s%s", folder, SLASH, name) >= PATH_SIZE)
			continue;
		if (wanted(path))
			loose(path);
		else if (ends_with(name, ".zip") && (work.zip = file_open(path)))
		{
			strcpy(containers[container_count], path);
			unzip_list(work.zip, from_zip, &work);
			file_close(work.zip);
			container_count++;
		}
	}
	folder_stop(&state);
	while (depth && folder_next(&state, folder, 0, name, sizeof(name)))
		if (snprintf(path, sizeof(path), "%s%s%s", folder, SLASH, name) < PATH_SIZE)
			load(path, depth - 1, progress);
	folder_stop(&state);
}

int patches_load(const char *folder, progress_call progress)
{
	file_count = container_count = 0;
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

static int find_games(const char *folder, int depth, patch_game *games, int found, int size, progress_call progress)
{
	char name[PATH_SIZE], path[PATH_SIZE], first[PATH_SIZE] = "";
	void *state = 0;
	uint32_t title;

	while (!first[0] && folder_next(&state, folder, 1, name, sizeof(name)))
		if (image_name(name))
			strcpy(first, name);
	folder_stop(&state);
	if (snprintf(path, sizeof(path), "%s%sdefault.xbe", folder, SLASH) >= PATH_SIZE)
		return found;
	if (first[0] || file_exists(path))
	{
		/* the xbe that starts an image mostly knows its game. If not, the image does */
		title = file_exists(path) ? recomp_title(folder, "") : 0;
		if (first[0] && !title)
			title = recomp_title(folder, first);
		return add_game(games, found, size, title, folder, first);
	}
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
	int i, good, length = snprintf(line, sizeof(line), "PPG1 %08X\n", (unsigned)titles_key());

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
	snprintf(head, sizeof(head), "PPG1 %08X", (unsigned)titles_key());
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

enum { SEARCH, OFFSET, APPEND, MEDIA, REGION };

typedef struct
{
	int what, off;			/* off: its maker left it off */
	uint32_t at, length, count;
	const uint8_t *find, *put;
	const char *label;
	int label_length;
} record;

typedef struct
{
	char *text;
	record *all;
	int count, room, crcs, bad;
	int elsewhere, more, memory;	/* what its notes say: for another xbe, needs other files too, 128 MB */
	char target[32], link[PATCH_LINK];
	uint32_t crc[CRCS];
	char about[PATCH_ABOUT];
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

static void read_notes(patch *to, const char *from, int length)
{
	char plain[1024], small[1024];
	int i, size = 0, count = 0, tag = 0, others = 0, ours;
	const char *at, *name;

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
	ours = strstr(small, "default.xbe") != 0;
	for (at = small; (at = strstr(at, ".xbe")); at += 4)
	{
		for (name = at; name > small && name[-1] != ' ' && name[-1] != '(' && name[-1] != '\\'; name--)
			;
		if (name < at && (at - name != 7 || memcmp(name, "default", 7)) && !others++)
			copy(to->target, sizeof(to->target), name, (int)(at - name) + 4);
	}
	read_link(to, from, length);
	to->elsewhere = strstr(small, "not default.xbe") || strstr(small, "not patch default.xbe") || (others && !ours);
	to->more = others || strstr(small, "download") || strstr(small, "config file");
	to->memory = strstr(small, "128") != 0;
}

static void read_jmp(patch *to, char *text)
{
	char *line, *label = "", *value, *sign, *mark;
	int length, label_length = 0, heads = 0, off = 0, size;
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
			continue;
		}
		sign = memchr(line, ':', length);
		if (!(one = add_record(to, sign ? OFFSET : SEARCH)))
			return;
		one->off = off;
		one->label = label;
		one->label_length = label_length;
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

static int is_xbe(const char *part, int length, const char *name)
{
	return length == (int)strlen(name) && same_letters(part, name, length);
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

static int patch_read(patch *to, const patch_file *from)
{
	uint32_t length;

	memset(to, 0, sizeof(*to));
	if (!(to->text = read_patch(from, &length)))
		return 0;
	if (from->is_pf)
		read_pf(to, to->text);
	else
		read_jmp(to, (uint8_t)to->text[0] == 0xEF && length > 3 ? to->text + 3 : to->text);
	if (!to->bad && to->count)
		return 1;
	patch_free(to);
	return 0;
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

static int put_in(body *xbe, const patch *from, uint32_t crc, const extras *also, int owner)
{
	uint32_t at, next, hits, field, certificate, longest = 0;
	int i, found = 0, missing = 0, loose_ones = 0, version = 0;
	uint8_t four[4];

	xbe->clash = -1;
	for (i = 0; i < from->crcs; i++)
		if (from->crc[i] == crc)
			version = 1;
	for (i = 0; !version && i < from->count; i++)
	{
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

		if (!is_on(one, also))
			continue;
		switch (one->what)
		{
		case APPEND:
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
		case MEDIA:
		case REGION:
			certificate = number(xbe->data + 0x118) - number(xbe->data + 0x104);
			field = certificate + (one->what == MEDIA ? 0x9C : 0xA0);
			if (certificate > 0x10000 || field + 4 > xbe->size)
				return FITS_NOT;
			four[0] = (uint8_t)one->at, four[1] = (uint8_t)(one->at >> 8);
			four[2] = (uint8_t)(one->at >> 16), four[3] = (uint8_t)(one->at >> 24);
			if (!change(xbe, field, four, 4, owner))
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
				found++;
			else
				missing++;
			break;
		}
	}
	/* (some have a part for each version of the game. But a scrap of it is not that patch) */
	if (missing && found <= missing)
		return FITS_NOT;
	return missing ? FITS_PARTLY : FITS;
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

static int note_path(const patch_sheet *sheet, char *path)
{
	return snprintf(path, PATH_SIZE, "%s%s" PATCHES_NOTE, sheet->install.folder, SLASH) < PATH_SIZE;
}

/* turns the switches the note names on, and says what the xbe of then was */
static int read_note(patch_sheet *sheet, uint32_t *files_then)
{
	char path[PATH_SIZE], text[4096], *at = text, *line, *bar;
	uint32_t size, key, hash[8];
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
	if (!line || length < 80 || eights(line, length, 0, &size, 1) != 1 || !size
		|| eights(line + 9, length - 9, 0, hash, 8) != 8)
		return 0;
	sheet->custom.patch[0].result_size = size;
	eights(line + 80, length - 80, 0, files_then, 1);
	for (i = 0; i < 32; i++)
		sheet->custom.patch[0].result_hash[i] = (uint8_t)(hash[i / 4] >> (24 - i % 4 * 8));
	while ((line = next_line(&at, &length)) && length)
	{
		line[length] = 0;
		if (!(bar = strchr(line, '|')) || eights(line, 8, 0, &key, 1) != 1)
			break;
		for (i = found = 0; i < sheet->fit; i++)
			if (files[sheet->row[i].file].key == key && (bar[1] ? sheet->row[i].parent >= 0
				&& !strcmp(sheet->row[i].label, bar + 1) : sheet->row[i].parent < 0))
				sheet->row[i].on = found = 1;
		all = all && found;
	}
	return all;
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
	length += snprintf(text + length, sizeof(text) - length, " %08X\n", (unsigned)files_now);
	for (i = 0; i < sheet->rows && length < (int)sizeof(text); i++)
		if (sheet->row[i].on && (sheet->row[i].parent < 0 || sheet->row[sheet->row[i].parent].on))
			length += snprintf(text + length, sizeof(text) - length, "%08X|%s\n",
				(unsigned)files[sheet->row[i].file].key, sheet->row[i].parent < 0 ? "" : sheet->row[i].label);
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

/* the player's own xbe, with room behind it */
static int open_body(body *xbe, const patch_sheet *sheet, uint32_t more, progress_call progress)
{
	memset(xbe, 0, sizeof(*xbe));
	return recomp_own(&sheet->install, more, &xbe->data, &xbe->size, &xbe->room, progress);
}

static void close_body(body *xbe)
{
	take_out(xbe, 0, 0);
	free(xbe->steps);
	free(xbe->data);
}

static uint32_t appended(const patch *one)
{
	uint32_t all = 0;
	int i;

	for (i = 0; i < one->count; i++)
		all += one->all[i].what == APPEND ? one->all[i].length : 0;
	return all;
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
	strcpy(row->about, from->about);
	strcpy(row->label, one->kind);
	/* "misc" says nothing */
	if (same_letters(one->kind, "misc", 4) && !one->kind[4])
	{
		if (from->about[0] && strlen(from->about) < 32)
			copy(row->label, sizeof(row->label), from->about, -1);
		else if (from->all[0].label_length)
			copy(row->label, sizeof(row->label), from->all[0].label, from->all[0].label_length);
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
		if (strstr(label, "http"))
			continue;
		for (j = parent + 1; j < sheet->rows && strcmp(sheet->row[j].label, label); j++)
			;
		if (j < sheet->rows || small++ == 6)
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

/* why it is not one to switch on. one: 0 if it could not be read */
static void left_out(patch_row *row, int which, const patch *one, int fits)
{
	const patch_file *from = &files[which];
	char region[32] = "", disc[12] = "";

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
	else if (one->elsewhere)
		snprintf(row->about, sizeof(row->about), "for %s, another file of it", one->target[0] ? one->target : "another xbe");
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
	return strstr(one->kind, "480") ? 0 : strstr(one->kind, "720") ? 1
		: same_letters(one->kind, "wide", 4) || strstr(one->kind, "21x9") ? 2 : 3;
}

int patches_open(const patch_game *game, patch_sheet *sheet, progress_call progress)
{
	body xbe;
	patch one;
	static patch_row outs[PATCH_ROWS];
	char path[PATH_SIZE];
	uint32_t files_now, files_then = 0;
	int i, j, kind, fits, error, on, out = 0;

	memset(sheet, 0, sizeof(*sheet));
	copy(sheet->custom.name, sizeof(sheet->custom.name), game->name, -1);
	strcpy(sheet->custom.play, "the patched one");
	strcpy(sheet->custom.file, PATCHES_XBE);
	sheet->custom.patches = 1;
	sheet->custom.patch[0].whole = 1;
	sheet->custom.patch[0].title = game->title;
	strcpy(sheet->install.folder, game->folder);
	strcpy(sheet->install.image, game->image);
	recomp_check(&sheet->custom, &sheet->install, progress);
	if ((error = open_body(&xbe, sheet, 0, progress)))
		return error;
	sheet->crc = crc_of(xbe.data, xbe.size);
	my_version(sheet, &xbe);
	for (kind = 0; kind < 4; kind++)
		for (i = 0; i < file_count; i++)
		{
			for (j = 0; j < TITLES && files[i].title[j] != game->title; j++)
				;
			if (j == TITLES || by_kind(&files[i]) != kind)
				continue;
			if (progress)
				progress(-1, "trying the patches");
			if (!patch_read(&one, &files[i]))
			{
				sheet->unsure++;
				if (out < PATCH_ROWS)
					left_out(&outs[out++], i, 0, 0);
				continue;
			}
			if (one.elsewhere)
			{
				sheet->other++;
				if (out < PATCH_ROWS)
					left_out(&outs[out++], i, &one, 0);
				patch_free(&one);
				continue;
			}
			/* (nothing is put behind it here: that always fits) */
			for (j = 0; j < one.count; j++)
				if (one.all[j].what == APPEND)
					break;
			if (j < one.count)
			{
				body longer;

				fits = FITS_NOT;
				if (!open_body(&longer, sheet, appended(&one), 0))
				{
					fits = put_in(&longer, &one, sheet->crc, 0, i);
					close_body(&longer);
				}
			}
			else
			{
				uint32_t size = xbe.size;

				fits = put_in(&xbe, &one, sheet->crc, 0, i);
				take_out(&xbe, 0, size);
			}
			if (fits == FITS || fits == FITS_PARTLY)
				add_rows(sheet, i, &one, fits);
			else if (fits == FITS_NOT)
				sheet->other++;
			else
				sheet->unsure++;
			if (fits != FITS && fits != FITS_PARTLY && out < PATCH_ROWS)
				left_out(&outs[out++], i, &one, fits);
			patch_free(&one);
		}
	close_body(&xbe);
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
	on = read_note(sheet, &files_then);
	sheet->extras = extra_files(sheet, path, &files_now) != 0;
	recomp_check(&sheet->custom, &sheet->install, progress);
	for (i = j = 0; i < sheet->rows; i++)
		j += sheet->row[i].on;
	/* (the note says so, but is it?) */
	if (j)
		sheet->changed = !on || sheet->install.state != INSTALL_READY || !sheet->install.on
			|| files_now != files_then;
	else	/* one without its note, from a power cut: all off takes it out */
		sheet->changed = sheet->install.state == INSTALL_READY || sheet->install.state == INSTALL_OLD;
	return RECOMP_OK;
}

int patches_apply(patch_sheet *sheet, char *why, int size, progress_call progress)
{
	recomp_patch *made = &sheet->custom.patch[0];
	patch *parts = calloc(PATCH_ROWS, sizeof(*parts));
	char path[PATH_SIZE], extra[PATH_SIZE];
	uint32_t more = 0, files_now;
	body xbe;
	extras also;
	sha256 hash;
	int i, j, count = 0, error = RECOMP_OK, fits, before, others;

	why[0] = 0;
	memset(&xbe, 0, sizeof(xbe));
	if (!parts)
		return RECOMP_NO_MEMORY;
	for (i = 0; !error && i < sheet->rows; i++)
	{
		if (sheet->row[i].parent >= 0 || !sheet->row[i].on)
			continue;
		count++;
		if (!patch_read(&parts[i], &files[sheet->row[i].file]))
			error = RECOMP_BAD_PATCH;
		else
			more += appended(&parts[i]);
	}
	if (!error && count)
	{
		error = open_body(&xbe, sheet, more, progress);
		if (!error && crc_of(xbe.data, xbe.size) != sheet->crc)
			error = RECOMP_WRONG_GAME;
		for (i = 0; !error && i < sheet->rows; i++)
		{
			if (sheet->row[i].parent >= 0 || !sheet->row[i].on)
				continue;
			also.count = 0;
			for (j = i + 1; j < sheet->rows && sheet->row[j].parent == i; j++)
				if (sheet->row[j].on)
					also.label[also.count++] = sheet->row[j].label;
			fits = put_in(&xbe, &parts[i], sheet->crc, &also, i);
			/* it fitted alone: then another one was there first */
			if (fits != FITS && !(fits == FITS_PARTLY && sheet->row[i].partly))
			{
				error = PATCHES_CLASH;
				/* the one in the way, or the only one it can be */
				for (j = others = 0, before = -1; j < i; j++)
					if (sheet->row[j].parent < 0 && sheet->row[j].on)
					{
						before = j;
						others++;
					}
				j = xbe.clash < 0 ? before : xbe.clash;
				if (xbe.clash < 0 && others > 1)
					snprintf(why, size, "%.30s does not go with the others that are on", sheet->row[i].label);
				else if (j >= 0)
					snprintf(why, size, "%.30s and %.30s do not go together", sheet->row[j].label, sheet->row[i].label);
				else
					snprintf(why, size, "%.40s does not go in with all its parts", sheet->row[i].label);
			}
		}
	}
	if (!error && count)
	{
		made->files = extra_files(sheet, extra, &files_now);
		made->data = xbe.data;
		made->result_size = xbe.size;
		sha256_begin(&hash);
		sha256_add(&hash, xbe.data, xbe.size);
		sha256_end(&hash, made->result_hash);
		sheet->install.patch = 0;
		error = recomp_build(&sheet->custom, &sheet->install, progress);
		if (!error)
			error = recomp_use(&sheet->custom, &sheet->install, 1, progress);
		if (!error && !write_note(sheet, files_now))
			error = RECOMP_CANT_WRITE;
		made->data = 0;
		made->files = 0;
	}
	else if (!error)
	{
		if (sheet->install.state == INSTALL_READY || sheet->install.state == INSTALL_OLD)
			error = recomp_remove(&sheet->custom, &sheet->install) ? RECOMP_OK : RECOMP_CANT_WRITE;
		else if (sheet->install.image[0])	/* what a power cut has left, if anything */
			recomp_remove(&sheet->custom, &sheet->install);
		if (!error && note_path(sheet, path) && file_exists(path) && !file_delete(path))
			error = RECOMP_CANT_WRITE;
	}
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
