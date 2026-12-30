/* SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0

PROTEUS.C: all of it cut out of flat paper. His shapes are 39 points each, in
the same order, so he can turn from any of them into any other. */

#include "proteus.h"

#include <math.h>
#include <string.h>

enum { MAW = 0x6B2A2A, SWELL = 10, SWELL_STEPS = 14, LINE = (SWELL - 1) * SWELL_STEPS + 1, SEAL_POINTS = 22 };

const proteus proteus_shapes[SHAPES] =
{
	{	/* man */
		{224,169,47}, {78,140,147}, {30,21,18},
		{
			{84,246,0}, {50,240,0}, {34,226,0}, {52,198,0}, {80,164,0}, {76,140,0},	/* nose */
			{82,110,0}, {98,74,0}, {122,44,0}, {152,20,0}, {190,6,0}, {230,2,0}, {270,6,0}, {306,18,0}, {336,36,0}, {356,50,0}, {370,60,0}, {380,66,0}, {390,70,0}, {400,74,0},	/* crest */
			{60,620,0}, {60,560,0}, {70,500,0}, {90,460,0}, {100,430,0}, {108,410,0}, {112,396,0}, {114,384,0}, {112,370,0}, {106,354,0},	/* throat */
			{100,338,0}, {84,316,0}, {80,295,0},	/* chin */
			{90,285,0}, {106,284,0}, {126,287,1}, {108,281,0}, {92,280,0}, {77,268,0},	/* mouth */
		},
		{
			{196,40,140,17,-0.16,-20,1,0}, {238,66,170,19,-0.02,-26,1,0}, {238,102,150,18,0.2,-22,1,0},
			{300,112,130,18,0.5,-18,1,0}, {268,146,130,17,0.62,-16,1,0}, {324,188,130,17,1,-14,1,0},
			{276,208,130,17,1.12,-12,1,0}, {300,296,150,18,1.3,-10,1,0}, {256,300,130,16,1.25,-10,1,0},
			{330,376,110,16,1.4,-8,1,0}, {276,392,100,15,1.35,-8,1,0}, {290,34,90,14,0.3,-10,1,0},
		},
		{78,238,22,8,-0.3,3,1,0}, {126,182,0},
		{ { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} }, { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} } },
		{84,312,214,268,1.2},
		{ {204,186,0}, {220,174,0}, {238,186,0}, {234,214,0}, {218,236,0}, {206,220,0} },
		{ { {90,130,1}, {100,96,0}, {124,62,0}, {138,58,1}, {116,96,0}, {106,130,0} },
		  { {118,220,1}, {148,220,0}, {184,206,0}, {190,214,1}, {156,236,0}, {126,234,0} },
		  { {48,224,1}, {60,202,0}, {82,174,0}, {88,184,1}, {74,210,0}, {58,232,0} } },
		{44,-30}
	},
	{	/* lion */
		{168,194,176}, {217,161,58}, {30,21,18},
		{
			{38,226,0}, {22,196,1}, {30,170,0}, {62,150,0}, {100,130,0}, {122,100,0},	/* nose */
			{116,66,1}, {150,84,1}, {140,34,1}, {180,60,1}, {182,2,1}, {222,36,1}, {236,-30,1}, {262,10,1}, {290,-50,1}, {310,-10,1}, {340,-70,1}, {360,-70,0}, {380,-70,0}, {400,-60,0},	/* crest */
			{170,620,0}, {170,560,0}, {190,510,1}, {150,488,1}, {180,462,1}, {128,444,1}, {156,410,1}, {98,402,1}, {120,378,1}, {94,366,0},	/* throat */
			{72,352,0}, {54,330,0}, {58,306,1},	/* chin */
			{100,314,0}, {142,298,0}, {175,264,1}, {150,242,0}, {110,234,0}, {68,238,1},	/* mouth */
		},
		{
			{206,78,66,15,-0.55,-6,1,0}, {242,108,94,18,-0.5,-8,1,0}, {268,154,106,19,-0.32,-8,1,0},
			{284,208,110,20,-0.1,-6,1,0}, {284,264,112,20,0.12,6,1,0}, {270,322,116,19,0.36,8,1,0},
			{238,372,112,18,0.62,10,1,0}, {196,388,84,15,0.9,8,1,0}, {276,34,56,14,-0.4,-4,1,0},
			{314,430,70,16,0.8,6,1,0}, {320,100,60,14,-0.5,-5,1,0}, {318,372,60,14,0.5,5,1,0},
		},
		{42,190,26,9,-0.24,3,1,0}, {140,160,0.05},
		{ { {70,240,1}, {90,236,1}, {84,250,0}, {82,266,1} }, { {74,310,1}, {94,313,1}, {86,300,0}, {80,284,1} } },
		{62,330,182,366,1},
		{ {172,112,0}, {170,84,0}, {190,68,0}, {212,82,0}, {214,108,0}, {192,120,0} },
		{ { {46,176,1}, {70,160,0}, {104,142,0}, {110,152,1}, {84,170,0}, {56,188,0} },
		  { {54,214,1}, {84,208,0}, {116,212,0}, {124,222,1}, {92,224,0}, {62,224,0} },
		  { {178,212,1}, {200,208,0}, {216,232,0}, {208,272,1}, {204,240,0}, {192,222,0} } },
		{44,-34}
	},
	{	/* serpent */
		{211,195,90}, {127,166,110}, {30,21,18},
		{
			{30,234,0}, {6,214,1}, {22,186,0}, {70,160,0}, {118,142,0}, {160,132,0},	/* nose */
			{200,132,0}, {232,144,0}, {262,164,0}, {282,192,0}, {292,226,0}, {294,262,0}, {288,300,0}, {278,330,0}, {268,360,0}, {264,392,0}, {270,420,0}, {300,450,0}, {350,470,0}, {400,480,0},	/* crest */
			{196,620,0}, {180,560,0}, {170,520,0}, {166,480,0}, {168,440,0}, {176,404,0}, {186,374,0}, {194,350,0}, {190,330,0}, {168,320,0},	/* throat */
			{110,326,0}, {56,320,0}, {24,298,1},	/* chin */
			{80,294,0}, {130,288,0}, {175,264,1}, {150,246,0}, {110,238,0}, {66,234,1},	/* mouth */
		},
		{
			{206,158,30,20,0.5,0,0.1,0}, {236,176,30,21,0.7,0,0.1,0}, {258,206,30,22,1.2,0,0.1,0},
			{266,242,30,22,1.6,0,0.1,0}, {262,280,30,22,1.8,0,0.1,0}, {250,316,30,21,1.9,0,0.1,0},
			{238,350,30,21,1.8,0,0.1,0}, {230,384,30,21,1.5,0,0.1,0}, {228,410,26,18,1.5,0,0.1,0},
			{230,420,30,20,1.5,0,0.1,0}, {174,148,24,14,0.1,0,0.1,0}, {240,440,30,20,1.4,0,0.1,0},
		},
		{34,202,20,8,-0.4,2,1,0}, {136,180,0.05},
		{ { {44,236,1}, {62,234,1}, {60,256,0}, {64,284,1} }, { {96,238,1}, {110,239,1}, {108,250,0}, {110,266,1} } },
		{54,312,180,322,1},
		{ {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0} },
		{ { {40,196,1}, {76,170,0}, {112,154,0}, {116,164,1}, {84,182,0}, {52,204,0} },
		  { {40,224,1}, {76,220,0}, {120,224,0}, {136,234,1}, {100,232,0}, {62,230,0} },
		  { {40,304,1}, {80,302,0}, {130,298,0}, {150,304,1}, {110,314,0}, {66,312,0} } },
		{16,14}
	},
	{	/* leopard */
		{187,166,186}, {227,178,60}, {30,21,18},
		{
			{46,228,0}, {32,200,1}, {42,174,0}, {74,156,0}, {104,130,0}, {128,104,0},	/* nose */
			{130,70,1}, {140,44,0}, {164,38,0}, {188,54,0}, {200,84,1}, {214,60,1}, {236,54,0}, {256,72,0}, {262,100,1}, {290,108,0}, {320,120,0}, {350,132,0}, {376,142,0}, {400,150,0},	/* crest */
			{150,620,0}, {150,560,0}, {156,520,0}, {162,480,0}, {164,450,0}, {162,426,0}, {156,402,0}, {140,384,0}, {118,372,0}, {94,362,0},	/* throat */
			{76,350,0}, {60,330,0}, {64,306,1},	/* chin */
			{106,312,0}, {146,296,0}, {175,264,1}, {150,244,0}, {110,236,0}, {72,240,1},	/* mouth */
		},
		{
			{216,128,30,26,0.3,0,0,1}, {254,146,36,30,0.9,0,0,1}, {206,176,28,24,0.4,0,0,1},
			{300,150,36,30,0.2,0,0,1}, {246,196,36,31,1.1,0,0,1}, {300,204,40,34,0.6,0,0,1},
			{214,236,32,28,0.2,0,0,1}, {270,250,40,34,0.3,0,0,1}, {226,294,36,31,1,0,0,1},
			{312,274,38,33,1.2,0,0,1}, {276,316,42,35,0.5,0,0,1}, {214,350,36,30,0.8,0,0,1},
		},
		{48,192,26,9,-0.3,3,1,0}, {138,164,0.05},
		{ { {76,240,1}, {94,237,1}, {90,252,0}, {88,268,1} }, { {80,310,1}, {98,312,1}, {94,300,0}, {88,286,1} } },
		{66,332,180,368,1},
		{ {142,80,0}, {144,62,0}, {158,54,0}, {172,62,0}, {176,82,0}, {158,90,0} },
		{ { {54,184,1}, {78,166,0}, {108,148,0}, {114,158,1}, {92,176,0}, {64,194,0} },
		  { {62,218,1}, {90,210,0}, {118,214,0}, {126,226,1}, {94,226,0}, {68,228,0} },
		  { {178,212,1}, {200,208,0}, {216,232,0}, {208,272,1}, {204,240,0}, {192,222,0} } },
		{44,-34}
	},
	{	/* boar */
		{143,180,196}, {192,85,47}, {30,21,18},
		{
			{8,234,1}, {0,202,0}, {8,170,1}, {60,160,0}, {110,138,0}, {142,108,0},	/* nose */
			{148,58,1}, {186,92,1}, {196,30,1}, {222,72,1}, {240,8,1}, {264,52,1}, {290,-10,1}, {306,34,1}, {340,-40,1}, {350,-70,0}, {360,-70,0}, {370,-70,0}, {380,-70,0}, {400,-60,0},	/* crest */
			{190,620,0}, {190,560,0}, {194,520,0}, {198,480,0}, {196,450,0}, {186,424,0}, {170,400,0}, {150,380,0}, {126,364,0}, {104,352,0},	/* throat */
			{82,344,0}, {50,328,0}, {48,302,1},	/* chin */
			{100,308,0}, {144,296,0}, {175,264,1}, {140,246,0}, {90,240,0}, {40,238,1},	/* mouth */
		},
		{
			{210,94,60,12,-1.06,3,1,0}, {244,102,70,13,-1,3,1,0}, {280,112,80,14,-1,4,1,0},
			{314,130,80,15,-1,4,1,0}, {226,372,104,18,1.1,-10,1,0}, {266,366,120,19,1.2,-10,1,0},
			{306,360,130,19,1.25,-10,1,0}, {188,140,44,13,1.2,-4,1,0}, {330,250,80,16,1,-6,1,0},
			{196,420,60,12,1,-6,1,0}, {250,460,60,12,1,-6,1,0}, {292,226,70,14,1,-6,1,0},
		},
		{20,196,24,13,1.5,0,0,0}, {150,180,0.05},
		{ { {68,322,1}, {98,320,1}, {90,262,0}, {62,222,1} }, { {118,312,1}, {136,304,1}, {128,286,0}, {118,268,1} } },
		{58,326,186,376,1},
		{ {174,140,0}, {176,104,0}, {206,62,1}, {218,104,0}, {214,138,0}, {192,150,0} },
		{ { {36,178,1}, {76,170,0}, {116,152,0}, {122,164,1}, {84,182,0}, {42,192,0} },
		  { {40,220,1}, {84,212,0}, {124,220,0}, {132,234,1}, {90,234,0}, {46,232,0} },
		  { {178,212,1}, {200,208,0}, {216,232,0}, {208,272,1}, {204,240,0}, {192,222,0} } },
		{44,-34}
	},
	{	/* water */
		{228,195,142}, {169,203,198}, {43,96,104},
		{
			{72,256,1}, {56,222,0}, {22,216,1}, {4,182,0}, {8,150,0}, {20,120,0},	/* nose */
			{40,90,0}, {70,62,0}, {104,44,0}, {144,30,0}, {184,22,0}, {224,18,0}, {262,14,0}, {300,6,0}, {340,0,0}, {360,-4,0}, {370,-6,0}, {380,-8,0}, {390,-10,0}, {400,-10,0},	/* crest */
			{40,620,0}, {40,560,0}, {40,500,0}, {36,460,0}, {30,434,0}, {26,416,0}, {22,398,1}, {64,390,0}, {84,372,0}, {84,350,0},	/* throat */
			{78,336,0}, {70,326,0}, {58,314,1},	/* chin */
			{110,322,0}, {150,302,0}, {175,264,1}, {158,230,0}, {124,212,0}, {90,222,0},	/* mouth */
		},
		{
			{214,66,232,22,-0.1,-22,1,0}, {244,108,192,22,-0.1,-20,1,0}, {270,154,150,20,-0.08,-14,1,0},
			{280,196,110,18,-0.04,-10,1,0}, {276,242,110,18,0,8,1,0}, {268,288,130,20,-0.12,10,1,0},
			{256,332,170,22,-0.12,14,1,0}, {236,376,200,22,-0.1,14,1,0}, {60,120,60,12,-0.95,-9,1,0},
			{320,410,90,16,-0.1,8,1,0}, {120,70,60,12,-0.5,-6,1,0}, {200,420,90,14,-0.1,8,1,0},
		},
		{38,188,18,8,-0.6,2,1,0}, {126,162,-0.02},
		{ { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} }, { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} } },
		{72,328,180,362,1},
		{ {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0} },
		{ { {44,164,1}, {64,114,0}, {106,72,0}, {114,80,1}, {78,122,0}, {56,164,0} },
		  { {172,212,1}, {200,206,0}, {220,234,0}, {210,284,1}, {206,242,0}, {188,222,0} },
		  { {70,200,1}, {92,192,0}, {114,198,0}, {118,206,1}, {94,204,0}, {76,206,0} } },
		{36,-28}
	},
	{	/* tree */
		{227,154,98}, {127,160,75}, {30,21,18},
		{
			{62,232,1}, {92,204,0}, {58,194,1}, {18,178,0}, {2,138,0}, {28,104,0},	/* nose */
			{20,64,0}, {40,42,0}, {66,34,0}, {78,6,0}, {104,-12,0}, {130,-30,0}, {160,-50,0}, {200,-70,0}, {240,-70,0}, {280,-70,0}, {320,-70,0}, {350,-70,0}, {380,-70,0}, {400,-60,0},	/* crest */
			{60,620,0}, {60,560,0}, {40,500,1}, {90,470,0}, {124,448,0}, {142,426,0}, {150,406,0}, {150,388,0}, {144,370,0}, {126,358,0},	/* throat */
			{104,350,0}, {80,334,0}, {86,306,1},	/* chin */
			{116,304,0}, {146,296,0}, {175,264,1}, {144,246,0}, {118,242,0}, {92,240,1},	/* mouth */
		},
		{
			{62,133,52,26,-0.65,0,1,0}, {82,72,52,25,-0.55,0,1,0}, {146,76,58,27,-0.52,0,1,0},
			{114,122,52,25,-0.6,0,1,0}, {176,20,52,25,-0.45,0,1,0}, {225,42,56,27,-0.55,0,1,0},
			{196,112,56,27,-0.5,0,1,0}, {296,28,58,28,-0.45,0,1,0}, {310,104,58,27,-0.5,0,1,0},
			{252,104,56,27,-0.5,0,1,0}, {214,370,150,14,1.62,-8,1,0}, {262,330,190,14,1.58,-10,1,0},
		},
		{82,222,16,7,0.1,1,1,0}, {150,186,0.05},
		{ { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} }, { {100,284,1}, {100,284,1}, {100,284,1}, {100,284,1} } },
		{88,326,180,362,1},
		{ {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0}, {210,250,0} },
		{ { {98,218,1}, {118,212,0}, {140,218,0}, {136,230,1}, {116,226,0}, {100,226,0} },
		  { {176,250,1}, {188,244,0}, {194,320,0}, {192,400,1}, {180,400,0}, {182,320,0} },
		  { {236,220,1}, {248,214,0}, {252,310,0}, {256,410,1}, {244,410,0}, {242,310,0} } },
		{40,-28}
	},};

