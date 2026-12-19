/* lr_3ds_screen.h: one screen at a time, and a battle's menu driven from the top screen (see the header).
 * Places and colours: Pokémon X / Y's bottom screen (320x240), as Capsule for Windows shows it. */
#include "lr_3ds_screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*lr3ds_log)(const char* fmt, ...);
void (*lr3ds_dump)(const uint8_t* rgba, unsigned width, unsigned height);
#define LOG(...) (lr3ds_log ? lr3ds_log(__VA_ARGS__) : (void) 0)

LR3DSScreen lr3ds_screen = {.action = -1, .battleAgo = 0x7FFFFFFF};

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

/* Sun / Moon / Ultra's (F9's captures, Ultra Sun): the battle's (its big pink Attack), its moves (the rest dimmed), the
   bag (orange, its pockets' tabs), an item (Use), the team (green), one of it, the team for an item (dark) */
static int menu_of7(const uint8_t* rgba, unsigned width) {
#define AT(x, y) at(rgba, width, x, y)
	if (near(AT(280, 120), 0xFF6EAC) && near(AT(300, 105), 0xFF3EFB) && near(AT(315, 120), 0xFF5D9B)) return LR3DS_MENU_BATTLE;
	if (!near(AT(13, 224), 0x63BAFF)) return LR3DS_MENU_NONE;
	if (near(AT(40, 100), 0x3B473F) && near(AT(5, 120), 0x0C1D2A) && near(AT(25, 180), 0x0C0600)) return LR3DS_MENU_MOVES;
	if (near(AT(40, 100), 0xFFCB26) && near(AT(25, 180), 0xFF7320) && near(AT(170, 224), 0x94DE9C)) return LR3DS_MENU_ITEMS;
	if (near(AT(5, 120), 0x666666) && near(AT(315, 120), 0x666666) && near(AT(83, 35), 0xFDED00)) return LR3DS_MENU_ITEM;
	if (near(AT(160, 225), 0x414141) && near(AT(25, 180), 0x411D08) && near(AT(160, 120), 0x412B05)) return LR3DS_MENU_PICK;
	if (near(AT(280, 120), 0x10DE73) && near(AT(40, 100), 0x2CE27F) && near(AT(5, 120), 0x1AE086)) return LR3DS_MENU_TEAM;
	if (near(AT(211, 224), 0x0047A0) && near(AT(5, 120), 0xFFFF53) && near(AT(40, 100), 0xE2FF7C)) return LR3DS_MENU_MON;
#undef AT
	return LR3DS_MENU_NONE;
}

/* Omega Ruby / Alpha Sapphire's (F9's captures, Omega Ruby) */
static int menu_of_oras(const uint8_t* rgba, unsigned width) {
#define AT(x, y) at(rgba, width, x, y)
	if (near(AT(160, 113), 0xEC0001) && near(AT(160, 90), 0xEA2200) && near(AT(287, 224), 0x7BF686) && near(AT(31, 209), 0xF1CA51))
		return LR3DS_MENU_BATTLE;
	if (!near(AT(287, 224), 0x3ED2D9)) return LR3DS_MENU_NONE;
	if (near(AT(160, 30), 0xAC8F8F) && near(AT(160, 129), 0xEF2110)) return LR3DS_MENU_MOVES;
	if (near(AT(73, 67), 0xFDE548) && near(AT(247, 67), 0xFFD83B) && near(AT(310, 130), 0xFFDA56)) return LR3DS_MENU_BAG;
	if (near(AT(160, 113), 0x4CE25C) && near(AT(73, 67), 0x3BE487) && near(AT(31, 209), 0x63F0F0)) return LR3DS_MENU_MON;
	if (near(AT(31, 209), 0x6BEFEF) && near(AT(73, 67), 0xEDE8E1) && near(AT(247, 67), 0xF0EBE4)) return LR3DS_MENU_ITEM;
	if (near(AT(80, 22), 0x5CE493) && near(AT(127, 213), 0xFFFFFF) && near(AT(10, 130), 0x83BB8D)) return LR3DS_MENU_TEAM;
	if (near(AT(10, 130), 0xA0A0A0) && near(AT(10, 60), 0xC6C6C6) && near(AT(160, 113), 0xA80D0D)) return LR3DS_MENU_ITEMS;
#undef AT
	return LR3DS_MENU_NONE;
}

