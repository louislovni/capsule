/* lr_3ds_screen.h: one screen at a time, and a battle's menu driven from the top screen (see the header).
 * Places and colours: Pokémon X / Y's bottom screen (320x240), as Capsule for Windows shows it. */
#include "lr_3ds_screen.h"
#include "lr_3ds_ui.h"
#include "lr_3ds_assist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void (*lr3ds_log)(const char* fmt, ...);
void (*lr3ds_dump)(const uint8_t* rgba, unsigned width, unsigned height);
#define LOG(...) (lr3ds_log ? lr3ds_log(__VA_ARGS__) : (void) 0)

LR3DSScreen lr3ds_screen = {.action = -1, .battleAgo = 0x7FFFFFFF};

static uint8_t* view;
/* the team, for Ultra Sun / Ultra Moon's POKéMON screen as Capsule draws it */
static LR3DSTeamMon team[6];
static int teamCount;
/* the bag's pocket shown, as the game keeps it */
static LR3DSBagItem bagItems[64];
static LR3DSDexEntry dex[403];
static int dexCount, dexSeen, dexCaught, dexSeenOf[5], dexCaughtOf[5];
static int bagCount;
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
		if (!automatic) s->autoWhy = 0;
	} else if (s->bottom && !s->closing) {
		LOG("one screen: the touch screen's window closes");
		/* the player closing the one opened for a screen of the menus: they're back on the map (an item used, a
		   screen that leaves the menus) */
		if (!automatic && s->autoOpen && s->autoWhy == 2) s->menuFlow = false, s->lastField = LR3DS_FIELD_NONE;
		s->closing = true, s->autoOpen = false;
	}
}

void lr3ds_screen_keys(unsigned keys, unsigned last) {
	const LR3DSScreen* s = &lr3ds_screen;
	const unsigned pressed = keys & ~last;
	if (!s->single) return;
	lr3ds_screen.pressedSince |= pressed;
	/* X / Y's summary: UP / DOWN go to the team's one before / after (eggs passed over), as the game does */
	if (s->field == LR3DS_FIELD_SUMMARY && (pressed & ((1u << 4) | (1u << 5))) && teamCount > 0) {
		const int d = (pressed & (1u << 5)) ? 1 : -1;
		int i = lr3ds_screen.pxSumMon;
		for (int k = 0; k < teamCount; k++) {
			i = (i + d + teamCount) % teamCount;
			if (!team[i].egg) break;
		}
		lr3ds_screen.pxSumMon = i;
	}
	if (pressed & (1u << 14)) lr3ds_screen_open(!s->bottom || s->closing, false);
}

/* The window's own frames: in and out, and closed by itself after a battle's screen it was opened for */
static void window_frame(LR3DSScreen* s) {
	if (s->bottom && !s->closing && s->fade < LR3DS_FADE) s->fade++;
	if (s->closing && --s->fade <= 0) s->fade = 0, s->bottom = false, s->closing = false;
	if (!s->single) return;
	const bool battleScreen = s->menu >= LR3DS_MENU_BAG && s->menu <= LR3DS_MENU_PICK && s->menu != LR3DS_MENU_MOVES;
	/* a battle's team / bag screen up with no panel action driving it (after a faint, or the player's own buttons) */
	if (battleScreen && s->action < 0 && s->stable >= 3 && (!s->bottom || s->closing)) lr3ds_screen_open(true, true), s->autoWhy = 1;
	if (s->autoOpen && s->autoWhy == 1 && s->bottom && !s->closing && !battleScreen && s->stable >= 10) lr3ds_screen_open(false, true);
	/* (a panel action going on taps the screen itself: no window over the game meanwhile) */
	if (s->action >= 0 && s->bottom && s->autoOpen && !s->closing) lr3ds_screen_open(false, true);
}

/* ---- Capsule's menus: Ultra Sun / Ultra Moon (the player's Ultra Sun, Europe, run headless: its X menu and save window,
   their colours, their cursors in memory) ---- */

static bool ultra(void) { return lr3ds_screen.gen7 && (lr3ds_screen.title == 0x1B5000 || lr3ds_screen.title == 0x1B5100); }

/* ---- Pokémon X / Y (the player's Y, Europe, run headless): their X menu, POKéMON screen and a Pokémon's menu, the
   cursor read from the red frame the game draws round its choice ---- */

static bool oras6(void) { return lr3ds_screen.title == 0x11C400 || lr3ds_screen.title == 0x11C500; }
/* X / Y, and Omega Ruby / Alpha Sapphire: the same screens in other colours (the player's Omega Ruby, Europe) */
static bool xy(void) { return lr3ds_screen.title == 0x55D00 || lr3ds_screen.title == 0x55E00 || oras6(); }

/* each screen's colours: X / Y's, Omega Ruby / Alpha Sapphire's */
static const struct {
	uint32_t menu[5];  /* the X menu: (2, 228), (150, 228), (300, 228), (240, 5), (159, 100) */
	uint32_t party[5]; /* the POKéMON screen's bar: (2, 228), (30, 228), (180, 228), (240, 228), (300, 228) */
	uint32_t mon[4];   /* a Pokémon's menu: (2, 228), (180, 228), Retour (300, 225), a button (300, y) */
} XY_LOOK[2] = {
	{{0x0D204B, 0x0D204B, 0xE3ECF4, 0x0C1C43, 0xD0CAC3}, {0xE0E0E0, 0x37383A, 0xE0E0E0, 0xE0E0E0, 0x30485C},
	 {0xF2F2F2, 0xF2F2F2, 0x6D88B1, 0xEBEDF0}},
	{{0x696979, 0x5C5C5C, 0xD7DFF0, 0x616161, 0xE8E8EF}, {0x18504A, 0xE0DAC5, 0x317163, 0x376B5F, 0xC2B68E},
	 {0xA0B7B4, 0xAAC5BF, 0x2F5691, 0xCACACA}},
};

/* the red of the frame in [x0, x1) x [y0, y1) */
static int reds_in(const uint8_t* rgba, unsigned width, int x0, int y0, int x1, int y1) {
	int n = 0;
	for (int y = y0; y < y1; y++)
		for (int x = x0; x < x1; x++) n += red(at(rgba, width, x, y));
	return n;
}

static const int XY_TILE_TAP[6][2] = {{80, 60}, {240, 60}, {80, 120}, {240, 120}, {80, 180}, {240, 180}};
static const int XY_SLOT_TAP[6][2] = {{79, 31}, {240, 44}, {79, 94}, {240, 107}, {79, 157}, {240, 170}};
/* a Pokémon's menu: its buttons from the bottom one (Retour) up, 30 apart */
static int xy_menu_y(int i) { return 225 - 30 * (lr3ds_screen.pxButtons - 1 - i); }

static int field_of_xy(const uint8_t* rgba, unsigned width) {
	LR3DSScreen* s = &lr3ds_screen;
	const uint32_t* LM = XY_LOOK[oras6()].menu;
	const uint32_t* LP = XY_LOOK[oras6()].party;
	const uint32_t* LN = XY_LOOK[oras6()].mon;
#define AT(x, y) at(rgba, width, x, y)
	if (near(AT(2, 228), LM[0]) && near(AT(150, 228), LM[1]) && near(AT(300, 228), LM[2]) && near(AT(240, 5), LM[3]) &&
	    near(AT(159, 100), LM[4])) {
		for (int i = 0; i < 6; i++) {
			const int x = XY_TILE_TAP[i][0], y = XY_TILE_TAP[i][1];
			/* (the frame's corners alone: the Pokédex's icon is red too) */
			if (reds_in(rgba, width, x - 80, y - 20, x - 68, y + 20) + reds_in(rgba, width, x + 68, y - 20, x + 80, y + 20) >= 30)
				s->pxCursor = i;
		}
		return LR3DS_FIELD_XMENU;
	}
	/* the Pokédex (X / Y): its pick of a dex (the Poké Ball's red over green) and its grid (cyan, the party's bar below):
	 * the touch screen beside the top screen's page */
	if (!oras6() && ((near(AT(5, 5), 0xBB0011) && near(AT(2, 228), 0x478F37) && near(AT(300, 228), 0x30485C)) ||
	                 (near(AT(5, 5), 0x00EDEF) && near(AT(160, 5), 0x00ECEE) && near(AT(300, 228), 0x30485C))))
		return LR3DS_FIELD_PANEL;
	/* Omega Ruby / Alpha Sapphire's: its pick (the PokéNav's blue) and its list (grey bar, the red side) */
	if (oras6() && ((near(AT(5, 5), 0x1A7ECF) && near(AT(160, 5), 0x0170CA) && near(AT(2, 228), 0x114AC7)) ||
	                (near(AT(5, 5), 0x434845) && near(AT(160, 5), 0x434845) && near(AT(315, 120), 0xD31E19) &&
	                 near(AT(300, 228), 0xC2B68E))))
		return LR3DS_FIELD_PANEL;
	if (near(AT(2, 228), LP[0]) && near(AT(30, 228), LP[1]) && near(AT(180, 228), LP[2]) && near(AT(240, 228), LP[3]) &&
	    near(AT(300, 228), LP[4])) {
		for (int i = 0; i < 6; i++) {
			const int x = XY_SLOT_TAP[i][0], y = XY_SLOT_TAP[i][1];
			if (reds_in(rgba, width, x - 79, y - 28, x + 79, y + 28) >= 40) s->pxCursor = i, s->pxPartySel = i;
		}
		return LR3DS_FIELD_PARTY;
	}
	if (near(AT(2, 228), LN[0]) && near(AT(180, 228), LN[1]) && near(AT(300, 225), LN[2]) && near(AT(300, 195), LN[3])) {
		int n = 1;
		while (n < 6) {
			const uint8_t* q = AT(300, 225 - 30 * n);
			const uint32_t f = LN[3];
			if (abs(q[0] - (int) (f >> 16)) + abs(q[1] - (int) ((f >> 8) & 255)) + abs(q[2] - (int) (f & 255)) > 12) break;
			n++;
		}
		s->pxButtons = n;
		for (int i = 0; i < n; i++)
			if (reds_in(rgba, width, 230, xy_menu_y(i) - 16, 320, xy_menu_y(i) + 16) >= 30) s->pxCursor = i;
		return LR3DS_FIELD_MONMENU;
	}
	/* the bag (its item's name, count and words on the top screen), an item chosen in it: beside the top screen */
	{
		static const uint32_t BAG[2][2][4] = {
			{{0xCAC08F, 0x3A3A32, 0xC0C0C0, 0xD3C78D}, {0x534F3B, 0x181815, 0x4F4F4F, 0x56564E}},  /* X / Y */
			{{0x508394, 0x024454, 0x2C4D46, 0x83AE54}, {0x21363D, 0x011C23, 0x12201D, 0xB6625A}}}; /* Omega Ruby / Alpha Sapphire */
		for (int m = 0; m < 2; m++) {
			const uint32_t* B = BAG[oras6()][m];
			if (near(AT(2, 100), B[0]) && near(AT(100, 232), B[1]) && near(AT(180, 232), B[2]) && near(AT(5, 40), B[3])) return LR3DS_FIELD_PANEL;
		}
	}
	/* a Pokémon's summary: the top screen's boxes, its name box and bar below */
	{
		static const uint32_t SUM[2][5] = {{0x5F4C43, 0x5A4439, 0x827169, 0xD8D8D8, 0x1D1D1F}, /* X / Y */
		                                   {0x296B63, 0x1D5F57, 0x2E3446, 0x21514A, 0xC2B68E}}; /* Omega Ruby / Alpha Sapphire */
		const uint32_t* S = SUM[oras6()];
		const unsigned k = width / 400;
#define TOP(x, y) (rgba + ((size_t) (y) * k * width + (size_t) (x) * k) * 4)
		if (near(TOP(5, 40), S[0]) && near(TOP(5, 175), S[1]) && near(AT(5, 25), S[2]) && near(AT(160, 232), S[3]) &&
		    near(AT(300, 232), S[4])) {
			if (s->lastField == LR3DS_FIELD_MONMENU) s->pxSumMon = s->pxPartySel;
			return LR3DS_FIELD_SUMMARY;
		}
#undef TOP
	}
#undef AT
	return LR3DS_FIELD_NONE;
}