static const corner eye[] = { {-29,8,1}, {-12,-9,0}, {8,-13,0}, {31,-9,1}, {16,8,0}, {-6,12,0} };
static const corner lid[] = { {-31,5,1}, {-14,-13,0}, {8,-18,0}, {34,-12,1}, {8,-11,0}, {-12,-6,0} };
static const corner brows[3][6] =
{
	{ {-36,-14,1}, {-24,-34,0}, {4,-40,0}, {20,-30,1}, {0,-26,0}, {-20,-20,0} },
	{ {-8,-26,1}, {12,-42,0}, {34,-40,0}, {48,-24,1}, {30,-28,0}, {12,-24,0} },
	{ {18,-27,1}, {36,-38,0}, {54,-32,0}, {64,-14,1}, {48,-24,0}, {34,-26,0} }
};
static const corner laughs[3][4] =
{
	{ {40,-10,1}, {56,-14,0}, {70,-12,1}, {56,-9,0} },
	{ {40,-2,1}, {56,-1,0}, {68,5,1}, {54,4,0} },
	{ {36,6,1}, {50,11,0}, {58,20,1}, {46,16,0} }
};

/* joints of the hands that hold him. Both arms come in from the right */
static const struct { stroke arm[3], palm[2], fingers[4][4], thumb[3]; } both_hands[2] =
{
	{
		{ {690,392,40}, {640,374,32}, {604,362,25} }, { {604,362,27}, {584,354,33} },
		{
			{ {578,332,12}, {540,320,12}, {506,322,11}, {484,336,9} },
			{ {570,350,12}, {530,342,12}, {494,347,11}, {472,361,9} },
			{ {570,370,12}, {532,366,12}, {498,372,11}, {478,385,9} },
			{ {578,386,11}, {546,388,11}, {518,394,10}, {502,404,8} }
		},
		{ {592,334,13}, {580,306,12}, {560,288,10} }
	},
	{
		{ {690,40,38}, {646,74,30}, {618,96,24} }, { {618,96,26}, {602,112,31} },
		{
			{ {588,92,12}, {556,86,12}, {526,98,11}, {512,114,9} },
			{ {582,110,12}, {548,108,12}, {520,124,11}, {508,142,9} },
			{ {586,130,12}, {556,134,12}, {530,150,11}, {520,168,9} },
			{ {600,144,11}, {574,154,11}, {554,170,10}, {546,186,8} }
		},
		{ {618,124,12}, {612,152,12}, {598,174,10} }
	}
};

