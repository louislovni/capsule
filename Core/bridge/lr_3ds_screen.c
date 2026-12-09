/* lr_3ds_screen.h: one screen at a time, and a battle's menu driven from the top screen (see the header).
 * Places and colours: Pokémon X / Y's bottom screen (320x240), as Capsule for Windows shows it. */
#include "lr_3ds_screen.h"

#include <stdlib.h>
#include <string.h>

LR3DSScreen lr3ds_screen = {.action = -1};

static uint8_t view[400 * 240 * 4];

/* The bottom screen in the whole picture */
#define BX 40
#define BY 240

static const uint8_t* at(const uint8_t* rgba, unsigned width, int x, int y) {
	return rgba + ((size_t) (BY + y) * width + (size_t) (BX + x)) * 4;
}

static bool red(const uint8_t* p) { return p[0] > 130 && p[1] < 90 && p[2] < 90 && p[0] > p[1] + 70; }
static bool blue(const uint8_t* p) { return p[2] > 100 && p[2] > p[0] + 50 && p[2] > p[1] + 10; }
static bool green(const uint8_t* p) { return p[1] > 90 && p[1] > p[0] + 30 && p[1] > p[2] + 30; }

static int menu_of(const uint8_t* rgba, unsigned width, unsigned height) {
	if (width < 400 || height < 480) return LR3DS_MENU_NONE;
	/* the battle's: the big red Attack button, Run's blue, Pokémon's green */
	if (red(at(rgba, width, 100, 100)) && red(at(rgba, width, 200, 115)) && blue(at(rgba, width, 159, 205)) &&
	    green(at(rgba, width, 300, 200)))
		return LR3DS_MENU_BATTLE;
	/* its moves: the blue Back button in the corner, the red button gone */
	if (blue(at(rgba, width, 300, 200)) && blue(at(rgba, width, 290, 220)) && !red(at(rgba, width, 100, 100)) &&
	    !green(at(rgba, width, 300, 200)))
		return LR3DS_MENU_MOVES;
	return LR3DS_MENU_NONE;
}

/* The places to tap */
static const int ATTACK[2] = {159, 100};
static const int MOVE[4][2] = {{78, 70}, {240, 70}, {78, 130}, {240, 130}};
static const int MAIN[3][2] = {{43, 217}, {159, 221}, {283, 217}}; /* bag, run, Pokémon */
static const int BACK[2] = {291, 221};

static void tap(const int p[2]) {
	lr3ds_screen.tapX = p[0];
	lr3ds_screen.tapY = p[1];
	lr3ds_screen.tapFrames = 10; /* 6 down, 4 up */
}

void lr3ds_screen_action(int action) {
	if (action < 0 || action > 6) return;
	lr3ds_screen.action = action;
	lr3ds_screen.step = 0;
	lr3ds_screen.wait = 0;
}

void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height) {
	LR3DSScreen* s = &lr3ds_screen;
	s->menu = rgba ? menu_of(rgba, width, height) : LR3DS_MENU_NONE;
	if (s->tapFrames > 0) {
		s->tapFrames--;
		return;
	}
	if (s->action < 0) return;
	if (++s->wait > 180) { /* (3 s without the menu awaited: given up) */
		s->action = -1;
		return;
	}
	const int a = s->action;
	if (a <= 3) {
		if (s->menu == LR3DS_MENU_BATTLE && s->step == 0) {
			tap(ATTACK);
			s->step = 1;
		} else if (s->menu == LR3DS_MENU_MOVES) {
			tap(MOVE[a]);
			s->action = -1;
		}
	} else {
		if (s->menu == LR3DS_MENU_BATTLE) {
			tap(MAIN[a - 4]);
			s->action = -1;
		} else if (s->menu == LR3DS_MENU_MOVES && s->step == 0) {
			tap(BACK);
			s->step = 1;
		}
	}
}

const uint8_t* lr3ds_screen_view(const uint8_t* rgba, unsigned width, unsigned height, unsigned* w, unsigned* h) {
	if (!lr3ds_screen.single || !rgba || width != 400 || height != 480) return NULL;
	if (!lr3ds_screen.bottom) {
		/* the top screen: the first 240 rows */
		*w = 400;
		*h = 240;
		return rgba;
	}
	for (int y = 0; y < 240; y++) memcpy(view + (size_t) y * 320 * 4, at(rgba, width, 0, y), 320 * 4);
	*w = 320;
	*h = 240;
	return view;
}

bool lr3ds_screen_pointer(bool appDown, int appX, int appY, int* x, int* y) {
	const LR3DSScreen* s = &lr3ds_screen;
	/* the whole picture's place of a bottom screen pixel, as libretro's pointer (-0x7FFF..0x7FFF) */
	if (s->tapFrames > 4) {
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
