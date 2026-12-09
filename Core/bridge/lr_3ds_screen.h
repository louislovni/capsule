/* lr_3ds_screen.h: a 3DS game on one screen (the bridge's: Azahar keeps drawing both, its default layout, 400x480:
 * the top screen 400x240, the bottom one 320x240 under it from x 40), and a Pokémon battle's menu driven from the
 * top one: the apps draw its moves (the assistant's JSON, "screen"), the bridge taps the bottom screen for them. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The menu on the bottom screen, from its colours: none, a battle's (Attack / Bag / Run / Pokémon), its moves */
enum { LR3DS_MENU_NONE, LR3DS_MENU_BATTLE, LR3DS_MENU_MOVES };

typedef struct {
	bool single;     /* one screen */
	bool bottom;     /* the one shown: the bottom one */
	int menu;        /* LR3DS_MENU_* (of the last frame) */
	int action;      /* a battle action going on: -1 none, 0-3 a move, 4 bag, 5 run, 6 Pokémon */
	int step, wait;  /* its progress */
	int tapX, tapY;  /* a tap going on (the bottom screen's pixels), tapFrames left of it */
	int tapFrames;
} LR3DSScreen;

extern LR3DSScreen lr3ds_screen;

/* Each frame, the whole picture (width x height, R G B A): the menu seen, the action's next step */
void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height);
/* The picture shown: the whole one, or one screen copied into view (its size into *w, *h); NULL: the whole */
const uint8_t* lr3ds_screen_view(const uint8_t* rgba, unsigned width, unsigned height, unsigned* w, unsigned* h);
/* The pointer the core gets: the app's (over the picture shown), or the bridge's taps. True: pressed. */
bool lr3ds_screen_pointer(bool appDown, int appX, int appY, int* x, int* y);
/* An action from the apps' battle panel (0-3 a move, 4 bag, 5 run, 6 Pokémon) */
void lr3ds_screen_action(int action);