/* lying down, and with its head up */
static const corner seals[2][SEAL_POINTS] =
{
	{ {-6,-27,0}, {0,-35,0}, {12,-41,0}, {25,-39,0}, {36,-34,0}, {48,-34,0}, {62,-31,0}, {78,-21,0}, {94,-11,0},
	  {112,-14,1}, {106,-5,0}, {116,2,1}, {92,3,0}, {60,4,0}, {40,3,0}, {26,-3,0}, {8,4,1}, {5,-1,0}, {12,-9,0},
	  {9,-14,0}, {4,-18,0}, {-3,-20,0} },
	{ {-2,-66,0}, {5,-75,0}, {18,-81,0}, {31,-77,0}, {38,-64,0}, {43,-50,0}, {55,-36,0}, {75,-22,0}, {92,-11,0},
	  {112,-14,1}, {106,-5,0}, {116,2,1}, {92,3,0}, {60,4,0}, {40,3,0}, {28,-3,0}, {8,4,1}, {5,-1,0}, {16,-16,0},
	  {18,-34,0}, {14,-50,0}, {3,-59,0} }
};

/* from the top of the screen down beside the menu, and out under his chin */
static const stroke swell[SWELL] =
{
	{372,-70,0}, {358,50,0}, {352,120,0}, {350,190,0}, {354,250,0}, {370,304,0}, {406,346,0}, {470,372,0},
	{560,382,0}, {680,384,0}
};
static stroke still[LINE], line[LINE];