static int field_of(const uint8_t* rgba, unsigned width, unsigned height) {
	if (!rgba || !lr3ds_screen_scale(width, height)) return LR3DS_FIELD_NONE;
	if (xy()) return field_of_xy(rgba, width);
	if (!ultra()) return LR3DS_FIELD_NONE;
#define AT(x, y) at(rgba, width, x, y)
	if (near(AT(90, 62), 0x84FF74) && near(AT(230, 62), 0xCD0112) && near(AT(230, 122), 0x0538F3) && near(AT(230, 182), 0xAB12BC) &&
	    near(AT(280, 224), 0x11B6FF))
		return LR3DS_FIELD_XMENU;
	if (near(AT(5, 5), 0x8A7B54) && near(AT(160, 5), 0x4B432C) && near(AT(5, 120), 0xDE716B) && near(AT(315, 120), 0x6B4131) &&
	    near(AT(20, 224), 0x8C8783))
		return LR3DS_FIELD_SAVE;
	/* the POKéMON screen: its green ground and slots; the bottom bar's buttons, or a question in its place */
	if (near(AT(5, 120), 0x1AE086) && near(AT(160, 140), 0x75DBCA) && near(AT(10, 110), 0x2EA550) && near(AT(315, 190), 0x00C98F)) {
		if (near(AT(160, 226), 0x86C9FF) && near(AT(250, 226), 0x5AB6FF)) return LR3DS_FIELD_PARTY;
		/* (the question's bar: past its words, which reach x 270) */
		if (near(AT(300, 226), 0x2B2919) && near(AT(310, 226), 0x2B2919) && near(AT(200, 233), 0x343423)) return LR3DS_FIELD_PROMPT;
	}
	/* the same dimmed, four buttons at the right: a Pokémon's menu, or its item's (told by its first button's word:
	   "Résumé" short, "Utiliser/Donner" long) */
	if (near(AT(5, 120), 0x084227) && near(AT(160, 140), 0x22403B) && near(AT(10, 110), 0x0E3118) && near(AT(315, 190), 0x01B5FD)) {
		int dark = 0;
		for (int y = 128; y < 145; y++)
			for (int x = 225; x < 318; x++) {
				const uint8_t* q = AT(x, y);
				dark += q[0] + q[1] + q[2] < 200;
			}
		return dark > 215 ? LR3DS_FIELD_OBJMENU : LR3DS_FIELD_MONMENU;
	}
	/* the bag: its orange stripes under the list, the back button's blue; its pocket from the top screen's colour */
	if (near(AT(60, 208), 0xFF7429) && near(AT(200, 208), 0xFF7329) && near(AT(300, 208), 0xFF7429) && near(AT(60, 214), 0xFF772D) &&
	    near(AT(10, 224), 0x8CCFFF)) {
		static const uint32_t POCKET[6] = {0x3C9A2E, 0x2BA19C, 0x7C4C96, 0x155F9E, 0xB32525, 0xB34B7E};
		const unsigned k = width / 400;
		const uint8_t* top = rgba + ((size_t) 170 * k * width + (size_t) 60 * k) * 4;
		for (int i = 0; i < 6; i++)
			if (near(top, POCKET[i])) {
				lr3ds_screen.pocket = i;
				return LR3DS_FIELD_BAG;
			}
		/* (another pocket: the Z-Crystals'...) not drawn yet */
	}
	/* an item chosen in it: the bag dimmed, the "Sélection : ..." bar, its buttons at the right (3 or 4, the last ones
	   at the bottom); drawn by Capsule for the pockets whose items all take the same ones (Soins, Objets, Baies) */
	if (near(AT(60, 208), 0x4B220C) && near(AT(60, 214), 0x4B230D) && near(AT(10, 224), 0x293D4B) && near(AT(160, 8), 0x271F18)) {
		static const uint32_t POCKET[6] = {0x3C9A2E, 0x2BA19C, 0x7C4C96, 0x155F9E, 0xB32525, 0xB34B7E};
		const unsigned k = width / 400;
		const uint8_t* top = rgba + ((size_t) 170 * k * width + (size_t) 60 * k) * 4;
		int pocket = -1;
		for (int i = 0; i < 6; i++)
			if (near(top, POCKET[i])) pocket = i;
		if (pocket != 0 && pocket != 1 && pocket != 3) return LR3DS_FIELD_NONE;
		lr3ds_screen.pocket = pocket;
		const int n = near(AT(250, 140), 0xCDFDFF) ? 4 : 3;
		if (n != lr3ds_screen.bagMenuButtons) lr3ds_screen.bagMenuButtons = n, lr3ds_screen.bagMenuCursor = 0;
		for (int b = 0; b < n; b++) {
			int red = 0;
			for (int y = 216 - (n - 1 - b) * 28; y < 232 - (n - 1 - b) * 28; y++)
				for (int x = 136; x < 160; x++) {
					const uint8_t* q = AT(x, y);
					red += q[0] > 200 && q[1] < 90 && q[2] < 90;
				}
			if (red >= 6) lr3ds_screen.bagMenuCursor = b;
		}
		return LR3DS_FIELD_BAGMENU;
	}
	/* the Pokédex's choice of dexes: five rows (dark brown till found), the back button alone along the bottom */
	if (near(AT(300, 123), 0x140506) && near(AT(300, 147), 0x140506) && near(AT(300, 177), 0x140506) && near(AT(10, 224), 0x8CCFFF) &&
	    near(AT(60, 225), 0x86D5F1)) {
		static const int ROW[5] = {40, 76, 106, 136, 166};
		int rows = 0;
		for (int r = 0; r < 5; r++) {
			if (!near(AT(40, ROW[r]), 0x4C1D00)) rows = r + 1;
		}
		lr3ds_screen.dexRows = rows ? rows : 1;
		return LR3DS_FIELD_DEXPICK;
	}
	/* one of them: the top screen's pale stripe (the Pokémon picked over it), the back and search buttons */
	{
		const unsigned k = width / 400;
#define TOP(x, y) (rgba + ((size_t) (y) * k * width + (size_t) (x) * k) * 4)
		if (near(TOP(10, 10), 0x00EEFF) && near(TOP(10, 230), 0xA3FFFF) && near(AT(60, 225), 0x31AAFF) && near(AT(80, 226), 0xDEF3FF) &&
		    near(AT(10, 224), 0x8CCFFF))
			return LR3DS_FIELD_DEXLIST;
#undef TOP
	}
	/* an island's dex: the top screen's red bars (its name, the one picked), the grid's blue ground, the back button */
	{
		const unsigned k = width / 400;
#define TOP(x, y) (rgba + ((size_t) (y) * k * width + (size_t) (x) * k) * 4)
		if (near(TOP(100, 4), 0xCC3F41) && near(TOP(300, 4), 0xCC3F41) && near(TOP(390, 10), 0xCC3F41) && near(TOP(390, 232), 0xCD4541) &&
		    near(AT(5, 195), 0x1B8EC8) && near(AT(13, 224), 0x6BBEFF) && near(AT(20, 224), 0xFFFFFF))
			return LR3DS_FIELD_DEXGRID;
#undef TOP
	}
	/* the keyboard (the player's name's, a nickname's: its keys laid out otherwise): the name's white strip, the grey
	   round the keys */
	if (near(AT(5, 5), 0xFFFFFF) && near(AT(310, 5), 0xFFFFFF) && near(AT(5, 50), 0xC0BFBF) && near(AT(5, 230), 0xBEBEBD) &&
	    near(AT(310, 230), 0xBDBDBD) && near(AT(5, 200), 0xC4C4C4) && near(AT(318, 120), 0xE1E1E1))
		return LR3DS_FIELD_KEYBOARD;
	/* a Pokédex entry's pages: the back button, its page's dark blue edge (the habitat: its blue map, the orange L / R) */
	if (near(AT(13, 224), 0x63BAFF) && near(AT(20, 224), 0xFFFFFF) &&
	    ((near(AT(5, 40), 0x1977AC) && near(AT(160, 5), 0x2B8DAC) && near(AT(250, 226), 0x5AB6FF)) ||
	     (near(AT(5, 40), 0x00A6E3) && near(AT(290, 226), 0xF7931E) && near(AT(160, 5), 0x0CB8E2))))
		return LR3DS_FIELD_DEXPAGE;
	/* its search: the back button, the list's scroll bar, the criteria's grey top (a criterion's choices: its red title) */
	if (near(AT(13, 224), 0x63BAFF) && near(AT(20, 224), 0xFFFFFF) && near(AT(315, 120), 0x4B5B66) &&
	    ((near(AT(160, 5), 0x626262) && near(AT(250, 226), 0x5AB6FF)) || (near(AT(160, 5), 0xEE2B24) && near(AT(5, 40), 0xEE2B24))))
		return LR3DS_FIELD_DEXSEARCH;
	/* a question's Oui / Non: the dark teal ground, two pale buttons */
	if (near(AT(5, 5), 0x0A3033) && near(AT(310, 5), 0x0A3033) && near(AT(5, 230), 0x0B2833) && near(AT(250, 90), 0xD7FFFF) &&
	    near(AT(250, 150), 0xD7FFFF) && near(AT(160, 120), 0x0F3133)) {
		for (int r = 0; r < 2; r++) {
			int reds = 0;
			for (int y = 82 + 60 * r; y < 98 + 60 * r; y++)
				for (int x = 8; x < 36; x++) reds += red(AT(x, y));
			if (reds >= 8) lr3ds_screen.askCursor = r;
		}
		return LR3DS_FIELD_YESNO;
	}
	/* the trainer card (its frame on the top screen), its photo (the help's dark box), the options (their rows) */
	{
		const unsigned k = width / 400;
#define TOP(x, y) (rgba + ((size_t) (y) * k * width + (size_t) (x) * k) * 4)
		if (near(TOP(3, 3), 0x4A9D8C) && near(TOP(396, 3), 0x50A392) && near(TOP(200, 236), 0x007B84) && near(AT(13, 224), 0x63BAFF) &&
		    near(AT(20, 224), 0xFFFFFF))
			return LR3DS_FIELD_CARD;
		if (near(TOP(3, 3), 0x9CBEC2) && near(AT(10, 60), 0x2A2922) && near(AT(160, 60), 0x272A23) && near(AT(306, 82), 0x252923) &&
		    near(AT(250, 232), 0x4FB8FF))
			return LR3DS_FIELD_PHOTO;
		if (near(TOP(200, 236), 0xA38B6A) && near(AT(160, 19), 0xB6F2FF) && near(AT(160, 146), 0xB6F2FF) && near(AT(10, 146), 0x00AAF6) &&
		    near(AT(13, 224), 0x63BAFF) && near(AT(20, 224), 0xFFFFFF)) {
			for (int r = 0; r < 5; r++) {
				int reds = 0;
				for (int y = 32 * r + 11; y < 32 * r + 25; y++)
					for (int x = 0; x < 16; x++) reds += red(AT(x, y));
				if (reds >= 8) lr3ds_screen.optCursor = r;
			}
			return LR3DS_FIELD_OPTIONS;
		}
		if (near(AT(5, 5), 0x7D7851) && near(AT(310, 5), 0x41391A) && near(AT(5, 40), 0x4A441E) && near(AT(310, 40), 0x2A2310) &&
		    near(AT(300, 108), 0x88FB7D) && near(AT(300, 136), 0x88FB7D)) {
			for (int r = 0; r < 2; r++) {
				int reds = 0;
				for (int y = 100 + 28 * r; y < 114 + 28 * r; y++)
					for (int x = 200; x < 225; x++) reds += red(AT(x, y));
				if (reds >= 8) lr3ds_screen.askCursor = r;
			}
			return LR3DS_FIELD_OPTASK;
		}
#undef TOP
	}
	/* a summary: the top screen's green boxes (N° Pokédex...), the touch screen's yellow column; its moves chosen: a
	   question's bar along the bottom (the arrow on one of the four, the last seen kept) */
	{
		const unsigned k = width / 400;
#define TOP(x, y) (rgba + ((size_t) (y) * k * width + (size_t) (x) * k) * 4)
		if (near(TOP(10, 20), 0x16691F) && near(TOP(60, 20), 0x117421) && near(TOP(10, 45), 0x115B19) && near(AT(20, 100), 0xFFFF5B) &&
		    near(AT(10, 224), 0x8CCFFF)) {
			if (near(AT(300, 226), 0x24241E) && near(AT(310, 226), 0x24221E)) {
				/* (the arrow: red strokes at x 160-175, rows 48 apart from y 16) */
				for (int m = 0; m < 4; m++) {
					int red = 0;
					for (int y = 16 + 48 * m; y < 30 + 48 * m; y++)
						for (int x = 158; x < 176; x++) {
							const uint8_t* q = AT(x, y);
							red += q[0] > 200 && q[1] < 90 && q[2] < 90;
						}
					if (red >= 6) lr3ds_screen.moveCursor = m;
				}
				return LR3DS_FIELD_SUMMOVES;
			}
			return LR3DS_FIELD_SUMMARY;
		}
#undef TOP
	}
#undef AT
	return LR3DS_FIELD_NONE;
}