static int menu_of(const uint8_t* rgba, unsigned width, unsigned height) {
	if (!lr3ds_screen_scale(width, height)) return LR3DS_MENU_NONE;
	if (lr3ds_screen.gen7) return menu_of7(rgba, width);
	if (lr3ds_screen.oras) return menu_of_oras(rgba, width);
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

/* The places to tap: X / Y's, Omega Ruby / Alpha Sapphire's (Attack in the middle, the bag, run, Pokémon along the bottom) */
typedef struct {
	int attack[2], move[4][2], main[3][2] /* bag, run, Pokémon */, back[2], pocket[4][2] /* HP/PP, balls, status, battle */;
	int slot[6][2] /* a pocket's items */, team[6][2], next[2], use[2], sw[2];
} Places;
static const Places XY = {{159, 100}, {{78, 70}, {240, 70}, {78, 130}, {240, 130}}, {{43, 217}, {159, 221}, {283, 217}},
                          {291, 221}, {{84, 50}, {244, 50}, {84, 136}, {244, 136}},
                          {{80, 28}, {240, 28}, {80, 88}, {240, 88}, {80, 148}, {240, 148}},
                          {{80, 28}, {240, 28}, {80, 88}, {240, 88}, {80, 148}, {240, 148}}, {95, 210}, {130, 215}, {160, 130}};
static const Places ORAS = {{160, 113}, {{73, 67}, {247, 67}, {73, 127}, {247, 127}}, {{33, 220}, {160, 220}, {287, 220}},
                            {293, 222}, {{73, 53}, {247, 67}, {73, 123}, {247, 137}},
                            {{80, 33}, {233, 33}, {80, 93}, {233, 93}, {80, 147}, {233, 147}},
                            {{80, 22}, {240, 27}, {80, 90}, {240, 95}, {80, 152}, {240, 157}}, {93, 209}, {127, 213}, {160, 129}};
#define P (lr3ds_screen.oras ? &ORAS : &XY)

static void tap(const int p[2]) {
	LOG("battle panel: tap %d,%d on menu %d (action %d)", p[0], p[1], lr3ds_screen.menu, lr3ds_screen.action);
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
	LOG("battle panel: action %d (menu %d, one screen %d, bottom %d)", action, lr3ds_screen.menu, lr3ds_screen.single,
	    lr3ds_screen.bottom);
	lr3ds_screen.action = action;
	lr3ds_screen.step = 0;
	lr3ds_screen.wait = 0;
	lr3ds_screen.page = 0;
	lr3ds_screen.total = 0;
	lr3ds_screen.cool = 0;
	lr3ds_screen.presses = 0;
	lr3ds_screen.keys = 0;
	lr3ds_screen.keyFrames = 0;
}

static void done(void) { lr3ds_screen.action = -1; }

/* Sun / Moon / Ultra's places (Ultra Sun) */
static const int U_ATTACK[2] = {280, 120}, U_BAG[2] = {30, 175}, U_TEAM_BTN[2] = {40, 95}, U_RUN[2] = {160, 225};
static const int U_BACK[2] = {13, 224}, U_USE[2] = {180, 221}, U_SWITCH[2] = {182, 182};
static const int U_MOVE[4][2] = {{240, 48}, {240, 98}, {240, 148}, {240, 198}};
static const int U_POCKET[4][2] = {{170, 224}, {253, 224}, {211, 224}, {294, 224}}; /* HP/PP, balls, status, battle */
static const int U_SLOT[6][2] = {{83, 37}, {243, 58}, {83, 98}, {243, 120}, {83, 162}, {243, 182}};

/* A button pressed for an action (4 frames down, 4 up) */
static void press(unsigned bit) {
	lr3ds_screen.keys = 1u << bit;
	lr3ds_screen.pressCool = bit == 8 ? 40 : 12; /* (A: the next screen coming in) */
	lr3ds_screen.keyFrames = 8;
	lr3ds_screen.wait = 0;
	lr3ds_screen.presses++;
}

static void frame7(LR3DSScreen* s) {
	const int a = s->action, m = s->menu;
	if (m != s->tapped && s->tapped != -2) s->presses = 0; /* (another screen: its presses from none) */
	if (a <= 3) {
		if (m == LR3DS_MENU_BATTLE) tap(U_ATTACK);
		else if (m == LR3DS_MENU_MOVES) tap(U_MOVE[a]), done();
	} else if (a == 5) {
		if (m == LR3DS_MENU_BATTLE) tap(U_RUN), done();
		else if (m >= LR3DS_MENU_MOVES) tap(U_BACK);
	} else if (a == 4 || a == 6) {
		if (m == LR3DS_MENU_BATTLE) tap(a == 4 ? U_BAG : U_TEAM_BTN), done();
	} else if (a == LR3DS_ACT_BACK) {
		if (m >= LR3DS_MENU_MOVES) tap(U_BACK);
		done();
	} else if (a >= LR3DS_ACT_SWITCH && a < LR3DS_ACT_SWITCH + 6) {
		if (m == LR3DS_MENU_BATTLE) tap(U_TEAM_BTN);
		else if (m == LR3DS_MENU_MOVES) tap(U_BACK);
		else if (m == LR3DS_MENU_TEAM) tap(U_SLOT[a - LR3DS_ACT_SWITCH]);
		else if (m == LR3DS_MENU_MON) tap(U_SWITCH), done();
	} else if (a >= LR3DS_ACT_ITEM) {
		const int pocket = (a >> 12) & 3, index = (a >> 3) & 0x1FF, target = a & 7;
		if (m == LR3DS_MENU_BATTLE) tap(U_BAG);
		else if (m == LR3DS_MENU_MOVES) tap(U_BACK);
		else if (m == LR3DS_MENU_ITEMS) {
			/* its pocket's tab, then down the list to it (the cursor at the top), A */
			if (s->step == 0) tap(U_POCKET[pocket]), s->step = 1, s->presses = 0, s->tapped = -2;
			else if (s->presses < index) press(5), s->tapped = -2;
			else press(8), s->step = 2, s->tapped = m;
		} else if (m == LR3DS_MENU_ITEM) {
			tap(U_USE);
			if (target == 7) done();
			s->presses = 0;
		} else if (m == LR3DS_MENU_PICK && target < 6) {
			if (s->presses < target) press(5), s->tapped = -2;
			else press(8), done();
		}
	}
}

void lr3ds_screen_open(bool open, bool automatic) {
	LR3DSScreen* s = &lr3ds_screen;
	if (!s->single) open = false;
	if (open) {
		if (!s->bottom || s->closing) LOG("one screen: the touch screen's window opens (%s)", automatic ? "auto" : "asked");
		s->bottom = true, s->closing = false, s->autoOpen = automatic;
	} else if (s->bottom && !s->closing) {
		LOG("one screen: the touch screen's window closes");
		s->closing = true, s->autoOpen = false;
	}
}

void lr3ds_screen_keys(unsigned keys, unsigned last) {
	const LR3DSScreen* s = &lr3ds_screen;
	const unsigned pressed = keys & ~last;
	if (!s->single) return;
	if (pressed & (1u << 14)) lr3ds_screen_open(!s->bottom || s->closing, false);
	/* Sun / Moon / Ultra: X opens their menu, on the touch screen */
	else if ((pressed & (1u << 9)) && s->gen7 && s->action < 0 && (!s->bottom || s->closing)) lr3ds_screen_open(true, false);
}

/* The window's own frames: in and out, and closed by itself after a battle's screen it was opened for */
static void window_frame(LR3DSScreen* s) {
	if (s->bottom && !s->closing && s->fade < LR3DS_FADE) s->fade++;
	if (s->closing && --s->fade <= 0) s->fade = 0, s->bottom = false, s->closing = false;
	if (!s->single) return;
	const bool battleScreen = s->menu >= LR3DS_MENU_BAG && s->menu != LR3DS_MENU_MOVES;
	/* a battle's team / bag screen up with no panel action driving it (after a faint, or the player's own buttons) */
	if (battleScreen && s->action < 0 && s->stable >= 3 && (!s->bottom || s->closing)) lr3ds_screen_open(true, true);
	if (s->autoOpen && s->bottom && !s->closing && !battleScreen && s->stable >= 10) lr3ds_screen_open(false, true);
	/* (a panel action going on taps the screen itself: no window over the game meanwhile) */
	if (s->action >= 0 && s->bottom && s->autoOpen && !s->closing) lr3ds_screen_open(false, true);
}

void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height) {
	LR3DSScreen* s = &lr3ds_screen;
	s->menu = rgba ? menu_of(rgba, width, height) : LR3DS_MENU_NONE;
	window_frame(s);
	if (s->failFrames > 0) s->failFrames--;
	s->battleAgo = s->menu != LR3DS_MENU_NONE ? 0 : s->battleAgo < 0x7FFFFFFF ? s->battleAgo + 1 : s->battleAgo;
	s->stable = s->menu == s->lastMenu ? s->stable + 1 : 0;
	s->lastMenu = s->menu;
	if (s->tapFrames > 0) {
		s->tapFrames--;
		return;
	}
	if (s->keyFrames > 0) {
		if (--s->keyFrames < 4) s->keys = 0;
		if (s->keyFrames == 0) s->cool = s->pressCool; /* (the cursor moved, or the next screen's coming) */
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
		s->failFrames = 180, s->failMenu = s->menu;
		LOG("battle panel: action %d given up on menu %d (stable %d)", s->action, s->menu, s->stable);
		if (rgba && lr3ds_screen_scale(width, height)) {
			/* the bottom screen's points the menus are told by (X / Y's), to see what it showed instead */
			static const int pts[][2] = {{100, 100}, {200, 115}, {159, 205}, {300, 200}, {290, 220}, {298, 219}, {84, 50}, {30, 20}};
			char line[400];
			int n = 0;
			for (unsigned i = 0; i < sizeof pts / sizeof *pts && n < (int) sizeof line - 40; i++) {
				const uint8_t* p = at(rgba, width, pts[i][0], pts[i][1]);
				n += snprintf(line + n, sizeof line - n, " %d,%d=%02X%02X%02X", pts[i][0], pts[i][1], p[0], p[1], p[2]);
			}
			LOG("battle panel: the bottom screen then:%s", line);
			if (lr3ds_dump) lr3ds_dump(rgba, width, height);
		}
		done();
		return;
	}
	if (s->stable < 3) return; /* (a screen coming in) */
	if (s->gen7) {
		frame7(s);
		return;
	}
	const int a = s->action, m = s->menu;
	if (a <= 3) { /* a move */
		if (m == LR3DS_MENU_BATTLE) tap(P->attack);
		else if (m == LR3DS_MENU_MOVES) tap(P->move[a]), done();
	} else if (a <= 6) { /* the bag's, run's, Pokémon's button */
		if (m == LR3DS_MENU_BATTLE) tap(P->main[a - 4]), done();
		else if (m == LR3DS_MENU_MOVES) tap(P->back);
	} else if (a == LR3DS_ACT_BACK) {
		if (m >= LR3DS_MENU_MOVES) tap(P->back);
		done();
	} else if (a >= LR3DS_ACT_SWITCH && a < LR3DS_ACT_SWITCH + 6) { /* another creature in */
		if (m == LR3DS_MENU_BATTLE) tap(P->main[2]);
		else if (m == LR3DS_MENU_MOVES) tap(P->back);
		else if (m == LR3DS_MENU_TEAM) tap(P->team[a - LR3DS_ACT_SWITCH]);
		else if (m == LR3DS_MENU_MON) tap(P->sw), done();
	} else if (a >= LR3DS_ACT_ITEM) { /* an item: its pocket, its place in it, on which creature */
		const int pocket = (a >> 12) & 3, index = (a >> 3) & 0x1FF, target = a & 7;
		if (m == LR3DS_MENU_BATTLE) tap(P->main[0]);
		else if (m == LR3DS_MENU_MOVES) tap(P->back);
		else if (m == LR3DS_MENU_BAG) tap(P->pocket[pocket]);
		else if (m == LR3DS_MENU_ITEMS) {
			if (s->page < index / 6) tap(P->next), s->page++, s->cool = 30;
			else tap(P->slot[index % 6]);
		} else if (m == LR3DS_MENU_ITEM) {
			tap(P->use);
			if (target == 7) done();
		} else if (m == LR3DS_MENU_TEAM && target < 6) tap(P->team[target]), done();
	}
}