/* ---------- helpers */

static uint32_t color_of(const float *from)
{
	return (uint32_t)(from[0] + 0.5f) << 16 | (uint32_t)(from[1] + 0.5f) << 8 | (uint32_t)(from[2] + 0.5f);
}

static point place(float x, float y)
{
	point at = { 654 - (330 - x) * 0.92f, 392 - (414 - y) * 0.92f };

	return at;
}

static float off_x, off_y;		/* where his head is */

static void placed(const point *points, int count, uint32_t color)
{
	int i;

	for (i = 0; i < count; i++)
	{
		point at = place(points[i].x, points[i].y);

		shape_point(at.x + off_x, at.y + off_y);
	}
	shape_fill(color);
}

static void patch(const corner *points, int count, int steps, uint32_t color)
{
	point line[64];

	placed(line, outline(points, count, steps, line), color);
}

/* a slash of the knife (tip 1) or a round spot (tip 0) */
static int cut(float x, float y, float length, float width, float angle, float bend, float tip, point *out)
{
	static float round[24][2], sharp[24];
	float c = cosf(angle), s = sinf(angle);
	int i;

	if (!round[0][0])
		for (i = 0; i < 24; i++)
		{
			round[i][0] = cosf(i * 6.2831853f / 24);
			round[i][1] = i % 12 ? sinf(i * 6.2831853f / 24) : 0;
			sharp[i] = i % 12 ? powf(1 - fabsf(round[i][0]), 0.8f) * (i < 12 ? 1 : -1) : 0;
		}
	for (i = 0; i < 24; i++)
	{
		float u = round[i][0], v = round[i][1] + (sharp[i] - round[i][1]) * tip, across, along;

		if (tip < 0.98f)
			v *= 1 + 0.12f * sinf(i * 0.7853982f + x) * (1 - tip);
		along = u * length * 0.5f;
		across = v * width * 0.5f + bend * (1 - u * u);
		out[i].x = x + along * c - across * s;
		out[i].y = y + along * s + across * c;
	}
	return 24;
}

static void placed_cut(float x, float y, float length, float width, float angle, float bend, float tip, uint32_t color)
{
	point out[24];

	placed(out, cut(x, y, length, width, angle, bend, tip, out), color);
}

void proteus_between(const proteus *a, const proteus *b, float t, proteus *out)
{
	const float *from = (const float *)a, *to = (const float *)b;
	float *result = (float *)out;
	unsigned i;

	for (i = 0; i < sizeof(proteus) / sizeof(float); i++)
		result[i] = from[i] + (to[i] - from[i]) * t;
}

uint32_t proteus_ground(const proteus *him) { return color_of(him->ground); }

/* ---------- him */

static corner middle(const corner *a, const corner *b, float t)
{
	corner at = { a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, 0 };

	return at;
}

static void near_eye(const proteus *him, const corner *points, int count, float open, uint32_t color)
{
	point line[40];
	float c = cosf(him->eye[2]) * 0.95f, s = sinf(him->eye[2]) * 0.95f;
	int i, n = outline(points, count, 5, line);

	for (i = 0; i < n; i++)
	{
		float x = line[i].x, y = line[i].y * open;

		line[i].x = him->eye[0] + x * c - y * s;
		line[i].y = him->eye[1] + x * s + y * c;
	}
	placed(line, n, color);
}