/* the summary's Pokémon: the one it shows (its encryption constant, kept by the game where it was found the same on every
   boot), its place in the team; -1 unknown */
static int summary_mon(void) {
	const LR3DSScreen* s = &lr3ds_screen;
	if (xy()) return s->pxSumMon >= 0 && s->pxSumMon < teamCount ? s->pxSumMon : -1;
	static const size_t EC_AT[2] = {0x4AF214, 0x44AA18};
	if (!s->ram || s->title != 0x1B5000) return -1;
	for (int k = 0; k < 2; k++) {
		if (EC_AT[k] + 4 > s->ramSize) continue;
		const uint8_t* q = s->ram + EC_AT[k];
		const uint32_t ec = q[0] | q[1] << 8 | q[2] << 16 | (uint32_t) q[3] << 24;
		for (int i = 0; i < teamCount; i++)
			if (team[i].ec == ec) return i;
	}
	return -1;
}

/* the game's cursor: the X menu's (0-5: Pokémon, Pokédex, Sac, Passe Dresseur, Poké Détente, Options), the save
   window's (0 Oui, 1 Non); -1 unknown (Ultra Sun, Europe: found in its FCRAM, the same on every boot) */
static int cursor_of(int field) {
	const LR3DSScreen* s = &lr3ds_screen;
	if (xy()) return field == LR3DS_FIELD_XMENU || field == LR3DS_FIELD_PARTY || field == LR3DS_FIELD_MONMENU ? s->pxCursor : -1;
	if (!s->ram || s->title != 0x1B5000) return -1;
	size_t at = 0;
	int most = 0;
	switch (field) {
	case LR3DS_FIELD_XMENU: at = 0x1841732, most = 5; break;
	case LR3DS_FIELD_SAVE: at = 0x1842D45, most = 1; break;
	case LR3DS_FIELD_PARTY: case LR3DS_FIELD_PROMPT: at = 0x46BDDF, most = 5; break;
	case LR3DS_FIELD_MONMENU: at = 0x48CF79, most = 3; break;
	case LR3DS_FIELD_OBJMENU: at = 0x48C699, most = 3; break;
	case LR3DS_FIELD_BAGMENU: return s->bagMenuCursor;
	case LR3DS_FIELD_SUMMOVES: return s->moveCursor;
	case LR3DS_FIELD_OPTIONS: return s->optCursor;
	case LR3DS_FIELD_OPTASK: case LR3DS_FIELD_YESNO: return s->askCursor;
	case LR3DS_FIELD_DEXPICK: at = 0x1485E54, most = s->dexRows - 1; break; /* (a u16 there, the same on every boot) */
	case LR3DS_FIELD_DEXLIST: case LR3DS_FIELD_DEXGRID: {
		/* (the list's place, a u16 found the same on every boot) */
		if (0x9FF072 > s->ramSize) return -1;
		const int v = s->ram[0x9FF070] | s->ram[0x9FF071] << 8;
		return v < dexCount ? v : -1;
	}
	case LR3DS_FIELD_BAG: {
		/* the item the game shows on the top screen (its index, kept twice: found the same on every boot), its place in
		   the pocket's list */
		static const size_t ITEM_AT[2] = {0x3799A8, 0x548};
		for (int k = 0; k < 2; k++) {
			if (ITEM_AT[k] + 2 > s->ramSize) continue;
			const int item = s->ram[ITEM_AT[k]] | s->ram[ITEM_AT[k] + 1] << 8;
			for (int i = 0; i < bagCount; i++)
				if (bagItems[i].item == item) return i;
		}
		return -1;
	}
	}
	if (!at || at >= s->ramSize) return -1;
	const int v = s->ram[at];
	return v <= most ? v : -1;
}

bool lr3ds_screen_overlay(void) {
	const LR3DSScreen* s = &lr3ds_screen;
	return s->single && s->menuFlow && s->field != LR3DS_FIELD_NONE && (!s->bottom || s->closing) && s->action < 0;
}

/* the presses queued for a touch, one at a time */
static void queue_frame(LR3DSScreen* s) {
	if (!s->queueN || s->keyFrames > 0 || s->tapFrames > 0) return;
	if (s->queueWait > 0) {
		s->queueWait--;
		return;
	}
	press(s->queue[0]);
	s->pressedSince |= 1u << s->queue[0];
	memmove(s->queue, s->queue + 1, sizeof s->queue[0] * (size_t) --s->queueN);
	s->queueWait = s->queue[0] == 8 ? 10 : 4;
}

static void queue_key(unsigned bit) {
	LR3DSScreen* s = &lr3ds_screen;
	if (s->queueN < (int) (sizeof s->queue / sizeof s->queue[0])) s->queue[s->queueN++] = bit;
}

