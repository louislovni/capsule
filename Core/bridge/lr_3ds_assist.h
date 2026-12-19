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
} LR3DSTeamMon;
/* The team from the game's memory (searched a slice a call, then kept): how many, 0 not found yet */
int lr3ds_team(const uint8_t* ram, size_t ramSize, LR3DSTeamMon out[6]);