void head(const proteus *him, float dx, float dy, float look_x, float look_y, float open_eye)
{
	uint32_t ground = color_of(him->ground), body = color_of(him->body), accent = color_of(him->accent);
	uint32_t tone = mix(body, ground, 0.27f), light = mix(body, ground, 0.2f), shade = mix(accent, body, 0.45f);
	const corner *m = him->line + 33;
	corner whole[41], inside[6], a, b;
	point points[41 * 8], ear[36], at;
	float left = 9999, right = -9999, x = 0, y = 0, closed;
	int i, k, n;

	off_x = dx;
	off_y = dy;
	inside[0] = middle(m, m + 1, 0.55f);
	inside[1] = middle(m + 1, m + 2, 0.2f);
	inside[2] = m[2];
	inside[3] = middle(m + 3, m + 2, 0.2f);
	inside[4] = middle(m + 4, m + 3, 0.55f);
	a = middle(m + 4, m + 3, 0.8f);
	b = middle(m, m + 1, 0.8f);
	inside[5] = middle(&a, &b, 0.5f);
	patch(inside, 6, 6, MAW);

	memcpy(whole, him->line, 20 * sizeof(corner));
	whole[20].x = 400, whole[20].y = 620, whole[20].corner = 0;
	whole[21].x = him->line[20].x + 20, whole[21].y = 640, whole[21].corner = 0;
	memcpy(whole + 22, him->line + 20, 19 * sizeof(corner));
	placed(points, outline(whole, 41, 8, points), body);
	for (i = 0; i < 3; i++)
		patch(him->lights[i], 6, 6, light);
	for (i = 0; i < 12; i++)
	{
		const float *c = him->cuts[i];

		placed_cut(c[0], c[1], c[2], c[3], c[4], c[5], c[6], accent);
		if (c[7] > 0.05f)
		{
			placed_cut(c[0] + c[2] * 0.08f, c[1] + c[3] * 0.1f, c[2] * 0.56f * c[7], c[3] * 0.56f * c[7], c[4], c[5], c[6], body);
			placed_cut(c[0] + c[2] * 0.42f, c[1] + c[3] * 0.3f, c[2] * 0.4f * c[7], 7 * c[7], c[4] + 0.6f, 0, 1, body);
		}
		else if (c[2] > 60)
			placed_cut(c[0] + c[2] * 0.05f, c[1] + c[3] * 0.22f, c[2] * 0.8f, c[3] * 0.34f, c[4], c[5], 1, shade);
	}
	n = outline(him->ear, 6, 6, ear);
	for (i = 0; i < n; i++)
	{
		x += ear[i].x / n;
		y += ear[i].y / n;
		left = ear[i].x < left ? ear[i].x : left;
		right = ear[i].x > right ? ear[i].x : right;
	}
	for (k = 0; k < 3 && right - left > 6; k++)
	{
		static const float sizes[3] = { 1.14f, 1, 0.6f };
		point ring[36];

		for (i = 0; i < n; i++)
		{
			ring[i].x = x + (ear[i].x - x) * sizes[k] + (k == 2);
			ring[i].y = y + (ear[i].y - y) * sizes[k] + (k == 2) * 2;
		}
		placed(ring, n, k == 1 ? tone : body);
	}
	placed_cut(him->nostril[0], him->nostril[1], him->nostril[2], him->nostril[3], him->nostril[4], him->nostril[5],
		him->nostril[6], him->nostril[0] < 60 ? ground : tone);
	closed = (him->beard[4] - 1) * 5;
	if (closed > 0.05f)
		placed_cut(141, 281, 46 * closed, 5.5f, -0.12f, 7, 1, FOAM);
	for (i = 0; i < 2; i++)
		if (fabsf(him->teeth[i][0].x - him->teeth[i][1].x) > 3)
			patch(him->teeth[i], 4, 6, FOAM);
	near_eye(him, eye, 6, open_eye, FOAM);
	if (open_eye > 0.4f)
	{
		at = place(him->eye[0] + 2, him->eye[1] - 1);
		disc(at.x + dx + look_x, at.y + dy + look_y, 8.6f, INK);
	}
	near_eye(him, lid, 6, 1, body);
	for (i = 0; i < 3; i++)
	{
		near_eye(him, brows[i], 6, 1, FOAM);
		near_eye(him, laughs[i], 4, 1, FOAM);
	}
}

/* ---------- the line */

void sway(float phase)
{
	int i;

	if (!still[LINE - 1].x)
		curve(swell, SWELL, SWELL_STEPS, still);
	for (i = 0; i < LINE; i++)
	{
		line[i].x = still[i].x + 1.6f * sinf(still[i].y / 31 + phase);
		line[i].y = still[i].y + 1.6f * sinf(still[i].x / 37 - phase);
	}
}

void sheet(void)
{
	int i;

	rectangle(0, 0, 330, HEIGHT, SHEET);
	for (i = 0; i < LINE; i++)
		shape_point(line[i].x, line[i].y);
	shape_point(680, 500);
	shape_point(330, 500);
	shape_point(330, -80);
	shape_fill(SHEET);
	rectangle(0, 424, WIDTH, HEIGHT, BAND);
}

static float line_at(float y)
{
	float left = WIDTH;
	int i;

	for (i = 0; i < LINE; i++)
		if (fabsf(still[i].y - y) < 8 && still[i].x < left)
			left = still[i].x;
	return left + 3;
}

void slot(float top, float bottom, uint32_t color)
{
	shape_point(-4, top + 1);
	shape_point(180, top);
	shape_point(line_at(top), top + 1);
	shape_point(line_at((top + bottom) / 2), (top + bottom) / 2);
	shape_point(line_at(bottom), bottom);
	shape_point(150, bottom + 1);
	shape_point(-4, bottom);
	shape_fill(color);
}

static void lock(const stroke *path, int count, uint32_t dark)
{
	ribbon(path, count, 0, 0, 1, 2, dark);
	ribbon(path, count, 0, 0, 1, 0, FOAM_SHADE);
	ribbon(path, count, -0.18f, -0.22f, 0.66f, 0, FOAM);
}

