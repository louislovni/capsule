/* lr_3ds_screen.h: one screen at a time, and a battle's menu driven from the top screen (see the header).
 * Places and colours: Pokémon X / Y's bottom screen (320x240), as Capsule for Windows shows it. */
#include "lr_3ds_screen.h"

#include <stdlib.h>
#include <string.h>

LR3DSScreen lr3ds_screen = {.action = -1};

static uint8_t* view;
static size_t viewSize;

/* The picture's scale: Azahar draws both screens at 1x-3x (its resolution factor: 400k x 480k); 0: not that picture */
int lr3ds_screen_scale(unsigned width, unsigned height) {
	if (!width || width % 400 || height != width / 400 * 480) return 0;
	return (int) (width / 400);
}

/* The bottom screen in the whole picture */
#define BX 40
#define BY 240

static const uint8_t* at(const uint8_t* rgba, unsigned width, int x, int y) {
	const unsigned k = width / 400; /* (a bottom screen pixel's place at any scale) */
	return rgba + ((size_t) (BY + y) * k * width + (size_t) (BX + x) * k) * 4;
}

static bool red(const uint8_t* p) { return p[0] > 130 && p[1] < 90 && p[2] < 90 && p[0] > p[1] + 70; }
static bool blue(const uint8_t* p) { return p[2] > 100 && p[2] > p[0] + 50 && p[2] > p[1] + 10; }
static bool green(const uint8_t* p) { return p[1] > 90 && p[1] > p[0] + 30 && p[1] > p[2] + 30; }

static bool near(const uint8_t* p, uint32_t rgb) {
	const int r = (int) (rgb >> 16), g = (int) (rgb >> 8 & 255), b = (int) (rgb & 255);
	return abs(p[0] - r) < 40 && abs(p[1] - g) < 40 && abs(p[2] - b) < 40;
}

static int menu_of(const uint8_t* rgba, unsigned width, unsigned height) {
	if (!lr3ds_screen_scale(width, height)) return LR3DS_MENU_NONE;
#define AT(x, y) at(rgba, width, x, y)
	/* the battle's: the big red Attack button, Run's blue, Pokémon's green */
	if (red(AT(100, 100)) && red(AT(200, 115)) && blue(AT(159, 205)) && green(AT(300, 200))) return LR3DS_MENU_BATTLE;
	/* its moves: the blue Back button in the corner, the red button gone */
	/* (its Back button dark blue: the other menus' is light) */
	if (blue(AT(300, 200)) && blue(AT(290, 220)) && !red(AT(100, 100)) && !green(AT(300, 200)) && !near(AT(298, 219), 0x65CFEE))
		return LR3DS_MENU_MOVES;
	/* the rest have the round blue Back button in the corner (F9's captures, Pokémon Y) */
	if (!near(AT(298, 219), 0x65CFEE)) return LR3DS_MENU_NONE;
	/* the bag: its four yellow pockets */
	if (near(AT(84, 50), 0xFFDA5E) && near(AT(84, 136), 0xFFDA5E) && near(AT(244, 136), 0xFED651)) return LR3DS_MENU_BAG;
	/* an item: its yellow Use button along the bottom */
	if (near(AT(30, 210), 0xFFD038) && near(AT(95, 210), 0xFFD038) && near(AT(10, 60), 0x656565)) return LR3DS_MENU_ITEM;
	/* the team (to switch, or for an item): green slots on the red */
	if (near(AT(30, 20), 0x76E16A) && near(AT(10, 60), 0xA6A6A6) && near(AT(160, 90), 0xB32020)) return LR3DS_MENU_TEAM;
	/* a pocket's items: grey on both sides, the page's arrows */
	if (near(AT(10, 130), 0x838383) && near(AT(310, 130), 0x838383) && near(AT(10, 60), 0xA6A6A6)) return LR3DS_MENU_ITEMS;
	/* a creature of it: its big green card, its buttons */
	if (near(AT(160, 60), 0x76E16A) && near(AT(30, 210), 0x5AD746)) return LR3DS_MENU_MON;
#undef AT
	return LR3DS_MENU_NONE;
}

/* The places to tap */
static const int ATTACK[2] = {159, 100};
static const int MOVE[4][2] = {{78, 70}, {240, 70}, {78, 130}, {240, 130}};
static const int MAIN[3][2] = {{43, 217}, {159, 221}, {283, 217}}; /* bag, run, Pokémon */
static const int BACK[2] = {291, 221};
static const int POCKET[4][2] = {{84, 50}, {244, 50}, {84, 136}, {244, 136}}; /* HP/PP, balls, status, battle */
static const int SLOT[6][2] = {{80, 28}, {240, 28}, {80, 88}, {240, 88}, {80, 148}, {240, 148}}; /* items, the team */
static const int NEXT_PAGE[2] = {95, 210};
static const int USE[2] = {130, 215};
static const int SWITCH[2] = {160, 130};

static void tap(const int p[2]) {
	lr3ds_screen.tapX = p[0];
	lr3ds_screen.tapY = p[1];
	lr3ds_screen.tapFrames = 8; /* 5 down, 3 up */
	lr3ds_screen.wait = 0;
	/* (then the next screen awaited: acted on once it's there and still a few frames, the one tapped not again
	   before 40 frames) */
	lr3ds_screen.tapped = lr3ds_screen.menu;
	lr3ds_screen.cool = 40;
}