static void field_frame(LR3DSScreen* s, const uint8_t* rgba, unsigned width, unsigned height) {
	queue_frame(s);
	int f = field_of(rgba, width, height);
	/* (the X menu opens the menus; the other screens are Capsule's only from there: a battle's team screen looks like
	   the POKéMON one) */
	if (f != LR3DS_FIELD_XMENU && f != LR3DS_FIELD_PARTY && f != LR3DS_FIELD_KEYBOARD && f != LR3DS_FIELD_YESNO && !s->menuFlow)
		f = LR3DS_FIELD_NONE;
	/* (the keyboard comes from anywhere: the menus' flow on while it's up, ended with it if it wasn't on before) */
	const bool anywhere = f == LR3DS_FIELD_KEYBOARD || f == LR3DS_FIELD_YESNO;
	const bool wasAnywhere = s->lastField == LR3DS_FIELD_KEYBOARD || s->lastField == LR3DS_FIELD_YESNO;
	if (anywhere && !wasAnywhere) s->kbdFlow = s->menuFlow;
	if (f == LR3DS_FIELD_NONE && wasAnywhere && !s->kbdFlow) {
		s->menuFlow = false, s->lastField = LR3DS_FIELD_NONE, s->field = LR3DS_FIELD_NONE;
		return;
	}
	/* (the POKéMON screen with its Y / X buttons isn't a battle's: it starts them too, back from a screen that ended them) */
	/* the bag's pocket shown */
	if ((f == LR3DS_FIELD_BAG || f == LR3DS_FIELD_BAGMENU) && s->ram) {
		const int n = lr3ds_bag_pocket(s->ram, s->ramSize, s->title, s->pocket, bagItems, 64);
		bagCount = 0;
		for (int i = 0; i < n; i++) /* (the Sparkling Stone: in the key items, never shown) */
			if (!(s->pocket == 4 && bagItems[i].item == 845)) bagItems[bagCount++] = bagItems[i];
	}
	/* the Pokédex: the dex picked (its row when leaving the choice), its entries */
	if (f == LR3DS_FIELD_DEXPICK && cursor_of(f) >= 0) s->dexKind = cursor_of(f);
	if ((f == LR3DS_FIELD_DEXPICK || f == LR3DS_FIELD_DEXLIST || f == LR3DS_FIELD_DEXGRID || f == LR3DS_FIELD_DEXPAGE) && s->ram)
		dexCount = lr3ds_dex(s->ram, s->ramSize, s->title, s->dexKind, dex, 403, &dexSeen, &dexCaught);
	if ((f == LR3DS_FIELD_DEXPICK || f == LR3DS_FIELD_DEXLIST || f == LR3DS_FIELD_DEXGRID) && !dexCount) f = LR3DS_FIELD_NONE;
	if (f == LR3DS_FIELD_DEXPICK)
		for (int k = 0; k < s->dexRows && k < 5; k++) {
			static LR3DSDexEntry other[403];
			lr3ds_dex(s->ram, s->ramSize, s->title, k, other, 403, &dexSeenOf[k], &dexCaughtOf[k]);
		}
	/* the team, for the POKéMON screen (found once, then read as it is) */
	if ((f >= LR3DS_FIELD_PARTY && f <= LR3DS_FIELD_SUMMOVES) || (f == LR3DS_FIELD_XMENU && !teamCount)) {
		LR3DSTeamMon t[6];
		const int n = s->ram ? lr3ds_team(s->ram, s->ramSize, t) : 0;
		if (n > 0) {
			/* in the order the POKéMON screen shows (its own copy of the team, slots 0x274 apart, moved at once when
			   the player swaps two; the game's own record of the team only later): matched by who they are */
			LR3DSTeamMon o[6];
			int k = 0;
			if (s->title == 0x1B5000 && 0x47E6A0 + 6 * 0x274 <= s->ramSize)
				for (int i = 0; i < n; i++) {
					const uint8_t* q = s->ram + 0x47E6A0 + (size_t) i * 0x274;
					const uint32_t ec = q[0] | q[1] << 8 | q[2] << 16 | (uint32_t) q[3] << 24;
					for (int j = 0; j < n; j++)
						if (t[j].ec == ec) o[k++] = t[j];
				}
			if (k == n) memcpy(t, o, sizeof o);
			memcpy(team, t, sizeof t), teamCount = n;
		}
	}
	if (f != LR3DS_FIELD_NONE) {
		if (f == LR3DS_FIELD_SAVE && s->lastField == LR3DS_FIELD_SAVE && (s->pressedSince & (1u << 8)) && cursor_of(f) == 0)
			s->saving = true; /* (A on Oui) */
		if (f != LR3DS_FIELD_SAVE) s->saving = false;
		if (f == LR3DS_FIELD_PROMPT && s->lastField == LR3DS_FIELD_PARTY) /* (Y: a Pokémon to move; X: an item) */
			s->promptKind = (s->pressedSince & (1u << 9)) ? 1 : 0, s->promptStep = 0;
		/* A in it: which one is picked (then where to), and back (the move made); B back a step */
		if (f == LR3DS_FIELD_PROMPT && s->lastField == LR3DS_FIELD_PROMPT && (s->pressedSince & (1u << 8))) {
			s->promptStep ^= 1;
			if (s->promptStep) s->promptPick = cursor_of(LR3DS_FIELD_PROMPT);
		} else if (f == LR3DS_FIELD_PROMPT && s->lastField == LR3DS_FIELD_PROMPT && (s->pressedSince & 1u) && s->promptStep)
			s->promptStep = 0;
		/* the moves' order: A picks one, A again puts it there; B back a step */
		if (f == LR3DS_FIELD_SUMMOVES && s->lastField != LR3DS_FIELD_SUMMOVES) s->moveStep = 0;
		else if (f == LR3DS_FIELD_SUMMOVES && (s->pressedSince & (1u << 8))) s->moveStep ^= 1, s->movePicked = s->moveCursor;
		else if (f == LR3DS_FIELD_SUMMOVES && (s->pressedSince & 1u) && s->moveStep) s->moveStep = 0;
		if (f != s->lastField || !s->menuFlow || (f == LR3DS_FIELD_SUMMOVES && (s->pressedSince & ((1u << 8) | 1u))) || (f == LR3DS_FIELD_PROMPT && (s->pressedSince & ((1u << 8) | 1u)))) s->pressedSince = 0;
		s->field = f, s->lastField = f, s->menuFlow = true, s->unknownFrames = 0;
		if (f == LR3DS_FIELD_SAVE) s->pressedSince &= 1u << 8; /* (only A matters there) */
		/* Capsule draws it: a window the bridge opened for a screen of the menus closes */
		if (s->bottom && s->autoOpen && s->autoWhy == 2 && !s->closing) lr3ds_screen_open(false, true);
		return;
	}
	s->field = LR3DS_FIELD_NONE;
	if (!s->menuFlow) return;
	/* a screen Capsule doesn't draw: back on the map (the save done; B / X on the X menu), or one of the menus' */
	const bool out = s->lastField == LR3DS_FIELD_SAVE ? s->saving
	                 : s->lastField == LR3DS_FIELD_XMENU && (s->pressedSince & ((1u << 0) | (1u << 9))) != 0;
	/* (B on a screen past those: back to one of them, not out) */
	if (out) {
		s->menuFlow = false, s->saving = false, s->lastField = LR3DS_FIELD_NONE;
		if (s->bottom && s->autoOpen && s->autoWhy == 2) lr3ds_screen_open(false, true);
		return;
	}
	if (++s->unknownFrames == 40 && (!s->bottom || s->closing) && s->action < 0)
		lr3ds_screen_open(true, true), s->autoWhy = 2;
	/* (the window up: back on the map from there, the touch screen's map again - not told yet: its own tap or L3) */
}

/* The X menu as Capsule's: six tiles in the game's order and colours, the save and back buttons along the bottom */
static const struct {
	const char* name;
	uint32_t fill, frame;
	int tap[2]; /* its button on the touch screen */
} TILES[6] = {
	{"Pokémon", 0x2DB34A, 0x16702A, {90, 47}},          {"Pokédex", 0xD8283A, 0x7E1220, {230, 47}},
	{"Sac", 0xE8741E, 0x8C3C0A, {90, 107}},             {"Passe Dresseur", 0x2A5BE0, 0x14307E, {230, 107}},
	{"Poké Détente", 0xD9A81C, 0x7A5A08, {90, 167}},   {"Options", 0x9A2BC0, 0x561470, {230, 167}},
};
#define TILE_W 156
#define TILE_H 44
static void tile_place(int i, int* x, int* y) {
	*x = 200 - TILE_W - 6 + (i & 1) * (TILE_W + 12);
	*y = 30 + (i >> 1) * (TILE_H + 10);
}
static const int SAVE_BTN[4] = {240, 200, 148, 30}, BACK_BTN[4] = {12, 200, 110, 30};
static const int YES_BTN[4] = {118, 128, 164, 30}, NO_BTN[4] = {118, 164, 164, 30};

/* the game's arrow, as a small one at a button's left */
static void arrow(const LR3DSCanvas* c, int x, int y, uint32_t rgb) {
	for (int k = 0; k < 6; k++) lr3dsui_fill(c, x + k, y - 6 + k, 2, 12 - 2 * k, rgb);
}

/* a button; on: the game's cursor on it (a ring of [ring]'s colour round it, the arrow) */
static void button(const LR3DSCanvas* c, const int b[4], const char* key, const char* label, uint32_t fill, uint32_t frame, bool on,
                   uint32_t ring) {
	if (on) lr3dsui_box(c, b[0] - 3, b[1] - 3, b[2] + 6, b[3] + 6, 9, ring, ring, 0);
	lr3dsui_box(c, b[0], b[1], b[2], b[3], 7, fill, frame, 2);
	int x = b[0] + 10;
	const int ty = b[1] + (b[3] - LR3DSUI_LINE) / 2;
	if (key) {
		lr3dsui_box(c, x, ty, 16, 16, 8, 0xFFFFFF, 0xFFFFFF, 0);
		lr3dsui_text_center(c, x + 8, ty, key, frame, LR3DSUI_NO_SHADOW);
		x += 22;
	}
	if (key) lr3dsui_text(c, x, ty, label, 0xFFFFFF, 0x202020);
	else lr3dsui_text_center(c, b[0] + b[2] / 2, ty, label, 0xFFFFFF, 0x202020);
	if (on && !key) arrow(c, b[0] + 8, b[1] + b[3] / 2, 0xFFFFFF);
}

/* ---- the POKéMON screen ---- */

/* the game's slots on the touch screen (its two columns, the right one lower), its menus' four buttons */
static const int SLOT_TAP[6][2] = {{88, 35}, {245, 53}, {88, 95}, {245, 113}, {88, 155}, {245, 173}};
static const int MENU_TAP[4][2] = {{264, 135}, {264, 163}, {264, 191}, {264, 219}};
#define CARD_W 182
#define CARD_H 50
static void card_place(int i, int* x, int* y) {
	*x = 12 + (i & 1) * (CARD_W + 12);
	*y = 26 + (i >> 1) * (CARD_H + 6) + (i & 1) * 8;
}
static const int ORDER_BTN[4] = {128, 206, 120, 28}, ITEMS_BTN[4] = {262, 206, 126, 28}, PBACK_BTN[4] = {12, 206, 106, 28};
static void menu_button_place(int i, int b[4]) { b[0] = 200, b[1] = 66 + i * 40, b[2] = 188, b[3] = 32; }

static void mon_card_xy(const LR3DSCanvas* c, int i, int x, int y, bool on, bool picked);
static void mon_card_at(const LR3DSCanvas* c, int i, int x, int y) { mon_card_xy(c, i, x, y, false, true); }
static void mon_card(const LR3DSCanvas* c, int i, bool on, bool picked) {
	int x, y;
	card_place(i, &x, &y);
	mon_card_xy(c, i, x, y, on, picked);
}
static void mon_card_xy(const LR3DSCanvas* c, int i, int x, int y, bool on, bool picked) {
	if (i >= teamCount) {
		lr3dsui_box(c, x, y, CARD_W, CARD_H, 10, 0x1E5A3A, 0x2E7A52, 2);
		return;
	}
	const LR3DSTeamMon* m = &team[i];
	if (on) lr3dsui_box(c, x - 3, y - 3, CARD_W + 6, CARD_H + 6, 12, 0xFFFFFF, 0xFFFFFF, 0);
	const bool out = m->maxHp && !m->hp;
	lr3dsui_box(c, x, y, CARD_W, CARD_H, 10, picked ? 0xD8A820 : out ? 0x8A5A5A : 0x2FBF70, picked ? 0x7A5A08 : 0x14603A, 2);
	const int tx = x + (on ? 20 : 10);
	const int w = lr3dsui_text(c, tx, y + 4, m->name, 0xFFFFFF, 0x1A3020);
	if (!m->egg && m->gender < 2) lr3dsui_text(c, tx + w + 4, y + 4, m->gender ? "♀" : "♂", m->gender ? 0xFF8AAA : 0x9AC8FF, 0x1A3020);
	if (!m->egg) {
		char lv[16];
		snprintf(lv, sizeof lv, "N.%d", m->level);
		lr3dsui_text(c, x + CARD_W - 10 - lr3dsui_text_width(lv), y + 4, lv, 0xFFFFFF, 0x1A3020);
		/* its HP: the bar, the numbers */
		const int bw = 92, bx = x + 10, by = y + 30;
		lr3dsui_fill(c, bx - 1, by - 1, bw + 2, 8, 0x203828);
		const int fillw = m->maxHp ? bw * m->hp / m->maxHp : 0;
		const uint32_t col = m->hp * 2 > m->maxHp ? 0x48E070 : m->hp * 5 > m->maxHp ? 0xF0C828 : 0xF04830;
		lr3dsui_fill(c, bx, by, fillw, 6, col);
		char hp[24];
		snprintf(hp, sizeof hp, "%d/%d", m->hp, m->maxHp);
		lr3dsui_text(c, x + CARD_W - 10 - lr3dsui_text_width(hp), y + 26, hp, 0xFFFFFF, 0x1A3020);
		if (m->status[0]) {
			lr3dsui_box(c, bx + bw + 6, y + 28, 30, 11, 3, 0xC04040, 0xC04040, 0);
		}
	}
	if (on) arrow(c, x + 9, y + 12, 0xFFFFFF);
}