/* eight locks fall from his jaw onto the line and run up along it. The one in
front goes all the way to the top */
void beard(const proteus *him)
{
	static const int ends[8] = { 4, 24, 40, 52, 58, 64, 70, 76 };
	const float *b = him->beard;
	uint32_t dark = color_of(him->body);
	point from = place(b[0], b[1]), to = place(b[2], b[3]);
	stroke path[40], out[40 * 4];
	int i, j;

	for (i = 7; i >= 0; i--)
	{
		float t = i / 7.0f, x = from.x + (to.x - from.x) * t + off_x, w;
		float y = from.y + (to.y - from.y) * t + off_y + 6 * sinf(3.1415927f * t);
		int land = 70, end, length, step, n = 0;

		for (j = 71; j < LINE - 2; j++)
			if (fabsf(line[j].x - x + 8) < fabsf(line[land].x - x + 8))
				land = j;
		land = land < 74 + i ? 74 + i : land;
		end = ends[i] < land - 12 ? ends[i] : land - 12;
		length = land - end;
		w = 0.55f + 0.45f * (line[land].y - y) / 40;
		w = (10.5f + 2 * sinf(i * 2.1f)) * b[4] * (w < 1 ? w : 1);
		path[n].x = x + 4, path[n].y = y - 8, path[n++].w = 0;
		path[n].x = x - 1, path[n].y = y + (line[land].y - y) * 0.25f, path[n++].w = w * 0.7f;
		path[n].x = x + (line[land].x - x) * 0.35f - 4, path[n].y = y + (line[land].y - y) * 0.62f, path[n++].w = w;
		step = length > 12 ? 6 : 3;
		for (j = 4; j <= length; j += step)
		{
			float u = (float)j / length, off = (3 + i * 0.8f) * (1 - u * 0.6f);
			const stroke *q = &line[land - j], *r = q - 1;
			float rx = r->x - q->x, ry = r->y - q->y, size = sqrtf(rx * rx + ry * ry);

			path[n].x = q->x - ry / size * off;
			path[n].y = q->y + rx / size * off;
			path[n++].w = (u < 1 ? w * 0.72f * powf(1 - u, 0.7f) : 0) + (j + 6 <= length ? 1.2f : 0);
		}
		lock(out, curve(path, n, 4, out), dark);
	}
}

/* when he is gone only this is left of it */
void bare_line(void)
{
	stroke path[LINE];
	int i;

	for (i = 0; i < LINE; i++)
	{
		path[i] = line[i];
		path[i].w = i && i < LINE - 1 ? 6 * powf(sinf(3.1415927f * i / (LINE - 1)), 0.6f) : 0;
	}
	lock(path, LINE, INK);
}

void drop(float x, float y, float length)
{
	corner points[4] =
	{
		{ x, y - length * 0.5f, 1 }, { x + length * 0.17f, y + length * 0.22f, 0 },
		{ x, y + length * 0.42f, 0 }, { x - length * 0.17f, y + length * 0.22f, 0 }
	};
	point line[32];
	int i, n = outline(points, 4, 8, line);

	for (i = 0; i < n; i++)
		shape_point(line[i].x, line[i].y);
	shape_fill(SHEET);
}

/* ---------- the hands */

static void tube(const stroke *joints, int count, float more, uint32_t color)
{
	stroke path[40];
	int i;

	ribbon(path, curve(joints, count, 5, path), 0, 0, 1, more, color);
	for (i = 0; i < count; i += count - 1)
		disc(joints[i].x, joints[i].y, joints[i].w + more, color);
}

static void nail(const stroke *before, const stroke *tip, float back, float length, float width)
{
	float x = tip->x - before->x, y = tip->y - before->y, size = sqrtf(x * x + y * y);
	point out[24];
	int i;

	cut(tip->x - x / size * back, tip->y - y / size * back, length, width, atan2f(y, x), 0, 0.15f, out);
	for (i = 0; i < 24; i++)
		shape_point(out[i].x, out[i].y);
	shape_fill(FOAM);
}

/* where the finger bends just before its tip */
static stroke near_tip(const stroke *joints, int count)
{
	stroke path[40];

	return path[curve(joints, count, 8, path) - 4];
}

void hands(const proteus *him, float grip, float dx, float dy)
{
	int which, i, k;

	for (which = 0; which < 2; which++)
	{
		float ox = dx + (which ? him->grab[0] : 6), oy = dy + (which ? him->grab[1] : 0);
		stroke joints[4], before;

#define MOVED(from, count) \
		for (k = 0; k < count; k++) \
			joints[k] = from[k], joints[k].x += ox, joints[k].y += oy

		for (i = 3; i >= 0; i--)
		{
			const stroke *finger = both_hands[which].fingers[i];
			float hold = grip * 4 - i, open;

			hold = hold < 0 ? 0 : hold > 1 ? 1 : hold;
			open = (1 - hold) * (which ? 0.5f : -0.55f);
			for (k = 0; k < 4; k++)
			{
				float x = finger[k].x - finger[0].x, y = finger[k].y - finger[0].y;
				float c = cosf(open * k / 3), s = sinf(open * k / 3);

				joints[k].x = finger[0].x + x * c - y * s - (1 - hold) * k * 3 + ox;
				joints[k].y = finger[0].y + x * s + y * c + oy;
				joints[k].w = finger[k].w;
			}
			tube(joints, 4, 2.2f, INK);
			tube(joints, 4, 0, HANDS);
			before = near_tip(joints, 4);
			nail(&before, joints + 3, 1, 13, 9);
		}
		MOVED(both_hands[which].arm, 3);
		tube(joints, 3, 0, HANDS);
		MOVED(both_hands[which].palm, 2);
		tube(joints, 2, 0, HANDS);
		MOVED(both_hands[which].thumb, 3);
		{
			/* (its dark edge starts outside the palm) */
			stroke path[40];
			int n = curve(joints, 3, 8, path);

			ribbon(path + 4, n - 4, 0, 0, 1, 2.2f, INK);
			disc(joints[2].x, joints[2].y, joints[2].w + 2.2f, INK);
		}
		tube(joints, 3, 0, HANDS);
		before = near_tip(joints, 3);
		nail(&before, joints + 2, 0, 14, 10);
#undef MOVED
	}
}

/* ---------- a seal, and the name */

void seal(float x, float y, float size, float up)
{
	corner points[SEAL_POINTS];
	point line[SEAL_POINTS * 5];
	int i, n;

	for (i = 0; i < SEAL_POINTS; i++)
	{
		points[i] = middle(&seals[0][i], &seals[1][i], up);
		points[i].corner = seals[0][i].corner;
	}
	n = outline(points, SEAL_POINTS, 5, line);
	for (i = 0; i < n; i++)
		shape_point(x + line[i].x * size, y + line[i].y * size);
	shape_fill(FOAM);
	disc(x + (13 + 4 * up) * size, y + (-32 - 39 * up) * size, 3.6f * size, SHEET);
}