void lr3ds_screen_action(int action) {
	if (action < 0) return;
	lr3ds_screen.action = action;
	lr3ds_screen.step = 0;
	lr3ds_screen.wait = 0;
	lr3ds_screen.page = 0;
	lr3ds_screen.total = 0;
	lr3ds_screen.cool = 0;
}

static void done(void) { lr3ds_screen.action = -1; }

void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height) {
	LR3DSScreen* s = &lr3ds_screen;
	s->menu = rgba ? menu_of(rgba, width, height) : LR3DS_MENU_NONE;
	s->stable = s->menu == s->lastMenu ? s->stable + 1 : 0;
	s->lastMenu = s->menu;
	if (s->tapFrames > 0) {
		s->tapFrames--;
		return;
	}
	if (s->action < 0) return;
	if (s->cool > 0) {
		s->cool--;
		s->total++;
		/* another screen come and settled: no more waiting */
		if (s->menu != s->tapped && s->stable >= 6) s->cool = 0;
		else return;
	}
	/* (given up: 3 s without a screen awaited, 15 s in all) */
	if (++s->wait > 180 || ++s->total > 900) {
		done();
		return;
	}
	if (s->stable < 3) return; /* (a screen coming in) */
	const int a = s->action, m = s->menu;
	if (a <= 3) { /* a move */
		if (m == LR3DS_MENU_BATTLE) tap(ATTACK);
		else if (m == LR3DS_MENU_MOVES) tap(MOVE[a]), done();
	} else if (a <= 6) { /* the bag's, run's, Pokémon's button */
		if (m == LR3DS_MENU_BATTLE) tap(MAIN[a - 4]), done();
		else if (m == LR3DS_MENU_MOVES) tap(BACK);
	} else if (a == LR3DS_ACT_BACK) {
		if (m >= LR3DS_MENU_MOVES) tap(BACK);
		done();
	} else if (a >= LR3DS_ACT_SWITCH && a < LR3DS_ACT_SWITCH + 6) { /* another creature in */
		if (m == LR3DS_MENU_BATTLE) tap(MAIN[2]);
		else if (m == LR3DS_MENU_MOVES) tap(BACK);
		else if (m == LR3DS_MENU_TEAM) tap(SLOT[a - LR3DS_ACT_SWITCH]);
		else if (m == LR3DS_MENU_MON) tap(SWITCH), done();
	} else if (a >= LR3DS_ACT_ITEM) { /* an item: its pocket, its place in it, on which creature */
		const int pocket = (a >> 12) & 3, index = (a >> 3) & 0x1FF, target = a & 7;
		if (m == LR3DS_MENU_BATTLE) tap(MAIN[0]);
		else if (m == LR3DS_MENU_MOVES) tap(BACK);
		else if (m == LR3DS_MENU_BAG) tap(POCKET[pocket]);
		else if (m == LR3DS_MENU_ITEMS) {
			if (s->page < index / 6) tap(NEXT_PAGE), s->page++, s->cool = 30;
			else tap(SLOT[index % 6]);
		} else if (m == LR3DS_MENU_ITEM) {
			tap(USE);
			if (target == 7) done();
		} else if (m == LR3DS_MENU_TEAM && target < 6) tap(SLOT[target]), done();
	}
}

const uint8_t* lr3ds_screen_view(const uint8_t* rgba, unsigned width, unsigned height, unsigned* w, unsigned* h) {
	const int k = lr3ds_screen_scale(width, height);
	if (!lr3ds_screen.single || !rgba || !k) return NULL;
	if (!lr3ds_screen.bottom) {
		/* the top screen: the first 240 (x k) rows */
		*w = 400 * k;
		*h = 240 * k;
		return rgba;
	}
	const size_t need = (size_t) 320 * k * 240 * k * 4;
	if (viewSize < need) {
		uint8_t* v = realloc(view, need);
		if (!v) return NULL;
		view = v, viewSize = need;
	}
	const size_t row = (size_t) 320 * k * 4;
	for (int y = 0; y < 240 * k; y++)
		memcpy(view + (size_t) y * row, rgba + ((size_t) (BY * k + y) * width + (size_t) BX * k) * 4, row);
	*w = 320 * k;
	*h = 240 * k;
	return view;
}

bool lr3ds_screen_pointer(bool appDown, int appX, int appY, int* x, int* y) {
	const LR3DSScreen* s = &lr3ds_screen;
	/* the whole picture's place of a bottom screen pixel, as libretro's pointer (-0x7FFF..0x7FFF) */
	if (s->tapFrames > 3) {
		*x = (int) ((BX + s->tapX + 0.5) * 65534.0 / 400.0) - 32767;
		*y = (int) ((BY + s->tapY + 0.5) * 65534.0 / 480.0) - 32767;
		return true;
	}
	if (s->tapFrames > 0) return false;
	if (!s->single) {
		*x = appX, *y = appY;
		return appDown;
	}
	if (!s->bottom) return false; /* (the top screen isn't one to touch) */
	/* over the bottom screen shown alone: into its place in the whole */
	const double fx = BX + (appX + 32767) / 65534.0 * 320.0, fy = BY + (appY + 32767) / 65534.0 * 240.0;
	*x = (int) (fx * 65534.0 / 400.0) - 32767;
	*y = (int) (fy * 65534.0 / 480.0) - 32767;
	return appDown;
}