static void blit_label(const LR3DSCanvas* c, int x, int y, int w, int h, int dx, int dy);

static void draw_party(const LR3DSCanvas* c, int field, int cur) {
	const LR3DSScreen* s = &lr3ds_screen;
	lr3dsui_text(c, 14, 4, "Pokémon", 0xFFFFFF, 0x202020);
	const bool menu = field == LR3DS_FIELD_MONMENU || field == LR3DS_FIELD_OBJMENU;
	const int sel = menu ? (xy() ? s->pxPartySel : s->ram && s->title == 0x1B5000 && s->ram[0x46BDDF] <= 5 ? s->ram[0x46BDDF] : -1) : cur;
	if (!menu)
		for (int i = 0; i < 6; i++)
			mon_card(c, i, cur == i, field == LR3DS_FIELD_PROMPT && s->promptStep && s->promptPick == i && cur != i);

	if (field == LR3DS_FIELD_PARTY) {
		button(c, PBACK_BTN, "B", "Retour", 0x3C8FE0, 0x1A4E86, false, 0);
		if (!xy()) {
			button(c, ORDER_BTN, "Y", "Ordre", 0x2A9AD8, 0x145478, false, 0);
			button(c, ITEMS_BTN, "X", "Objets", 0x2A9AD8, 0x145478, false, 0);
		}
	} else if (field == LR3DS_FIELD_PROMPT) {
		lr3dsui_box(c, 12, 206, 376, 28, 7, 0x2A2618, 0x6A6040, 2);
		static const char* const Q[2][2] = {{"Quel Pokémon voulez-vous déplacer ?", "Où doit-il aller ?"},
		                                    {"Quel objet voulez-vous déplacer ?", "À quel Pokémon le donner ?"}};
		lr3dsui_text(c, 24, 212, Q[s->promptKind & 1][s->promptStep & 1], 0xFFFFFF, LR3DSUI_NO_SHADOW);
	}
	if (menu) {
		/* the chosen one's menu: its card, four buttons at the right */
		static const char* const L[2][4] = {{"Résumé", "Soigner", "Objet", "Retour"}, {"Utiliser / Donner", "Prendre", "Déplacer", "Retour"}};
		const int k = field == LR3DS_FIELD_OBJMENU;
		if (sel >= 0 && sel < teamCount) {
			char t[80];
			snprintf(t, sizeof t, k ? "L'objet de %s :" : "%s", team[sel].name);
			lr3dsui_box(c, 12, 26, 376, 28, 7, 0x2A2618, 0x6A6040, 2);
			const int w = lr3dsui_text(c, 24, 32, t, 0xFFFFFF, LR3DSUI_NO_SHADOW);
			if (k) lr3dsui_text(c, 24 + w + 8, 32, team[sel].item[0] ? team[sel].item : "aucun", 0xF4D23C, LR3DSUI_NO_SHADOW);
			/* its card under it, at the left */
			mon_card_at(c, sel, 12, 70);
		}
		if (xy()) {
			/* (its buttons as many as the game's, their words the game's own: a field move's comes and goes) */
			for (int i = 0; i < s->pxButtons; i++) {
				const int b[4] = {200, 66 + i * 30, 188, 26};
				const bool last = i == s->pxButtons - 1;
				if (cur == i) lr3dsui_box(c, b[0] - 3, b[1] - 3, b[2] + 6, b[3] + 6, 9, 0xFFFFFF, 0xFFFFFF, 0);
				lr3dsui_box(c, b[0], b[1], b[2], b[3], 7, last ? 0x3C8FE0 : 0x2A9AD8, last ? 0x1A4E86 : 0x145478, 2);
				blit_label(c, 240, xy_menu_y(i) - 9, 54, 18, b[0] + 40, b[1] + 4);
				if (cur == i) arrow(c, b[0] + 8, b[1] + b[3] / 2, 0xFFFFFF);
			}
		} else
		for (int i = 0; i < 4; i++) {
			int b[4];
			menu_button_place(i, b);
			button(c, b, NULL, L[k][i], i == 3 ? 0x3C8FE0 : 0x2A9AD8, i == 3 ? 0x1A4E86 : 0x145478, cur == i, 0xFFFFFF);
		}
	}
}

/* ---- the bag: the game's top screen kept (the pocket, the item chosen, its description, the money), the pocket's list
   under it ---- */

static const char* const POCKET_NAME[6] = {"Soins", "Objets", "CT", "Baies", "Objets rares", "Fourre-Tout"};
static const uint32_t POCKET_FILL[6] = {0x2F8A28, 0x219590, 0x6C3E86, 0x14548E, 0xA02020, 0xA0406E};
#define BAG_X 122
#define BAG_Y 140
#define BAG_W 270
#define BAG_ROWS 4
#define BAG_ROW 19
static const int POCKET_PREV[4] = {BAG_X + 4, BAG_Y + 2, 24, 16}, POCKET_NEXT[4] = {BAG_X + BAG_W - 28, BAG_Y + 2, 24, 16};

static int bag_first(int cur) {
	int first = cur - BAG_ROWS / 2;
	if (first > bagCount - BAG_ROWS) first = bagCount - BAG_ROWS;
	return first < 0 ? 0 : first;
}

static void draw_bag(const LR3DSCanvas* c, int cur) {
	const LR3DSScreen* s = &lr3ds_screen;
	const int p = s->pocket >= 0 && s->pocket < 6 ? s->pocket : 0;
	lr3dsui_box(c, BAG_X, BAG_Y, BAG_W, 98, 9, 0xFFF8E8, POCKET_FILL[p], 3);
	lr3dsui_box(c, BAG_X + 3, BAG_Y + 3, BAG_W - 6, 18, 6, POCKET_FILL[p], POCKET_FILL[p], 0);
	lr3dsui_text_center(c, BAG_X + BAG_W / 2, BAG_Y + 4, POCKET_NAME[p], 0xFFFFFF, 0x202020);
	/* the pockets either side: the game's LEFT / RIGHT */
	for (int k = 0; k < 6; k++) lr3dsui_fill(c, POCKET_PREV[0] + 8 + k, BAG_Y + 12 - k, 2, 2 * k + 1, 0xFFFFFF);
	for (int k = 0; k < 6; k++) lr3dsui_fill(c, POCKET_NEXT[0] + 14 - k, BAG_Y + 12 - k, 2, 2 * k + 1, 0xFFFFFF);
	if (!bagCount) {
		lr3dsui_text_center(c, BAG_X + BAG_W / 2, BAG_Y + 50, "Vide", 0x7A6A50, LR3DSUI_NO_SHADOW);
		return;
	}
	const int first = bag_first(cur);
	for (int r = 0; r < BAG_ROWS && first + r < bagCount; r++) {
		const int i = first + r, y = BAG_Y + 24 + r * BAG_ROW;
		const bool on = i == cur;
		if (on) lr3dsui_box(c, BAG_X + 6, y, BAG_W - 12, BAG_ROW - 1, 5, POCKET_FILL[p], POCKET_FILL[p], 0);
		const uint32_t ink = on ? 0xFFFFFF : 0x3A3020;
		lr3dsui_text(c, BAG_X + 22, y + 1, bagItems[i].name, ink, LR3DSUI_NO_SHADOW);
		if (bagItems[i].count > 0 && p != 4) {
			char n[24];
			snprintf(n, sizeof n, "× %d", bagItems[i].count);
			lr3dsui_text(c, BAG_X + BAG_W - 14 - lr3dsui_text_width(n), y + 1, n, ink, LR3DSUI_NO_SHADOW);
		}
		if (on) arrow(c, BAG_X + 11, y + BAG_ROW / 2, 0xFFFFFF);
	}
	/* more above / below */
	if (first > 0) lr3dsui_fill(c, BAG_X + BAG_W / 2 - 6, BAG_Y + 23, 12, 1, POCKET_FILL[p]);
	if (first + BAG_ROWS < bagCount) lr3dsui_fill(c, BAG_X + BAG_W / 2 - 6, BAG_Y + 95, 12, 1, POCKET_FILL[p]);
}

/* an item's menu: its name, its buttons, where the list was */
static void bag_menu_button(int i, int b[4]) {
	const int n = lr3ds_screen.bagMenuButtons;
	b[0] = BAG_X + 40, b[2] = BAG_W - 80, b[3] = 18;
	b[1] = BAG_Y + 24 + (4 - n + i) * BAG_ROW;
}

static void draw_bag_menu(const LR3DSCanvas* c, int cur) {
	const LR3DSScreen* s = &lr3ds_screen;
	const int p = s->pocket >= 0 && s->pocket < 6 ? s->pocket : 0;
	lr3dsui_box(c, BAG_X, BAG_Y, BAG_W, 98, 9, 0xFFF8E8, POCKET_FILL[p], 3);
	lr3dsui_box(c, BAG_X + 3, BAG_Y + 3, BAG_W - 6, 18, 6, POCKET_FILL[p], POCKET_FILL[p], 0);
	/* the item chosen: the one the game shows on the top screen */
	const int i = cursor_of(LR3DS_FIELD_BAG);
	lr3dsui_text_center(c, BAG_X + BAG_W / 2, BAG_Y + 4, i >= 0 ? bagItems[i].name : POCKET_NAME[p], 0xFFFFFF, 0x202020);
	static const char* const L4[4] = {"Utiliser", "Donner", "Ajouter au Fourre-Tout", "Retour"};
	const int n = s->bagMenuButtons;
	for (int k = 0; k < n; k++) {
		int b[4];
		bag_menu_button(k, b);
		const char* label = L4[k + 4 - n];
		const bool back = k == n - 1;
		button(c, b, NULL, label, back ? 0x3C8FE0 : 0x2A9AD8, back ? 0x1A4E86 : 0x145478, cur == k, 0x3A3020);
	}
}

/* ---- a summary: the game's top screen kept, the moves and ability where they help ---- */

/* the types' colours (the games' own, roughly), by the 3DS tables' type index */
static const uint32_t TYPE_FILL[18] = {0x9C9C90, 0xB04A2A, 0x8AA0E8, 0x9050A0, 0xC8A050, 0xA89040, 0x90A828, 0x6060A8, 0x9898B0,
                                       0xE86030, 0x3C8CE8, 0x58B048, 0xE8C020, 0xE85888, 0x70C8E0, 0x6A58D8, 0x5A4838, 0xE07AD8};