/* written with a broad pen, held at an angle */
static void pen(float x, float y, float size, const stroke *points, int count)
{
	/* half of the nib, long side and short side */
	static const float nib[4][2] =
	{
		{ 13.62f + 3.11f, -9.32f + 4.54f }, { 13.62f - 3.11f, -9.32f - 4.54f },
		{ -13.62f - 3.11f, 9.32f - 4.54f }, { -13.62f + 3.11f, 9.32f + 4.54f }
	};
	stroke path[9 * 12];
	int i, k, n = curve(points, count, 12, path);

	for (i = 0; i + 1 < n; i++)
	{
		/* what the nib covers going from one point to the next: four sides, all
		turned the same way, and the nib itself */
		float ax = x + path[i].x * size, ay = y + path[i].y * size;
		float bx = x + path[i + 1].x * size, by = y + path[i + 1].y * size;
		point all[8], hull[17];
		int j, count_hull = 0, side;

		for (k = 0; k < 4; k++)
		{
			all[k].x = ax + nib[k][0] * size, all[k].y = ay + nib[k][1] * size;
			all[k + 4].x = bx + nib[k][0] * size, all[k + 4].y = by + nib[k][1] * size;
		}
		for (k = 1; k < 8; k++)
			for (j = k; j && (all[j].x < all[j - 1].x || (all[j].x == all[j - 1].x && all[j].y < all[j - 1].y)); j--)
			{
				point swap = all[j];
				all[j] = all[j - 1];
				all[j - 1] = swap;
			}
		for (side = 0; side < 2; side++)
		{
			int bottom = count_hull;

			for (k = 0; k < 8; k++)
			{
				point p = all[side ? 7 - k : k];

				while (count_hull > bottom + 1
					&& (hull[count_hull - 1].x - hull[count_hull - 2].x) * (p.y - hull[count_hull - 2].y)
					- (hull[count_hull - 1].y - hull[count_hull - 2].y) * (p.x - hull[count_hull - 2].x) <= 0)
					count_hull--;
				hull[count_hull++] = p;
			}
			count_hull--;
		}
		for (k = 0; k < count_hull; k++)
			shape_point(hull[k].x, hull[k].y);
		shape_fill(FOAM);
	}
}

/* every letter from its own left side. wide: where the next one begins */
typedef struct { char letter; int wide, count; struct { int count; stroke points[9]; } strokes[2]; } letter;

static const letter letters[] =
{
	{ 'p', 106, 2, { { 6, { {12,2,0}, {19,30,0}, {20,90,0}, {16,120,0}, {4,133,0}, {-14,140,0} } },
		{ 7, { {18,22,0}, {44,0,0}, {74,10,0}, {84,46,0}, {68,86,0}, {40,98,0}, {22,88,0} } } } },
	{ 'r', 62, 2, { { 3, { {4,4,0}, {12,24,0}, {13,100,0} } }, { 3, { {13,38,0}, {34,8,0}, {56,4,0} } } } },
	{ 'o', 116, 0, { { 0 } } },
	{ 't', 74, 2, { { 5, { {24,-44,0}, {20,20,0}, {20,70,0}, {34,98,0}, {60,86,0} } }, { 2, { {-6,10,0}, {56,4,0} } } } },
	{ 'e', 94, 1, { { 9, { {14,54,0}, {52,48,0}, {66,28,0}, {46,2,0}, {20,14,0}, {8,48,0}, {20,84,0}, {46,100,0}, {74,82,0} } } } },
	{ 'u', 108, 2, { { 6, { {2,4,0}, {10,24,0}, {10,70,0}, {30,98,0}, {58,84,0}, {70,56,0} } },
		{ 4, { {70,4,0}, {70,70,0}, {76,96,0}, {88,94,0} } } } },
	{ 's', 80, 1, { { 8, { {66,14,0}, {42,2,0}, {20,18,0}, {30,42,0}, {54,60,0}, {58,84,0}, {34,100,0}, {4,90,0} } } } },
	{ 'n', 106, 2, { { 3, { {2,4,0}, {11,24,0}, {12,100,0} } },
		{ 6, { {12,40,0}, {34,8,0}, {58,6,0}, {69,32,0}, {70,76,0}, {86,96,0} } } } },
	{ 'm', 164, 2, { { 3, { {2,4,0}, {11,24,0}, {12,100,0} } },
		{ 9, { {12,40,0}, {32,8,0}, {54,8,0}, {63,34,0}, {64,100,0}, {64,40,0}, {86,8,0}, {110,8,0}, {120,34,0} } } } },
	{ 'a', 104, 2, { { 8, { {68,20,0}, {50,2,0}, {24,10,0}, {8,46,0}, {14,84,0}, {34,99,0}, {56,84,0}, {68,56,0} } },
		{ 4, { {70,2,0}, {69,70,0}, {76,96,0}, {90,94,0} } } } },
	{ 'd', 104, 2, { { 8, { {68,20,0}, {50,2,0}, {24,10,0}, {8,46,0}, {14,84,0}, {34,99,0}, {56,84,0}, {68,56,0} } },
		{ 5, { {64,-50,0}, {70,-24,0}, {69,70,0}, {76,96,0}, {90,94,0} } } } },
	{ 'h', 106, 2, { { 3, { {2,-50,0}, {11,-24,0}, {12,100,0} } },
		{ 6, { {12,40,0}, {34,8,0}, {58,6,0}, {69,32,0}, {70,76,0}, {86,96,0} } } } }
};

/* the o in every name is his eye */
void name_eye(float x, float y, float size)
{
	point points[30];
	int i, k, n;

	for (i = 0; i < 40; i++)
	{
		float turn = i * 0.15707963f;

		shape_point(x + (50 + 54 * cosf(turn) * (1 + 0.04f * sinf(turn))) * size, y + (50 + 54 * sinf(turn)) * size);
	}
	shape_fill(EYE);
	for (k = 0; k < 2; k++)
	{
		n = outline(k ? lid : eye, 6, 5, points);
		for (i = 0; i < n; i++)
			shape_point(x + (48 + points[i].x * 1.42f) * size, y + (54 + points[i].y * 1.75f) * size);
		shape_fill(k ? EYE : INK);
		if (!k)
		{
			disc(x + 49 * size, y + 53 * size, 17 * size, AMBER);
			disc(x + 49 * size, y + 53 * size, 7.5f * size, INK);
		}
	}
}

/* the last leg of the m does not fit in its stroke: it goes on by itself */
static void write_name(float x, float y, float size, const char *name)
{
	static const stroke leg[] = { {120,34,0}, {121,76,0}, {136,96,0} };
	unsigned i;
	int k;

	for (; *name; name++)
		for (i = 0; i < sizeof(letters) / sizeof(letters[0]); i++)
			if (letters[i].letter == *name)
			{
				for (k = 0; k < letters[i].count; k++)
					pen(x, y, size, letters[i].strokes[k].points, letters[i].strokes[k].count);
				if (*name == 'm')
					pen(x, y, size, leg, 3);
				if (*name == 'o')
					name_eye(x, y, size);
				x += letters[i].wide * size;
			}
}

