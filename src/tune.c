/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

TUNE.C: the music, made while it plays: no samples, no files.

The theme is the Seikilos epitaph (Greek, 1st or 2nd century), the oldest
complete song there is: "while you live, shine". Here it is in 7/8, counted
3+2+2 like a kalamatianos. The dance after it is in hijaz. The lead changes its
sound with every phrase: he never keeps a shape for long. */
#include "tune.h"
#include <math.h>
#include <string.h>

enum { BAR = 14, STEP = 3696, TICK = 800, ECHO = STEP * 3, BARS = 60 };	/* a bar is 14 sixteenths of 77 ms */

/* a note is a letter, # or b, an octave, a dot and its length in sixteenths; - is a rest */
static const char theme[] =
	"A4.6 E5.8 | C#5.4 D5.2 E5.4 D5.4 | C#5.4 D5.2 E5.4 D5.2 C#5.2 | B4.4 A4.2 B4.4 G4.4 |"
	"A4.4 C#5.2 E5.8 | D5.2 C#5.2 D5.2 C#5.4 A4.4 | B4.6 G4.8 | A4.4 C#5.2 B4.4 D5.4 |"
	"E5.4 C#5.2 A4.4 A4.4 | A4.4 F#4.2 E4.8 | E4.6 A4.2 B4.2 C#5.2 D5.2 | E5.10 -.4 |";
static const char under[] =			/* sung below the theme the second time */
	"-.6 C#5.2 B4.2 A4.4 | A4.6 F#4.4 F#4.4 | E4.6 A4.4 A4.4 | G4.6 D4.4 B3.4 |"
	"E4.6 A4.2 B4.2 C#5.4 | F#4.6 A4.4 F#4.4 | D4.6 B3.2 D4.2 G4.4 | F#4.6 F#4.4 B4.4 |"
	"C#5.6 E4.4 E4.4 | F#4.6 D4.4 A3.4 | B3.6 E4.4 G#4.4 | A4.10 -.4 |";
static const char dance[] =
	"A4.2 C#5.2 D5.2 E5.4 E5.2 F5.2 | E5.2 D5.2 C#5.2 D5.4 C#5.2 Bb4.2 |"
	"C#5.2 Bb4.2 A4.2 Bb4.4 C#5.2 D5.2 | C#5.6 A4.4 E4.4 |"
	"A5.2 G5.2 F5.2 E5.4 F5.2 E5.2 | D5.2 E5.2 F5.2 E5.4 D5.2 C#5.2 |"
	"Bb4.2 C#5.2 D5.2 C#5.2 Bb4.2 G4.2 Bb4.2 | A4.6 A4.2 A4.2 A4.4 |";
static const char thirds[] =		/* the second bouzouki, a third below */
	"E4.2 A4.2 Bb4.2 C#5.4 C#5.2 D5.2 | C#5.2 Bb4.2 A4.2 Bb4.4 A4.2 G4.2 |"
	"A4.2 G4.2 E4.2 G4.4 A4.2 Bb4.2 | A4.6 E4.4 C#4.4 |"
	"F5.2 E5.2 D5.2 C#5.4 D5.2 C#5.2 | Bb4.2 C#5.2 D5.2 C#5.4 Bb4.2 A4.2 |"
	"G4.2 A4.2 Bb4.2 A4.2 G4.2 D4.2 G4.2 | E4.6 E4.2 E4.2 E4.4 |";
static const char deep[] =			/* under water */
	"F5.14 | D5.6 E5.4 F5.4 | D5.14 | C#5.6 E5.8 | A5.14 | G5.6 F5.4 E5.4 | D5.6 Bb4.8 | C#5.4 D5.2 E5.4 G5.4 |";