static void move_row(const LR3DSCanvas* c, const LR3DSTeamMon* m, int k, int x, int y, int w, bool on, bool picked) {
	if (!m->moves[k]) {
		lr3dsui_box(c, x, y, w, 20, 6, 0x5A5A50, 0x3A3A30, 1);
		lr3dsui_text(c, x + 10, y + 2, "-", 0xE0E0D0, LR3DSUI_NO_SHADOW);
		return;
	}
	const int t = m->moveType[k] >= 0 && m->moveType[k] < 18 ? m->moveType[k] : 0;
	if (on || picked) lr3dsui_box(c, x - 2, y - 2, w + 4, 24, 8, picked ? 0xFFD838 : 0xFFFFFF, picked ? 0xFFD838 : 0xFFFFFF, 0);
	lr3dsui_box(c, x, y, w, 20, 6, TYPE_FILL[t], 0x202020, 1);
	lr3dsui_text(c, x + (on ? 18 : 8), y + 2, m->moveName[k], 0xFFFFFF, 0x202020);
	char pp[20];
	snprintf(pp, sizeof pp, "%d/%d", m->pp[k], m->ppMax[k]);
	lr3dsui_text(c, x + w - 8 - lr3dsui_text_width(pp), y + 2, pp, 0xFFFFFF, 0x202020);
	if (on) arrow(c, x + 7, y + 10, 0xFFFFFF);
}

static void draw_summary(const LR3DSCanvas* c, int field, int cur) {
	const LR3DSScreen* s = &lr3ds_screen;
	const int i = summary_mon();
	if (i < 0) return;
	const LR3DSTeamMon* m = &team[i];
	if (field == LR3DS_FIELD_SUMMARY && xy()) {
		/* X / Y: over the experience box (top left; its ability is on the top screen): its item, its four moves */
		lr3dsui_box(c, 2, 126, 172, 112, 8, 0x3A2A20, 0xE8A070, 2);
		char t[80];
		snprintf(t, sizeof t, "Objet : %s", m->item[0] ? m->item : "aucun");
		lr3dsui_text(c, 10, 130, t, 0xFFFFFF, 0x1A100A);
		for (int k = 0; k < 4; k++) move_row(c, m, k, 8, 148 + k * 22, 160, false, false);
		return;
	}
	if (field == LR3DS_FIELD_SUMMARY) {
		/* over the experience box (bottom left): its ability, its four moves */
		lr3dsui_box(c, 2, 126, 196, 112, 8, 0x0E3A18, 0x6ACF5A, 2);
		char t[64];
		snprintf(t, sizeof t, "Talent : %s", m->ability);
		lr3dsui_text(c, 10, 130, t, 0xFFFFFF, 0x0A200E);
		for (int k = 0; k < 4; k++) move_row(c, m, k, 8, 148 + k * 22, 184, false, false);
	} else {
		/* over the stats (top right, while one move's details fill the bottom): the four, the game's cursor, the
		   question */
		lr3dsui_box(c, 200, 2, 198, 98, 8, 0x0E3A18, 0x6ACF5A, 2);
		for (int k = 0; k < 4; k++) move_row(c, m, k, 207, 7 + k * 23, 184, cur == k, s->moveStep && s->movePicked == k && cur != k);
	}
}

/* ---- the Pokédex ---- */

static const char* const DEX_NAME[5] = {"Pokédex d'Alola", "Pokédex de Mele-Mele", "Pokédex d'Akala", "Pokédex d'Ula-Ula",
                                        "Pokédex de Poni"};
static const uint32_t DEX_FILL[5] = {0xE02A1C, 0xF06A08, 0x2C9A3C, 0x2A6AD0, 0x8A4AC8};
static const int DEXPICK_ROW[5] = {40, 76, 106, 136, 166}; /* (the game's rows, to tap) */
#define DEX_X 70
#define DEX_Y 122
#define DEX_W 260
#define DEX_ROW 22

/* a caught one's ball / a seen one's grey dot */
static void dex_mark(const LR3DSCanvas* c, int x, int y, int state) {
	if (state == 2) {
		lr3dsui_box(c, x, y, 12, 12, 6, 0xF04030, 0x202020, 1);
		lr3dsui_fill(c, x + 1, y + 6, 10, 5, 0xFFFFFF);
		lr3dsui_fill(c, x + 1, y + 5, 10, 2, 0x202020);
		lr3dsui_fill(c, x + 4, y + 4, 4, 4, 0xFFFFFF);
	} else if (state == 1)
		lr3dsui_box(c, x, y, 12, 12, 6, 0x6A6A6A, 0x303030, 1);
}

static void draw_dex_pick(const LR3DSCanvas* c, int cur) {
	const LR3DSScreen* s = &lr3ds_screen;
	const int rows = s->dexRows;
	const int h = 8 + rows * DEX_ROW;
	lr3dsui_box(c, DEX_X - 6, 236 - h, DEX_W + 12, h, 8, 0x14303A, 0x8CDEF2, 2);
	for (int r = 0; r < rows; r++) {
		const int y = 236 - h + 4 + r * DEX_ROW;
		if (cur == r) lr3dsui_box(c, DEX_X - 2, y - 1, DEX_W + 4, DEX_ROW, 6, 0xFFFFFF, 0xFFFFFF, 0);
		lr3dsui_box(c, DEX_X, y + 1, DEX_W, DEX_ROW - 4, 6, DEX_FILL[r], 0x202020, 1);
		lr3dsui_text(c, DEX_X + (cur == r ? 18 : 8), y + 1, DEX_NAME[r], 0xFFFFFF, 0x202020);
		if (cur == r) arrow(c, DEX_X + 8, y + DEX_ROW / 2, 0xFFFFFF);
		/* (its counts: caught, seen) */
		{
			char n[24];
			snprintf(n, sizeof n, "%d", dexCaughtOf[r]);
			dex_mark(c, DEX_X + DEX_W - 84, y + 4, 2);
			lr3dsui_text(c, DEX_X + DEX_W - 68, y + 1, n, 0xFFFFFF, 0x202020);
			snprintf(n, sizeof n, "%d", dexSeenOf[r]);
			dex_mark(c, DEX_X + DEX_W - 40, y + 4, 1);
			lr3dsui_text(c, DEX_X + DEX_W - 24, y + 1, n, 0xFFFFFF, 0x202020);
		}
	}
}

#define DEXL_X 200
#define DEXL_W 194
#define DEXL_ROW 21
#define DEXL_ROWS 11

static int dex_first(int cur) {
	int first = cur - DEXL_ROWS / 2;
	if (first > dexCount - DEXL_ROWS) first = dexCount - DEXL_ROWS;
	return first < 0 ? 0 : first;
}

static void draw_dex_list(const LR3DSCanvas* c, int cur) {
	lr3dsui_box(c, DEXL_X - 4, 2, DEXL_W + 6, 236, 8, 0x14303A, 0x8CDEF2, 2);
	const int first = dex_first(cur < 0 ? 0 : cur);
	for (int r = 0; r < DEXL_ROWS && first + r < dexCount; r++) {
		const int i = first + r, y = 6 + r * DEXL_ROW;
		const LR3DSDexEntry* e = &dex[i];
		const bool on = i == cur;
		if (on) lr3dsui_box(c, DEXL_X - 2, y - 1, DEXL_W + 2, DEXL_ROW + 1, 6, 0xFFFFFF, 0xFFFFFF, 0);
		lr3dsui_box(c, DEXL_X, y + 1, DEXL_W - 2, DEXL_ROW - 3, 5, e->state ? 0xE84A3A : 0x6A2A22, 0x202020, 1);
		char t[48];
		snprintf(t, sizeof t, "%03d", i + 1);
		lr3dsui_text(c, DEXL_X + (on ? 16 : 6), y + 1, t, e->state ? 0xFFFFFF : 0xC8A8A0, 0x202020);
		const char* name = e->state && *lr3ds_species_name(e->species) ? lr3ds_species_name(e->species) : "?????";
		lr3dsui_text(c, DEXL_X + (on ? 50 : 40), y + 1, name, e->state ? 0xFFFFFF : 0xC8A8A0, 0x202020);
		dex_mark(c, DEXL_X + DEXL_W - 20, y + 4, e->state);
		if (on) arrow(c, DEXL_X + 7, y + DEXL_ROW / 2, 0xFFFFFF);
	}
}

#define DEXG_X 268
#define DEXG_Y 28
#define DEXG_CELL 8

static void draw_dex_grid(const LR3DSCanvas* c, int cur) {
	const int rows = (dexCount + 14) / 15;
	lr3dsui_box(c, DEXG_X - 6, DEXG_Y - 6, 15 * DEXG_CELL + 12, rows * DEXG_CELL + 12, 6, 0x10284A, 0x8CDEF2, 2);
	for (int i = 0; i < dexCount; i++) {
		const int x = DEXG_X + i % 15 * DEXG_CELL, y = DEXG_Y + i / 15 * DEXG_CELL;
		if (i == cur) lr3dsui_fill(c, x - 1, y - 1, DEXG_CELL + 1, DEXG_CELL + 1, 0xFFE040);
		lr3dsui_fill(c, x + 1, y + 1, DEXG_CELL - 3, DEXG_CELL - 3, dex[i].state == 2 ? 0xF04030 : dex[i].state ? 0xB8B8B8 : 0x2A4C8A);
	}
}

/* ---- the trainer card, its photo, the options ---- */

static const uint8_t* src; /* (the whole picture, for a piece of the touch screen shown as it is) */
static unsigned srcWidth;

/* a piece of the touch screen (x, y, w, h in its pixels) put at (dx, dy) */
static void blit_bottom(const LR3DSCanvas* c, int x, int y, int w, int h, int dx, int dy) {
	if (!src) return;
	const int k = c->k;
	for (int j = 0; j < h * k; j++) {
		const int ty = dy * k + j;
		if (ty < 0 || ty >= (int) c->h) continue;
		memcpy(c->px + ((size_t) ty * c->w + (size_t) dx * k) * 4, src + ((size_t) ((BY + y) * k + j) * srcWidth + (size_t) (BX + x) * k) * 4,
		       (size_t) w * k * 4);
	}
}

/* a word of the touch screen (dark on a pale button) written white on Capsule's: only its dark pixels, at (dx, dy) */
static void blit_label(const LR3DSCanvas* c, int x, int y, int w, int h, int dx, int dy) {
	if (!src) return;
	const int k = c->k;
	for (int j = 0; j < h * k; j++)
		for (int i = 0; i < w * k; i++) {
			const uint8_t* q = src + ((size_t) ((BY + y) * k + j) * srcWidth + (size_t) (BX + x) * k + i) * 4;
			if (q[0] + q[1] + q[2] >= 240) continue;
			uint8_t* o = c->px + ((size_t) (dy * k + j) * c->w + (size_t) (dx * k + i)) * 4;
			o[0] = o[1] = o[2] = 255, o[3] = 255;
		}
}

