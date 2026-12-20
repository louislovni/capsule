/* lr_3ds_screen.h: a 3DS game on one screen (the bridge's: Azahar keeps drawing both, its default layout, 400x480:
 * the top screen 400x240, the bottom one 320x240 under it from x 40), and a Pokémon battle's menu driven from the
 * top one: the apps draw its moves (the assistant's JSON, "screen"), the bridge taps the bottom screen for them.
 *
 * On one screen the picture is always the top screen's size (400x240 x the scale). The bottom screen comes as a window
 * over it, the top one dimmed round it, when the game needs it: a battle's team / bag screens that the apps' panel
 * isn't driving, a menu screen of Ultra Sun / Ultra Moon that Capsule doesn't draw yet, or L3. A tap on the dimmed sides
 * or L3 closes it; one the bridge opened closes by itself when its screen goes.
 *
 * Ultra Sun / Ultra Moon's own menus are Capsule's instead, drawn over the top screen (the touch screen never shown):
 * the X menu and the save window so far, the game's cursor followed, the game driven by its buttons (they work there)
 * or by taps on the hidden touch screen. */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* The menu on the bottom screen, from its colours: none, a battle's (Attack / Bag / Run / Pokémon), its moves, the
   bag's pockets, a pocket's items, an item (Use), the team (to switch or for an item), one creature of it */
enum {
	LR3DS_MENU_NONE, LR3DS_MENU_BATTLE, LR3DS_MENU_MOVES, LR3DS_MENU_BAG, LR3DS_MENU_ITEMS, LR3DS_MENU_ITEM,
	LR3DS_MENU_TEAM, LR3DS_MENU_MON, LR3DS_MENU_PICK /* (Sun / Moon / Ultra: the team for an item) */
};

/* Ultra Sun / Ultra Moon's screens on the touch screen that Capsule draws itself: none, the X menu, the save window */
enum {
	LR3DS_FIELD_NONE, LR3DS_FIELD_XMENU, LR3DS_FIELD_SAVE,
	LR3DS_FIELD_PARTY,   /* the POKéMON screen: the team */
	LR3DS_FIELD_PROMPT,  /* the same, choosing one to move (Y) or whose item to move (X) */
	LR3DS_FIELD_MONMENU, /* one of them chosen: Résumé, Soigner, Objet, Retour */
	LR3DS_FIELD_OBJMENU, /* its item: Utiliser/Donner, Prendre, Déplacer, Retour */
	LR3DS_FIELD_BAG,     /* the bag: a pocket's list (the pocket told by the top screen's colours) */
	LR3DS_FIELD_BAGMENU, /* an item of it chosen: Utiliser, Donner, Ajouter au Fourre-Tout, Retour (or without Utiliser) */
	LR3DS_FIELD_SUMMARY, /* a Pokémon's summary (its stats on the top screen; its moves and ability Capsule's) */
	LR3DS_FIELD_SUMMOVES, /* the same, its moves chosen (one's details on the top screen; their order changed) */
	LR3DS_FIELD_DEXPICK, /* the Pokédex: which of its dexes (Alola's, the islands' ones found so far) */
	LR3DS_FIELD_DEXLIST, /* one of them: its list (the one picked on the top screen) */
	LR3DS_FIELD_DEXGRID, /* an island's: a grid of 15 a row (the island's map and the one picked on the top screen) */
	LR3DS_FIELD_CARD,    /* the trainer card (on the top screen; its stamps' book below) */
	LR3DS_FIELD_PHOTO,   /* its photo: the trainer on the top screen, the buttons' help below */
	LR3DS_FIELD_OPTIONS, /* the options: five rows (their help on the top screen) */
	LR3DS_FIELD_OPTASK,  /* leaving them changed: apply? Oui / Non */
	LR3DS_FIELD_KEYBOARD, /* the keyboard (a name to write: the player's, a Pokémon's, a box's), wherever it comes */
	LR3DS_FIELD_DEXPAGE, /* a Pokédex entry: its page, its forms and cry, its habitat (the Pokémon on the top screen) */
	LR3DS_FIELD_DEXSEARCH, /* its search: the criteria, a criterion's choices (what's found on the top screen) */
	LR3DS_FIELD_YESNO,   /* a question's Oui / Non (the question on the top screen: a nickname?...), wherever it comes */
	LR3DS_FIELD_PANEL    /* a screen shown beside the top one at three quarters, touched as itself (X / Y's bag...) */
};

/* The apps' actions: 0-3 a move, 4 the bag, 5 run, 6 Pokémon (their buttons), LR3DS_ACT_BACK the Back button,
   LR3DS_ACT_SWITCH + 0-5 that creature in, LR3DS_ACT_ITEM + pocket (0 HP/PP, 1 balls, 2 status, 3 battle) << 12 +
   its place in the pocket << 3 + the creature it's for (0-5; 7 none) */
#define LR3DS_ACT_BACK 7
#define LR3DS_ACT_SWITCH 0x100
#define LR3DS_ACT_ITEM 0x10000