const uint8_t* lr3ds_screen_view(const uint8_t* rgba, unsigned width, unsigned height, unsigned* w, unsigned* h) {
	const int k = lr3ds_screen_scale(width, height);
	if (!lr3ds_screen.single || !rgba || !k) return NULL;
	*w = 400 * k;
	*h = 240 * k;
	const int f = lr3ds_screen.fade;
	/* the top screen alone: the first 240 (x k) rows */
	if (!lr3ds_screen.bottom || f <= 0) return rgba;
	const size_t need = (size_t) 400 * k * 240 * k * 4;
	if (viewSize < need) {
		uint8_t* v = realloc(view, need);
		if (!v) return NULL;
		view = v, viewSize = need;
	}
	/* the top screen dimmed (to 30 % when all there), the bottom one over it in the middle, coming in from below */
	const unsigned dim = 256 - (unsigned) (179 * f / LR3DS_FADE);
	const size_t top = (size_t) 400 * k * 240 * k * 4;
	for (size_t i = 0; i < top; i += 4) {
		view[i] = (uint8_t) (rgba[i] * dim >> 8);
		view[i + 1] = (uint8_t) (rgba[i + 1] * dim >> 8);
		view[i + 2] = (uint8_t) (rgba[i + 2] * dim >> 8);
		view[i + 3] = 255;
	}
	const int drop = 24 * k * (LR3DS_FADE - f) / LR3DS_FADE; /* (rows still below, coming in) */
	const size_t row = (size_t) 320 * k * 4;
	for (int y = drop; y < 240 * k; y++)
		memcpy(view + ((size_t) y * 400 * k + (size_t) BX * k) * 4, rgba + ((size_t) (BY * k + y - drop) * width + (size_t) BX * k) * 4, row);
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
	static bool wasDown;
	const bool press = appDown && !wasDown;
	wasDown = appDown;
	if (!s->bottom || s->closing) return false; /* (the top screen isn't one to touch) */
	/* the picture shown is the top screen's size, the window in its middle (x 40-360) */
	const double px = (appX + 32767) / 65534.0 * 400.0, py = (appY + 32767) / 65534.0 * 240.0;
	if (px < BX || px >= BX + 320) {
		if (press) lr3ds_screen_open(false, false); /* a tap on the dimmed sides closes it */
		return false;
	}
	*x = (int) (px * 65534.0 / 400.0) - 32767;
	*y = (int) ((BY + py) * 65534.0 / 480.0) - 32767;
	return appDown;
}