/* a strip of keys along the bottom: "key label" pairs */
static void legend(const LR3DSCanvas* c, const char* const* items, int n) {
	int w = 0;
	for (int i = 0; i < n; i++) w += lr3dsui_text_width(items[i]) + 16;
	int x = 200 - w / 2;
	lr3dsui_box(c, x - 6, 216, w + 12, 22, 8, 0x14303A, 0x8CDEF2, 2);
	for (int i = 0; i < n; i++) {
		lr3dsui_text(c, x + 2, 219, items[i], 0xFFFFFF, 0x202020);
		x += lr3dsui_text_width(items[i]) + 16;
	}
}

static const char* const OPT_NAME[5] = {"Vitesse du texte", "Animations de combat", "Style de combat", "Commandes", "Équipe / Boîte"};
#define OPT_X 16
#define OPT_Y 10
#define OPT_W 368
#define OPT_ROW 30
static const int OPT_OK[4] = {256, OPT_Y + 5 * OPT_ROW + 8, 128, 26}, OPT_BACK[4] = {OPT_X, OPT_Y + 5 * OPT_ROW + 8, 110, 26};

static void draw_options(const LR3DSCanvas* c, int cur) {
	lr3dsui_box(c, OPT_X - 6, OPT_Y - 6, OPT_W + 12, 5 * OPT_ROW + 46, 10, 0x10305A, 0x8CDEF2, 2);
	for (int r = 0; r < 5; r++) {
		const int y = OPT_Y + r * OPT_ROW;
		const bool on = cur == r;
		if (on) lr3dsui_box(c, OPT_X - 2, y - 2, OPT_W + 4, OPT_ROW, 8, 0xFFFFFF, 0xFFFFFF, 0);
		lr3dsui_box(c, OPT_X, y, OPT_W, OPT_ROW - 4, 7, 0x2A6AB8, 0x0A2A5A, 1);
		lr3dsui_text(c, OPT_X + (on ? 18 : 8), y + 5, OPT_NAME[r], 0xFFFFFF, 0x0A2A5A);
		if (on) arrow(c, OPT_X + 8, y + (OPT_ROW - 4) / 2, 0xFFFFFF);
		/* its value as the game writes it, with its arrows (the touch screen's) */
		blit_bottom(c, 160, 32 * r + 8, 158, 22, OPT_X + OPT_W - 162, y + 2);
	}
	button(c, OPT_BACK, "B", "Retour", 0x3C8FE0, 0x1A4E86, false, 0);
	button(c, OPT_OK, "A", "OK", 0x16A6E8, 0x0B5C86, false, 0);
}

/* a piece of the touch screen made smaller (num / den: 3 / 4 = three quarters), each pixel the mean of those it covers */
static void blit_bottom_scaled(const LR3DSCanvas* c, int x, int y, int w, int h, int dx, int dy, int num, int den) {
	if (!src) return;
	const int k = c->k, W = w * k * num / den, H = h * k * num / den;
	for (int j = 0; j < H; j++) {
		const int ty = dy * k + j;
		if (ty < 0 || ty >= (int) c->h) continue;
		const int y0 = j * den / num, y1 = ((j + 1) * den + num - 1) / num;
		for (int i = 0; i < W; i++) {
			const int tx = dx * k + i;
			if (tx < 0 || tx >= (int) c->w) continue;
			const int x0 = i * den / num, x1 = ((i + 1) * den + num - 1) / num;
			unsigned sum[3] = {0, 0, 0}, n = 0;
			for (int v = y0; v < y1; v++)
				for (int u = x0; u < x1; u++) {
					const uint8_t* q = src + ((size_t) ((BY + y) * k + v) * srcWidth + (size_t) (BX + x) * k + u) * 4;
					sum[0] += q[0], sum[1] += q[1], sum[2] += q[2], n++;
				}
			uint8_t* o = c->px + ((size_t) ty * c->w + tx) * 4;
			o[0] = (uint8_t) (sum[0] / n), o[1] = (uint8_t) (sum[1] / n), o[2] = (uint8_t) (sum[2] / n), o[3] = 255;
		}
	}
}

/* the keyboard: the game's own name line and keys, laid on the top screen above its question */
static const int KBD_NAME[4] = {40, 14, 260, 22}, KBD_KEYS[4] = {12, 48, 300, 184};
#define KBD_NAME_X 70
#define KBD_NAME_Y 0
#define KBD_KEYS_X 65
#define KBD_KEYS_Y 23
#define KBD_W (KBD_KEYS[2] * 9 / 10)
#define KBD_H (KBD_KEYS[3] * 9 / 10)

static void draw_keyboard(const LR3DSCanvas* c) {
	/* (the keys at nine tenths, to stay above the game's question) */
	lr3dsui_box(c, KBD_KEYS_X - 8, KBD_NAME_Y, KBD_W + 16, KBD_KEYS_Y + KBD_H - KBD_NAME_Y + 4, 8, 0xF4F4F4, 0x8CDEF2, 2);
	blit_bottom(c, KBD_NAME[0], KBD_NAME[1], KBD_NAME[2], KBD_NAME[3], KBD_NAME_X, KBD_NAME_Y);
	blit_bottom_scaled(c, KBD_KEYS[0], KBD_KEYS[1], KBD_KEYS[2], KBD_KEYS[3], KBD_KEYS_X, KBD_KEYS_Y, 9, 10);
}

/* a Pokédex entry: the top screen's Pokémon moved left, the touch screen beside it at three quarters (its buttons with it) */
#define PAGE_X 154
#define PAGE_Y 28

static void draw_dex_page(const LR3DSCanvas* c, bool shift) {
	const int k = c->k;
	if (shift)
	/* (the Pokémon, the top screen's middle, to its left part) */
	for (int j = 0; j < (int) c->h; j++)
		memmove(c->px + (size_t) j * c->w * 4, c->px + ((size_t) j * c->w + 110 * k) * 4, (size_t) 180 * k * 4);
	lr3dsui_box(c, PAGE_X - 4, PAGE_Y - 4, 248, 188, 8, 0x14303A, 0x8CDEF2, 2);
	blit_bottom_scaled(c, 0, 0, 320, 240, PAGE_X, PAGE_Y, 3, 4);
}

static const int ASK_YES[4] = {262, 104, 120, 32}, ASK_NO[4] = {262, 142, 120, 32};

