/* Capsule's co-op in Capsule.exe's own player (windows/launcher/coop_windows.go): coop_pc.c built into
 * capsule_bridge.dll, the game's core reached through the bridge (lr_coop_*) in place of pokedaisy.exe's dlsym. All on
 * the player's one thread, as in pokedaisy.exe. */
#include "capsule_coop.h"
#include "lr_bridge.h"

static LRCore* coopCore;

static int a_available(void) { return lr_coop_available(coopCore); }
static int a_frame(uint32_t now, uint8_t* out) { return lr_coop_frame(coopCore, now, out); }
static void a_receive(const uint8_t* m, size_t n, uint32_t now) { lr_coop_receive(coopCore, m, n, now); }
static void a_stop(void) { lr_coop_stop(coopCore); }
static void a_battle_in(int type, const uint8_t* b, size_t n) { lr_coop_battle_in(coopCore, type, b, n); }
static int a_battle_out(int* type, uint8_t* out, int cap) { return lr_coop_battle_out(coopCore, type, out, cap); }
static void a_battle_link(int up) { lr_coop_battle_link(coopCore, up != 0); }
static void a_receive_slot(int slot, const uint8_t* m, size_t n, uint32_t now) { lr_coop_receive_slot(coopCore, slot, m, n, now); }
static int a_focus(void) { return lr_coop_focus(coopCore); }

/* A GBA game opened on [core]: its ROM's bytes, its battery save's file. */
void capsule_coop_bridge_game(LRCore* core, const unsigned char* rom, size_t romSize, const char* savPath) {
	static const struct capsule_coop_core k = {a_available, a_frame, a_receive, a_stop, a_battle_in,
	                                           a_battle_out, a_battle_link, a_receive_slot, a_focus};
	coopCore = core;
	capsule_coop_game(rom, romSize, savPath, &k);
}

/* The game closing (before lr_destroy). */
void capsule_coop_bridge_end(void) {
	capsule_coop_game_end();
	coopCore = 0;
}