/* chords, one letter a bar: capital major, small minor; B is B flat major, h is B minor */
static const char *const chords[] = { "AGDA", "ADAGADGhADEA", "AgBAAdgA", "dgBAdFgA" };
typedef struct { const char *lead, *second; int chords, bars, key, kind; } section;
enum { INTRO, THEME, DANCE, DANCE2, DEEP, FINALE };
static const section song[] =
{
	{ 0, 0, 0, 4, 0, INTRO }, { theme, 0, 1, 12, 0, THEME }, { dance, 0, 2, 8, 0, DANCE },
	{ dance, thirds, 2, 8, 0, DANCE2 }, { deep, 0, 3, 8, 0, DEEP }, { theme, under, 1, 12, 2, FINALE },
	{ dance, thirds, 2, 8, 2, DANCE2 }
};
enum { SECTIONS = sizeof(song) / sizeof(song[0]) };

typedef struct { const char *at; int left, note, total; } reader;
typedef struct { float phase, step, level, fall, duty; int note, age, length; } voice;

static reader read[2];
static voice lead[2], arp, bass, lyre[4];
static int part, bar, step, sample, played, forced = -1, next_lyre;
static float echo[2][ECHO], kick_phase, kick, snare, hat, sea, hiss, low, dark[2];
static int echo_at, drop;
static uint32_t noise = 0x5EA1;

static float pitch(int note) { return 440.0f * powf(2.0f, (note - 69) / 12.0f) / TUNE_RATE; }

static int read_note(reader *in)	/* 1 when a new note starts at this step */
{
	static const signed char tones[] = { 9, 11, 0, 2, 4, 5, 7 };
	if (!in->at)
		return 0;
	if (in->left > 0 && --in->left)
		return 0;
	while (*in->at == ' ' || *in->at == '|')
		in->at++;
	if (!*in->at)
		return 0;
	in->note = 0;
	if (*in->at != '-')
	{
		in->note = tones[*in->at - 'A'];
		if (in->at[1] == '#') in->note++, in->at++;
		else if (in->at[1] == 'b') in->note--, in->at++;
		in->note += 12 * (in->at[1] - '0' + 1);
		in->at++;
	}
	for (in->at += 2, in->left = 0; *in->at >= '0' && *in->at <= '9'; in->at++)
		in->left = in->left * 10 + *in->at - '0';
	in->total = in->left;
	return 1;
}

static void chord(char name, int key, int *root, int *third)
{
	static const char names[] = "ABDEFGdghae";
	static const char roots[] = { 45, 46, 50, 52, 53, 43, 50, 43, 47, 45, 52 };
	const char *is = strchr(names, name);
	*root = roots[is ? is - names : 0] + key;
	*third = name >= 'a' ? 3 : 4;
}

static void strike(voice *one, int note, float level, float fall, int length)
{
	one->note = note;
	one->step = pitch(note);
	one->level = level;
	one->fall = fall;
	one->age = 0;
	one->length = length;
}

/* his seven sounds: man, lion, serpent, leopard, boar, water, tree */
static const float duties[] = { .5f, .25f, .125f, .35f, .18f, .5f, .3f };