static void draw_overlay(const LR3DSCanvas* c) {
	const LR3DSScreen* s = &lr3ds_screen;
	const int cur = cursor_of(s->field);
	if (s->field == LR3DS_FIELD_BAG) {
		draw_bag(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_BAGMENU) {
		draw_bag_menu(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_SUMMARY || s->field == LR3DS_FIELD_SUMMOVES) {
		draw_summary(c, s->field, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_DEXPICK) {
		draw_dex_pick(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_DEXLIST) {
		draw_dex_list(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_DEXGRID) {
		draw_dex_grid(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_CARD) {
		static const char* const KEYS[] = {"< > Tampons", "A Aspect/Photo", "B Retour"};
		legend(c, KEYS, 3);
		return;
	}
	if (s->field == LR3DS_FIELD_PHOTO) {
		static const char* const KEYS[] = {"Y Zoom", "L R Pivoter", "Haut Bas", "A Photo", "B Retour"};
		legend(c, KEYS, 5);
		return;
	}
	if (s->field == LR3DS_FIELD_OPTIONS) {
		draw_options(c, cur);
		return;
	}
	if (s->field == LR3DS_FIELD_KEYBOARD) {
		draw_keyboard(c);
		return;
	}
	if (s->field == LR3DS_FIELD_DEXSEARCH || s->field == LR3DS_FIELD_PANEL) {
		draw_dex_page(c, false);
		return;
	}
	if (s->field == LR3DS_FIELD_DEXPAGE) {
		draw_dex_page(c, true);
		return;
	}
	if (s->field == LR3DS_FIELD_YESNO) {
		/* (beside the game's question, as its own Oui / Non sit on the top screen elsewhere) */
		button(c, ASK_YES, NULL, "Oui", 0x2DB34A, 0x16702A, cur == 0, 0xFFFFFF);
		button(c, ASK_NO, NULL, "Non", 0xD8283A, 0x7E1220, cur == 1, 0xFFFFFF);
		return;
	}
	if (s->field == LR3DS_FIELD_OPTASK) {
		lr3dsui_dim(c, 140);
		lr3dsui_box(c, 60, 60, 280, 150, 12, 0xFFFDF4, 0x5A4A2C, 3);
		lr3dsui_text_center(c, 200, 82, "Appliquer les changements ?", 0x3A3020, LR3DSUI_NO_SHADOW);
		button(c, YES_BTN, NULL, "Oui", 0x2DB34A, 0x16702A, cur == 0, 0x3A3020);
		button(c, NO_BTN, NULL, "Non", 0xD8283A, 0x7E1220, cur == 1, 0x3A3020);
		return;
	}
	lr3dsui_dim(c, 92);
	if (s->field == LR3DS_FIELD_XMENU) {
		lr3dsui_text(c, 14, 6, "Menu", 0xFFFFFF, 0x202020);
		for (int i = 0; i < 6; i++) {
			int x, y;
			tile_place(i, &x, &y);
			const bool on = cur == i;
			if (on) lr3dsui_box(c, x - 3, y - 3, TILE_W + 6, TILE_H + 6, 12, 0xFFFFFF, 0xFFFFFF, 0);
			lr3dsui_box(c, x, y, TILE_W, TILE_H, 10, TILES[i].fill, TILES[i].frame, 2);
			lr3dsui_text_center(c, x + TILE_W / 2, y + (TILE_H - LR3DSUI_LINE) / 2, xy() && i == 4 ? "Sauvegarder" : TILES[i].name,
			                    0xFFFFFF, 0x202020);
			if (on) arrow(c, x + 8, y + TILE_H / 2, 0xFFFFFF);
		}
		button(c, BACK_BTN, "B", "Retour", 0x3C8FE0, 0x1A4E86, false, 0);
		if (!xy()) button(c, SAVE_BTN, "Y", "Sauvegarder", 0x16A6E8, 0x0B5C86, false, 0);
	} else if (s->field >= LR3DS_FIELD_PARTY) {
		draw_party(c, s->field, cur);
	} else if (s->field == LR3DS_FIELD_SAVE) {
		lr3dsui_box(c, 60, 60, 280, 150, 12, 0xFFFDF4, 0x5A4A2C, 3);
		if (s->saving) {
			lr3dsui_text_center(c, 200, 122, "Sauvegarde en cours…", 0x3A3020, LR3DSUI_NO_SHADOW);
		} else {
			lr3dsui_text_center(c, 200, 82, "Sauvegarder la partie ?", 0x3A3020, LR3DSUI_NO_SHADOW);
			button(c, YES_BTN, NULL, "Oui", 0x2DB34A, 0x16702A, cur == 0, 0x3A3020);
			button(c, NO_BTN, NULL, "Non", 0xD8283A, 0x7E1220, cur == 1, 0x3A3020);
		}
	}
}

static bool inside(const int b[4], double x, double y) { return x >= b[0] && x < b[0] + b[2] && y >= b[1] && y < b[1] + b[3]; }

static void tap_at(int x, int y) {
	LOG("menu: tap %d,%d (screen %d)", x, y, lr3ds_screen.field);
	lr3ds_screen.tapX = x, lr3ds_screen.tapY = y, lr3ds_screen.tapFrames = 8;
}

/* A touch on Capsule's menu: the game's own button tapped on the hidden touch screen (or B) */
static void overlay_touch(double x, double y) {
	LR3DSScreen* s = &lr3ds_screen;
	if (s->field == LR3DS_FIELD_XMENU) {
		for (int i = 0; i < 6; i++) {
			int tx, ty;
			tile_place(i, &tx, &ty);
			const int b[4] = {tx, ty, TILE_W, TILE_H};
			if (inside(b, x, y)) {
				if (xy()) tap_at(XY_TILE_TAP[i][0], XY_TILE_TAP[i][1]);
				else tap_at(TILES[i].tap[0], TILES[i].tap[1]);
				s->pressedSince |= 1u << 8;
				return;
			}
		}
		if (inside(SAVE_BTN, x, y)) tap_at(280, 224);
		else if (inside(BACK_BTN, x, y)) press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_PARTY || s->field == LR3DS_FIELD_PROMPT) {
		for (int i = 0; i < teamCount; i++) {
			int cx, cy;
			card_place(i, &cx, &cy);
			const int b[4] = {cx, cy, CARD_W, CARD_H};
			if (inside(b, x, y)) {
				if (xy()) tap_at(XY_SLOT_TAP[i][0], XY_SLOT_TAP[i][1]);
				else tap_at(SLOT_TAP[i][0], SLOT_TAP[i][1]);
				s->pressedSince |= 1u << 8;
				return;
			}
		}
		if (s->field == LR3DS_FIELD_PARTY && inside(ORDER_BTN, x, y)) press(1), s->pressedSince |= 1u << 1;
		else if (s->field == LR3DS_FIELD_PARTY && inside(ITEMS_BTN, x, y)) press(9), s->pressedSince |= 1u << 9;
		else if (y >= 200) press(0); /* (Retour, or the question's bar: back) */
	} else if (xy() && s->field == LR3DS_FIELD_MONMENU) {
		for (int i = 0; i < s->pxButtons; i++) {
			const int b[4] = {200, 66 + i * 30, 188, 26};
			if (inside(b, x, y)) {
				tap_at(275, xy_menu_y(i));
				return;
			}
		}
		press(0);
	} else if (s->field == LR3DS_FIELD_MONMENU || s->field == LR3DS_FIELD_OBJMENU) {
		for (int i = 0; i < 4; i++) {
			int b[4];
			menu_button_place(i, b);
			if (inside(b, x, y)) {
				tap_at(MENU_TAP[i][0], MENU_TAP[i][1]);
				return;
			}
		}
		press(0); /* (outside them: back) */
	} else if (s->field == LR3DS_FIELD_BAG) {
		if (inside(POCKET_PREV, x, y)) queue_key(6);
		else if (inside(POCKET_NEXT, x, y)) queue_key(7);
		else if (y >= BAG_Y + 24 && x >= BAG_X && x < BAG_X + BAG_W) {
			/* an item: the game's cursor taken there, then A */
			const int cur = cursor_of(LR3DS_FIELD_BAG), row = (int) ((y - BAG_Y - 24) / BAG_ROW);
			const int to = bag_first(cur < 0 ? 0 : cur) + row;
			if (cur < 0 || row >= BAG_ROWS || to >= bagCount) return;
			for (int d = cur; d < to; d++) queue_key(5);
			for (int d = cur; d > to; d--) queue_key(4);
			queue_key(8);
		} else if (y < BAG_Y) press(0); /* (above the list: back) */
	} else if (s->field == LR3DS_FIELD_BAGMENU) {
		for (int k = 0; k < s->bagMenuButtons; k++) {
			int b[4];
			bag_menu_button(k, b);
			if (inside(b, x, y)) {
				/* its button on the touch screen (the last ones at the bottom) */
				tap_at(250, 224 - (s->bagMenuButtons - 1 - k) * 28);
				return;
			}
		}
		press(0); /* (outside them: back) */
	} else if (s->field == LR3DS_FIELD_SUMMARY) {
		/* the moves' panel: their details (A, the game's "Capacités"); elsewhere back */
		if (x < 198 && y >= 126) press(8);
		else press(0);
	} else if (s->field == LR3DS_FIELD_SUMMOVES) {
		if (x >= 200 && y < 100) {
			/* a move: the game's own on the touch screen */
			const int k = (int) ((y - 5) / 23);
			if (k >= 0 && k < 4) tap_at(260, 30 + 48 * k);
		} else press(0);
	} else if (s->field == LR3DS_FIELD_DEXPICK) {
		const int h = 8 + s->dexRows * DEX_ROW, r = (int) ((y - (236 - h + 4)) / DEX_ROW);
		if (x >= DEX_X && x < DEX_X + DEX_W && y >= 236 - h + 4 && r >= 0 && r < s->dexRows) {
			tap_at(200, DEXPICK_ROW[r]), s->dexKind = r;
			s->pressedSince |= 1u << 8;
		} else if (y < 236 - h) press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_DEXLIST) {
		if (x >= DEXL_X && y >= 6) {
			/* an entry: the game's cursor taken there (then A, on the one it's on) */
			const int cur = cursor_of(LR3DS_FIELD_DEXLIST), r = (int) ((y - 6) / DEXL_ROW);
			if (cur < 0 || r >= DEXL_ROWS) return;
			const int to = dex_first(cur) + r;
			if (to >= dexCount) return;
			if (to == cur) queue_key(8);
			for (int d = cur; d < to; d++) queue_key(5);
			for (int d = cur; d > to; d--) queue_key(4);
		} else press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_DEXGRID) {
		const int rows = (dexCount + 14) / 15, col = (int) ((x - DEXG_X) / DEXG_CELL), row = (int) ((y - DEXG_Y) / DEXG_CELL);
		const int cur = cursor_of(LR3DS_FIELD_DEXGRID);
		if (x >= DEXG_X && y >= DEXG_Y && col < 15 && row < rows && cur >= 0) {
			/* a cell: the game's cursor taken there, a row then a column at a time */
			const int to = row * 15 + col;
			if (to >= dexCount) return;
			for (int d = cur / 15; d < row; d++) queue_key(5);
			for (int d = cur / 15; d > row; d--) queue_key(4);
			for (int d = cur % 15; d < col; d++) queue_key(7);
			for (int d = cur % 15; d > col; d--) queue_key(6);
		} else if (x < DEXG_X - 6 || y > DEXG_Y + rows * DEXG_CELL + 6) press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_OPTIONS) {
		const int r = (int) ((y - OPT_Y) / OPT_ROW);
		if (y >= OPT_Y && r < 5 && x >= OPT_X && x < OPT_X + OPT_W) {
			/* the value's arrows (the game's), else the row */
			const int vx = OPT_X + OPT_W - 162;
			if (x >= vx && x < vx + 30) tap_at(166, 32 * r + 19);
			else if (x >= vx + 128) tap_at(308, 32 * r + 19);
			else tap_at(100, 32 * r + 19);
		} else if (inside(OPT_OK, x, y)) tap_at(315, 226);
		else if (inside(OPT_BACK, x, y)) press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_DEXPAGE || s->field == LR3DS_FIELD_DEXSEARCH || s->field == LR3DS_FIELD_PANEL) {
		/* the page: the same place on the touch screen; elsewhere back */
		if (x >= PAGE_X && x < PAGE_X + 240 && y >= PAGE_Y && y < PAGE_Y + 180)
			tap_at((int) ((x - PAGE_X) * 4 / 3), (int) ((y - PAGE_Y) * 4 / 3));
		else press(0), s->pressedSince |= 1u;
	} else if (s->field == LR3DS_FIELD_KEYBOARD) {
		/* a key: the same place on the touch screen */
		if (x >= KBD_KEYS_X && x < KBD_KEYS_X + KBD_W && y >= KBD_KEYS_Y && y < KBD_KEYS_Y + KBD_H)
			tap_at((int) ((x - KBD_KEYS_X) * 10 / 9) + KBD_KEYS[0], (int) ((y - KBD_KEYS_Y) * 10 / 9) + KBD_KEYS[1]);
	} else if (s->field == LR3DS_FIELD_YESNO) {
		if (inside(ASK_YES, x, y)) tap_at(200, 90);
		else if (inside(ASK_NO, x, y)) tap_at(200, 150);
	} else if (s->field == LR3DS_FIELD_OPTASK) {
		if (inside(YES_BTN, x, y)) tap_at(255, 108);
		else if (inside(NO_BTN, x, y)) tap_at(255, 136);
	} else if (s->field == LR3DS_FIELD_CARD || s->field == LR3DS_FIELD_PHOTO) {
		if (y >= 214) press(0), s->pressedSince |= 1u;
		else if (s->field == LR3DS_FIELD_CARD) queue_key(x < 200 ? 6 : 7);
	} else if (s->field == LR3DS_FIELD_SAVE && !s->saving) {
		if (inside(YES_BTN, x, y)) tap_at(257, 66), s->pressedSince |= 1u << 8, s->saving = true;
		else if (inside(NO_BTN, x, y)) tap_at(257, 95);
	}
}

void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height) {
	LR3DSScreen* s = &lr3ds_screen;
	field_frame(s, rgba, width, height);
	/* (no battle in the game's menus: their POKéMON screen isn't a battle's team screen) */
	s->menu = rgba && !s->menuFlow ? menu_of(rgba, width, height) : LR3DS_MENU_NONE;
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
	const bool overlay = lr3ds_screen_overlay();
	/* the top screen alone: the first 240 (x k) rows */
	if ((!lr3ds_screen.bottom || f <= 0) && !overlay) return rgba;
	const size_t need = (size_t) 400 * k * 240 * k * 4;
	if (viewSize < need) {
		uint8_t* v = realloc(view, need);
		if (!v) return NULL;
		view = v, viewSize = need;
	}
	if (overlay && (!lr3ds_screen.bottom || f <= 0)) {
		/* Capsule's menu over the top screen */
		memcpy(view, rgba, need);
		const LR3DSCanvas c = {view, 400 * k, 240 * k, k};
		src = rgba, srcWidth = width;
		draw_overlay(&c);
		return view;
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
	if (!s->bottom || s->closing) {
		/* Capsule's menu: its buttons; else the top screen isn't one to touch */
		if (press && lr3ds_screen_overlay())
			overlay_touch((appX + 32767) / 65534.0 * 400.0, (appY + 32767) / 65534.0 * 240.0);
		return false;
	}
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