/* a star with four points, the light in both of the pictures */
static void star(float x, float y, float size, uint32_t color)
{
	int i;

	for (i = 0; i < 8; i++)
		shape_point(x + cosf(i * 0.7853982f) * size * (i & 1 ? 0.3f : 1), y + sinf(i * 0.7853982f) * size * (i & 1 ? 0.3f : 1));
	shape_fill(color);
}

static void four(float x, float y, float size, uint32_t color, float ax, float ay, float bx, float by, float cx, float cy, float dx, float dy)
{
	shape_point(x + ax * size, y + ay * size);
	shape_point(x + bx * size, y + by * size);
	shape_point(x + cx * size, y + cy * size);
	shape_point(x + dx * size, y + dy * size);
	shape_fill(color);
}

/* nomad: his tent in the dunes, and the eye is the moon. All of it in 256 x 256 */
void emblem_nomad(float x, float y, float size)
{
	static const corner dune[2][7] =
	{
		{ {-20,196,0}, {40,176,0}, {110,190,0}, {190,164,0}, {276,186,0}, {276,300,1}, {-20,300,1} },
		{ {-20,222,0}, {60,206,0}, {150,226,0}, {220,204,0}, {276,214,0}, {276,300,1}, {-20,300,1} }
	};
	point points[56];
	int i, k, n;

	name_eye(x + 126 * size, y + 22 * size, 0.86f * size);
	star(x + 46 * size, y + 46 * size, 9 * size, FOAM);
	star(x + 84 * size, y + 92 * size, 6 * size, FOAM);
	star(x + 30 * size, y + 112 * size, 5 * size, FOAM);
	for (k = 0; k < 2; k++)
	{
		if (k)
		{
			/* dark side, light side, the way in, the two poles */
			four(x, y, size, FOAM_SHADE, 112, 118, 214, 218, 126, 226, 112, 118);
			four(x, y, size, FOAM, 112, 118, 126, 226, 26, 214, 112, 118);
			four(x, y, size, INK, 112, 130, 104, 224, 70, 219, 112, 130);
			four(x, y, size, INK, 109, 122, 122, 98, 126, 100, 114, 122);
			four(x, y, size, INK, 110, 122, 100, 98, 104, 96, 115, 120);
		}
		n = outline(dune[k], 7, 7, points);
		for (i = 0; i < n; i++)
			shape_point(x + points[i].x * size, y + points[i].y * size);
		shape_fill(k ? BAND : INSET);
	}
}

/* pharos: the lighthouse, and the eye is the lamp */
void emblem_pharos(float x, float y, float size, float turn)
{
	int i, k;

	/* two beams, they open and close like they go round */
	for (k = 0; k < 2; k++)
	{
		float way = k ? 1 : -1, wide = 26 + 14 * cosf(turn);

		shape_point(x + 128 * size, y + 76 * size);
		shape_point(x + (128 + way * 190) * size, y + (76 - wide - 16 * way * sinf(turn)) * size);
		shape_point(x + (128 + way * 190) * size, y + (76 + wide - 16 * way * sinf(turn)) * size);
		shape_fill(mix(INSET, FOAM, 0.38f));
	}
	/* the tower: three steps, like the real one had, each with a dark side */
	four(x, y, size, INK, 104, 118, 152, 118, 156, 156, 100, 156);
	four(x, y, size, INK, 90, 156, 166, 156, 178, 226, 78, 226);
	four(x, y, size, mix(INK, INSET, 0.16f), 134, 118, 152, 118, 156, 156, 136, 156);
	four(x, y, size, mix(INK, INSET, 0.16f), 138, 156, 166, 156, 178, 226, 142, 226);
	four(x, y, size, INSET, 84, 150, 172, 150, 172, 158, 84, 158);
	four(x, y, size, INK, 92, 114, 164, 114, 164, 121, 92, 121);
	four(x, y, size, INSET, 118, 190, 138, 190, 138, 226, 118, 226);
	name_eye(x + 86 * size, y + 34 * size, 0.84f * size);
	/* the sea */
	shape_point(x - 80 * size, y + 340 * size);
	for (i = 0; i <= 26; i++)
		shape_point(x + (-80 + i * 16) * size, y + (220 + 5 * sinf(i * 1.1f + turn)) * size);
	shape_point(x + 336 * size, y + 340 * size);
	shape_fill(INK);
}

/* it never changes: drawn once, four times as big, and kept */
enum { NAME_LEFT = 40, NAME_TOP = 26, NAME_WIDE = 302, NAME_HIGH = 104, TIMES = 4 };
static uint32_t name[NAME_HIGH][NAME_WIDE];
static int name_high = NAME_HIGH;

void wordmark_make(const char *words, float size)
{
	int at, x, y, i, k;

	name_high = (int)(NAME_HIGH * size / 0.44f);
	for (at = 0; at < NAME_WIDE; at += WIDTH / TIMES)
	{
		rectangle(0, 0, WIDTH, HEIGHT, SHEET);
		write_name((16 * size / 0.44f - at) * TIMES, 32 * size / 0.44f * TIMES, size * TIMES, words);
		for (y = 0; y < NAME_HIGH; y++)
			for (x = at; x < NAME_WIDE && x < at + WIDTH / TIMES; x++)
			{
				uint32_t red = 0, green = 0, blue = 0;

				for (i = 0; i < TIMES; i++)
					for (k = 0; k < TIMES; k++)
					{
						uint32_t one = canvas[y * TIMES + i][(x - at) * TIMES + k];

						red += one >> 16;
						green += one >> 8 & 0xFF;
						blue += one & 0xFF;
					}
				name[y][x] = red / 16 << 16 | green / 16 << 8 | blue / 16;
			}
	}
}

void wordmark(int left, int top)
{
	int x, y;

	for (y = 0; y < name_high; y++)
		for (x = 0; x < NAME_WIDE; x++)
			if (name[y][x] != name[0][0])
				canvas[top + y][left + x] = name[y][x];
}