static void new_step(void)
{
	const section *now = &song[part];
	int root, third, k, drums = now->kind != INTRO && now->kind != DEEP;
	int full = now->kind == DANCE2 || now->kind == FINALE;
	static const signed char low_line[BAR] = { 0, -1, 0, -1, 12, -1, 0, -1, 7, -1, 0, -1, 12, -1 };
	static const signed char harp[BAR] = { 0, 1, 2, 3, 4, 3, 2, 3, 4, 5, 4, 3, 2, 1 };

	if (!bar && !step)
		for (k = 0; k < 2; k++)
			read[k].at = k ? now->second : now->lead, read[k].left = 0;
	chord(chords[now->chords][bar % strlen(chords[now->chords])], now->key, &root, &third);
	for (k = 0; k < 2; k++)
	{
		if (read_note(&read[k]))
		{
			if (read[k].note)
			{
				strike(&lead[k], read[k].note + now->key, k ? .55f : 1, now->kind == DEEP ? .99998f : .99996f, read[k].total * STEP - 900);
				lead[k].duty = now->kind == DEEP ? .5f : duties[forced >= 0 ? forced % 7 : (bar / 2 + part * 3) % 7];
			}
			else
				lead[k].length = 0;
		}
		else if (full && now->kind == DANCE2 && read[k].note && lead[k].length)
			lead[k].level = k ? .5f : .9f;		/* the tremolo of the plectrum */
	}
	arp.note = root + 12;
	arp.length = third;
	arp.level = now->kind == INTRO ? .5f + bar * .12f : now->kind == DEEP ? 0 : .8f;
	if (now->kind == DEEP ? step == 0 : low_line[step] >= 0 && (now->kind != INTRO || bar >= 2))
		strike(&bass, root - 12 + (now->kind == DEEP ? 0 : low_line[step]), 1, now->kind == DEEP ? .99999f : .99990f, now->kind == DEEP ? BAR * STEP : STEP * 2 - 500);
	if (now->kind == DEEP || now->kind == INTRO || full)
	{
		int tones[6] = { 0, third, 7, 12, 12 + third, 19 };
		if (!full || !(step & 1))
			strike(&lyre[next_lyre++ & 3], root + 24 + tones[harp[step]], full ? .5f : 1, .99985f, STEP * 6);
	}
	if (now->kind == INTRO && bar == 3 && step >= 10)
		snare = .3f + (step - 10) * .15f;
	if (!drums)
		return;
	if (step == 0 || (step == 10 && now->kind != THEME) || (full && step == 4))
		kick = 1, kick_phase = 0;
	if (step == 6 || step == 10)
		snare = step == 6 ? 1 : .7f;
	if (bar == now->bars - 1 && step >= 8)
		snare = .4f + (step - 8) * .1f;
	if (!(step & 1) || (full && step % 3 == 1))
		hat = step & 3 ? .5f : .9f;
}

void tune_start(void)
{
	memset(read, 0, sizeof(read)); memset(lead, 0, sizeof(lead)); memset(lyre, 0, sizeof(lyre));
	memset(&bass, 0, sizeof(bass)); memset(&arp, 0, sizeof(arp)); memset(echo, 0, sizeof(echo));
	part = bar = step = sample = played = echo_at = drop = 0;
	kick = snare = hat = sea = hiss = low = dark[0] = dark[1] = 0;
}
void tune_shape(int shape) { forced = shape; }
int tune_loop_frames(void) { return BARS * BAR * STEP; }
int tune_bar(void) { int i, all = bar; for (i = 0; i < part; i++) all += song[i].bars; return all; }

/* a pulse without the worst of the whistling: its edges are rounded over one sample */
static float edge(float t, float dt)
{
	if (t < dt) { t /= dt; return t + t - t * t - 1; }
	if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
	return 0;
}
static float pulse(float *phase, float dt, float duty)
{
	float back;
	*phase += dt;
	if (*phase >= 1) *phase -= 1;
	back = *phase + 1 - duty;
	if (back >= 1) back -= 1;
	return (*phase < duty ? 1.0f : -1.0f) + edge(*phase, dt) - edge(back, dt) + 1 - 2 * duty;
}
static float triangle(float *phase, float dt)
{
	*phase += dt;
	if (*phase >= 1) *phase -= 1;
	/* 16 steps, like the old consoles */
	return ((int)((*phase < .5f ? *phase * 4 - 1 : 3 - *phase * 4) * 8 + 8.5f) - 8) / 8.0f;
}