typedef struct {
	bool single;     /* one screen */
	bool bottom;     /* the bottom screen's window open */
	bool autoOpen;   /* opened by the bridge: closed when its screen goes */
	int autoWhy;     /* (1: a battle's screen, 2: a menu screen Capsule doesn't draw) */
	int fade;        /* the window coming in / going out: 0 (none) .. LR3DS_FADE (all there) */
	bool closing;    /* (going out) */
	int menu;        /* LR3DS_MENU_* (of the last frame) */
	int action;      /* a battle action going on (LR3DS_ACT_*): -1 none */
	int step, wait;  /* its progress: frames since the last tap */
	int cool, page, total;
	int tapped, lastMenu, stable; /* the menu tapped on; the last frame's, for how many frames */
	bool gen7, oras;             /* Sun / Moon / Ultra, Omega Ruby / Alpha Sapphire: their own screens */
	unsigned keys;               /* buttons held for an action (libretro's bits) */
	int keyFrames, presses, pressCool;
	unsigned battleAgo;          /* frames since a battle's menu was seen */
	int failFrames, failMenu;    /* an action given up (shown 3 s): the menu it was on */      /* a press going on (4 down, 4 up); how many made on this screen */
	int tapX, tapY;  /* a tap going on (the bottom screen's pixels), tapFrames left of it */
	int tapFrames;
	/* Ultra Sun / Ultra Moon's menus (lr_3ds_screen.c's "Capsule's menus") */
	uint32_t title;              /* the game's title id's low word (0x1B5000 Ultra Sun) */
	const uint8_t* ram;          /* its FCRAM (the bridge's, each frame), ramSize bytes */
	size_t ramSize;
	int field;                   /* LR3DS_FIELD_*: of the last frame */
	int lastField;               /* the last one seen (not NONE) */
	bool menuFlow;               /* in the game's menus (from the X menu until back on the map) */
	unsigned pressedSince;       /* the buttons pressed since lastField was seen */
	int unknownFrames;           /* frames in the menus on a screen Capsule doesn't draw */
	bool saving;                 /* the save started (Oui): "Sauvegarde en cours" until it's done */
	int promptKind, promptStep;  /* PROMPT: 0 a Pokémon to move, 1 an item; 0 which, 1 where to */
	int promptPick;              /* (the one picked: where to) */
	int pocket;                  /* BAG: 0 Soins, 1 Objets, 2 CT, 3 Baies, 4 Objets rares, 5 Fourre-Tout */
	unsigned queue[24];          /* buttons Capsule presses one after another for a touch (libretro's bit numbers) */
	int queueN, queueWait;
	int moveCursor, moveStep, movePicked;
	int dexKind, dexRows, optCursor, askCursor;
	bool kbdFlow;
	int pxCursor, pxButtons, pxPartySel, pxSumMon; /* X / Y: the cursor read from the red frame, its menu's buttons, the Pokémon chosen */ /* the menus' flow on when the keyboard came (else it ends with it) */ /* the dex open (0 Alola...), how many there are so far */    /* SUMMOVES: the game's arrow on which (the last seen); 1: where to put the one picked */
	int bagMenuButtons, bagMenuCursor; /* BAGMENU: 3 or 4 buttons; the game's arrow on which (the last seen: it blinks) */
} LR3DSScreen;

extern LR3DSScreen lr3ds_screen;
/* (the bridge's log: the actions' taps and presses, what they were given up on) */
extern void (*lr3ds_log)(const char* fmt, ...);
/* An action given up: the picture it was on, for the journal's reader (the bridge writes it beside the journal) */
extern void (*lr3ds_dump)(const uint8_t* rgba, unsigned width, unsigned height);

/* Ultra Sun / Ultra Moon: Capsule's menu over the top screen now (the touch screen hidden) */
bool lr3ds_screen_overlay(void);

/* The picture's scale (1-3: both screens, 400k x 480k), 0: not one of the 3DS core's */
int lr3ds_screen_scale(unsigned width, unsigned height);
/* Each frame, the whole picture (width x height, R G B A): the menu seen, the action's next step */
void lr3ds_screen_frame(const uint8_t* rgba, unsigned width, unsigned height);
/* The picture shown: the whole one, or one screen copied into view (its size into *w, *h); NULL: the whole */
const uint8_t* lr3ds_screen_view(const uint8_t* rgba, unsigned width, unsigned height, unsigned* w, unsigned* h);
/* The pointer the core gets: the app's (over the picture shown), or the bridge's taps. True: pressed. */
bool lr3ds_screen_pointer(bool appDown, int appX, int appY, int* x, int* y);
/* The joypad (libretro's bits) and the last frame's: L3 opens / closes the window, X opens it in Sun / Moon / Ultra */
void lr3ds_screen_keys(unsigned keys, unsigned last);
/* The bottom screen's window opened or closed (automatic: by the bridge, for a battle's screen) */
void lr3ds_screen_open(bool open, bool automatic);
#define LR3DS_FADE 6
/* An action from the apps' battle panel (LR3DS_ACT_*) */
void lr3ds_screen_action(int action);
