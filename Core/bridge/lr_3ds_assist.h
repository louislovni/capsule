/* lr_3ds_assist.h: the assistant (the apps' AssistantView, play.js) for a Pokémon 3DS game on Azahar's core: its JSON
 * built by the bridge from the game's memory (ram: its FCRAM, from Capsule's Azahar patch) or its last save. */
#pragma once

#include <stddef.h>
#include <stdint.h>

/* The JSON into out (its length), -1 for none yet. */
int lr3ds_assist(const uint8_t* ram, size_t ramSize, const char* userDir, uint64_t title, char* out, int cap);

/* The team as Capsule's own menus draw it (Ultra Sun / Ultra Moon's POKéMON screen, lr_3ds_screen.c) */
typedef struct {
	int species, level, hp, maxHp, gender; /* gender: 0 male, 1 female, 2 none */
	char name[48];                         /* its nickname, or its species' French name */
	char item[48];                         /* its held item's name ("" none) */
	char status[4];                        /* "SLP", "PSN"... or "" */
	int egg, shiny;
	uint32_t ec;                           /* its encryption constant: who it is */
	char ability[32];                      /* its ability's French name */
	int moves[4], moveType[4], pp[4], ppMax[4];
	char moveName[4][28];
} LR3DSTeamMon;
/* The team from the game's memory (searched a slice a call, then kept): how many, 0 not found yet */
int lr3ds_team(const uint8_t* ram, size_t ramSize, LR3DSTeamMon out[6]);

/* Ultra Sun / Ultra Moon's bag as its screen lists a pocket (in its order on the screen: 0 Soins, 1 Objets, 2 CT,
   3 Baies, 4 Objets rares, 5 Fourre-Tout): each item's name and count; how many, -1 the bag not found yet */
typedef struct {
	int item, count;
	char name[40];
} LR3DSBagItem;
int lr3ds_bag_pocket(const uint8_t* ram, size_t ramSize, uint32_t title, int pocket, LR3DSBagItem* out, int max);

/* Ultra Sun's Pokédex, while it's open: one of its dexes (0 Alola, 1 Mele-Mele, 2 Akala, 3 Ula-Ula, 4 Poni), its
   entries in order (0 unseen, 1 seen, 2 caught) and their species; returns how many (0: not readable) */
typedef struct {
	uint16_t species;
	uint8_t state;
} LR3DSDexEntry;
const char* lr3ds_species_name(int species); /* French, "" past the table */
int lr3ds_dex(const uint8_t* ram, size_t ramSize, uint32_t title, int dex, LR3DSDexEntry* out, int max, int* seen, int* caught);