void tune_render(int16_t *out, int frames)
{
	int i, k;

	for (; frames--; out += 2)
	{
		float l = 0, r = 0, dry = 0, x, wet[2], hush = song[part].kind == DEEP ? 1 : 0;

		if (!sample)
			new_step();
		if (!(played % TICK))		/* 60 times a second: everything that bends */
		{
			static const char order[3] = { 0, 1, 2 };
			int tone = order[played / TICK % 3], add = tone == 0 ? 0 : tone == 1 ? arp.length : 7;
			arp.step = pitch(arp.note + add);
			for (k = 0; k < 2; k++)
			{
				float shake = lead[k].age > 9000 ? sinf(lead[k].age * (6.283f * 5.6f / TUNE_RATE)) * .22f : 0;
				float slide = lead[k].age < 1600 && song[part].kind != DEEP ? -.7f * (1 - lead[k].age / 1600.0f) : 0;
				lead[k].step = 440.0f * powf(2.0f, (lead[k].note + shake + slide - 69) / 12.0f) / TUNE_RATE;
			}
			sea = hush * (.5f + .5f * sinf(played * (6.283f / (BAR * STEP * 2)) - 1.57f));
		}
		for (k = 0; k < 2; k++)
			if (lead[k].length)
			{
				float level = lead[k].level * (lead[k].age < 60 ? lead[k].age / 60.0f : 1);
				float left = lead[k].length - lead[k].age;
				if (left < 400) level *= left / 400;
				if (hush) x = triangle(&lead[k].phase, lead[k].step) * 1.5f;
				else x = pulse(&lead[k].phase, lead[k].step, lead[k].duty);
				x *= level * .19f;
				l += x * (k ? .55f : 1); r += x * (k ? 1.1f : .85f); dry += x;
				if (lead[k].level > .45f * (k ? .5f : 1)) lead[k].level *= lead[k].fall;
				if (++lead[k].age >= lead[k].length) lead[k].length = 0;
			}
		x = arp.level > 0 ? pulse(&arp.phase, arp.step, .25f) * arp.level * .055f : 0;
		l += x * .5f; r += x * 1.1f;
		if (bass.length)
		{
			float left = bass.length - bass.age;
			x = triangle(&bass.phase, bass.step) * bass.level * .30f * (left < 300 ? left / 300 : 1);
			l += x; r += x;
			bass.level *= bass.fall;
			if (++bass.age >= bass.length) bass.length = 0;
		}
		for (i = 0; i < 4; i++)
			if (lyre[i].length)
			{
				float left = lyre[i].length - lyre[i].age;
				x = pulse(&lyre[i].phase, lyre[i].step, .12f) * lyre[i].level * .075f * (left < 300 ? left / 300 : 1);
				l += x * (i & 1 ? 1.2f : .6f); r += x * (i & 1 ? .6f : 1.2f); dry += x * .6f;
				lyre[i].level *= lyre[i].fall;
				if (++lyre[i].age >= lyre[i].length) lyre[i].length = 0;
			}
		noise ^= noise << 13; noise ^= noise >> 17; noise ^= noise << 5;
		x = (int32_t)noise / 2147483648.0f;
		hiss += (x - hiss) * .35f;
		low += (x - low) * .035f;
		if (kick > .001f)
		{
			float hit = sinf(kick_phase * 6.283f) * kick * .5f;
			kick_phase += (45 + 170 * kick * kick * kick) / TUNE_RATE;
			kick *= .99972f; l += hit; r += hit;
		}
		if (snare > .001f) { float hit = hiss * snare * .24f; snare *= .99955f; l += hit; r += hit * .9f; }
		if (hat > .001f) { float hit = (x - hiss) * hat * .05f; hat *= .9985f; l += hit * .7f; r += hit; }
		x = low * (sea * .55f); l += x; r += x;

		wet[0] = echo[0][echo_at]; wet[1] = echo[1][echo_at];	/* left, right, left */
		dark[0] += (wet[1] - dark[0]) * .45f; dark[1] += (wet[0] - dark[1]) * .45f;
		echo[0][echo_at] = dry * .55f + dark[0] * .42f;
		echo[1][echo_at] = dark[1] * .8f;
		if (++echo_at == ECHO) echo_at = 0;
		l += wet[0] * .6f; r += wet[1] * .8f;

		l = l * 1.25f; r = r * 1.25f;
		l = l / (1 + fabsf(l) * .35f); r = r / (1 + fabsf(r) * .35f);
		out[0] = (int16_t)(fminf(fmaxf(l, -1), 1) * 32000);
		out[1] = (int16_t)(fminf(fmaxf(r, -1), 1) * 32000);

		played++;
		if (++sample == STEP)
		{
			sample = 0;
			if (++step == BAR)
			{
				step = 0;
				if (++bar == song[part].bars)
				{
					bar = 0;
					part = (part + 1) % SECTIONS;
				}
			}
		}
	}
}
