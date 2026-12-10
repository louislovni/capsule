/* lr_bridge: the app's host for PokeDaisy's libretro cores.
 *
 * PokeDaisy (https://github.com/lidor30/pokedaisy) builds its companion, HUD,
 * quick menu and EXPAND into its libretro core, over mGBA. This bridge owns
 * what a frontend owns: the frame, the sound, the buttons and touch, the
 * battery save and the save states. Nothing from libretro leaks through this
 * header, so Swift imports it as is.
 *
 * libretro is one core per process: create one LRCore at a time.
 * Threading: every function runs on the emulation thread, except
 * lr_audio_read / lr_audio_queued (audio thread) and lr_set_keys /
 * lr_set_pointer (any thread).
 *
 * Licensed under the GNU GPL v3 (see LICENSE).
 */
#ifndef LR_BRIDGE_H
#define LR_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Buttons, as bits of RETRO_DEVICE_ID_JOYPAD_* ids. */
enum {
	LR_KEY_B = 1 << 0,
	LR_KEY_Y = 1 << 1,
	LR_KEY_SELECT = 1 << 2,
	LR_KEY_START = 1 << 3,
	LR_KEY_UP = 1 << 4,
	LR_KEY_DOWN = 1 << 5,
	LR_KEY_LEFT = 1 << 6,
	LR_KEY_RIGHT = 1 << 7,
	LR_KEY_A = 1 << 8,
	LR_KEY_X = 1 << 9,
	LR_KEY_L = 1 << 10,
	LR_KEY_R = 1 << 11,
	LR_KEY_L2 = 1 << 12,
	LR_KEY_R2 = 1 << 13,
	LR_KEY_L3 = 1 << 14,
	LR_KEY_R3 = 1 << 15
};

typedef struct LRCore LRCore;

/* Loads a ROM on the core at corePath (a dynamic library: PokeDaisy's GB / GBA
 * core or its DS core). savePath: the battery save, read now and written by
 * lr_flush_save. dataDir: where the core keeps its own files (companion
 * settings). panel: the screen size hint for the core ("auto", "720x720"...).
 * Returns NULL when the core can't be loaded or refuses the file. */
LRCore* lr_create(const char* corePath, const char* romPath, const char* savePath, const char* dataDir,
                  const char* panel);
/* A new screen size hint (the phone turned). Call from the thread that runs the
 * frames; a GBA game's canvas follows it within a frame or two. */
void lr_set_panel(LRCore* core, const char* panel);
/* Why the last lr_create failed, in plain words (empty when it didn't). */
const char* lr_last_error(void);

/* Writes the battery save and unloads. */
void lr_destroy(LRCore* core);

void lr_reset(LRCore* core);
/* One video frame. With discardAudio (fast-forward) its sound is dropped. */
void lr_run_frame(LRCore* core, bool discardAudio);
/* The same, for a fast-forward frame that won't be shown (hideVideo): the core may leave its drawing out (the last
 * shown picture stays). */
void lr_run_frame_hidden(LRCore* core, bool discardAudio, bool hideVideo);

/* The joypad: RETRO_DEVICE_ID_JOYPAD_* bits (a 3DS's ZL / ZR: L2 / R2, bits 12 / 13). */
void lr_set_keys(LRCore* core, uint32_t keys);
/* A stick (0: left, the 3DS's circle pad; 1: right, its C-stick), -32767..32767 each axis, y down. */
void lr_set_analog(LRCore* core, int stick, int x, int y);
/* A 3DS game on one screen at a time (true) or both; L3 (bit 14) swaps which one. Set before lr_create too. */
void lr_set_single_screen(LRCore* core, bool single);
/* A 3DS game's 3D drawn at 1x (its own), 2x or 3x: set before lr_create */
void lr_set_3ds_scale(int scale);
/* A Pokémon 3DS battle, from the apps' panel over the top screen (one screen): 0-3 a move, 4 bag, 5 run, 6 Pokémon.
   The bridge taps the bottom screen for it (lr_3ds_screen.c). */
void lr_battle_action(LRCore* core, int action);
/* The battle's menu on the bottom screen (lr_3ds_screen.h's LR3DS_MENU_*): + 16 when the bottom screen is the one
   shown, + 32 while an action of the panel's goes on, + 64 (and the menu it was on << 8) an action given up (3 s) */
int lr_battle_menu(const LRCore* core);
/* (diagnostics, a 3DS game on the PC: its memory and both screens next to the core log) */
void lr_debug_dump(LRCore* core);
/* Touch on the frame, in libretro's -32767..32767 range on both axes. */
void lr_set_pointer(LRCore* core, bool pressed, int x, int y);

/* The last frame: lr_video_width x lr_video_height pixels, 4 bytes each in
 * memory order R, G, B, unused, rows lr_video_width * 4 bytes apart. */
const uint8_t* lr_video_buffer(const LRCore* core);
unsigned lr_video_width(const LRCore* core);
unsigned lr_video_height(const LRCore* core);

unsigned lr_audio_rate(const LRCore* core);
double lr_frame_rate(const LRCore* core);
/* The same in thousandths of a frame per second: for a caller that can't take a double back (Capsule.exe's Go). */
unsigned lr_frame_rate_milli(const LRCore* core);
size_t lr_audio_read(LRCore* core, int16_t* out, size_t frames);
size_t lr_audio_queued(const LRCore* core);

/* Writes the battery save if it changed since the last write. Returns false on a write error. */
bool lr_flush_save(LRCore* core);

bool lr_save_state(LRCore* core, const char* path);
bool lr_load_state(LRCore* core, const char* path);

/* Co-op presence (PokeDaisy's GBA core, Emerald in a Western language): the partner's hero on the map. The frontend
 * owns the connection; these run on the emulation thread. nowMs: a monotonic clock in ms (32 bits, wrapping).
 * lr_coop_available: the loaded game can. lr_coop_frame: after each lr_run_frame; true = out holds an update to send.
 * lr_coop_receive: an update the partner sent. lr_coop_stop: the link is gone (nothing drawn, nothing kept). */
#define LR_COOP_PRESENCE_SIZE 20
bool lr_coop_available(const LRCore* core);
bool lr_coop_frame(LRCore* core, uint32_t nowMs, uint8_t out[LR_COOP_PRESENCE_SIZE]);
void lr_coop_receive(LRCore* core, const uint8_t* message, size_t length, uint32_t nowMs);
void lr_coop_stop(LRCore* core);
/* A group of up to 4 players: partner [slot] (0..2)'s update, and the partner the joined battles and trades go with now
 * (lr_coop_battle_in / _out / _link are that one's). */
void lr_coop_receive_slot(LRCore* core, int slot, const uint8_t* message, size_t length, uint32_t nowMs);
int lr_coop_focus(const LRCore* core);

/* ÉVÉNEMENTS: the old distribution events of the running game (retail GBA carts), as JSON
 * {"events":[{"id","item","monster","where","when","have"}],"ready"} into out (cap bytes; its length, -1 = none), and one
 * of them given (its ticket in the bag, the ferry's flag set): 0 given, 1 had it, 2 not now, 3 key items full, 4 none.
 * Emulation thread, between two frames. */
int lr_events(LRCore* core, char* out, int cap);
int lr_event_give(LRCore* core, int id);
/* Co-op joined battles (English / French Emerald): the partner's messages in (types 0x0200-0x02FF), the game's out
 * (lr_coop_battle_out until it returns 0; its size, -1 if capacity is too small), and the link's state. On the
 * emulation thread, around lr_run_frame. */
#define LR_COOP_BATTLE_MAX 0x4100
void lr_coop_battle_in(LRCore* core, int type, const uint8_t* bytes, size_t length);
int lr_coop_battle_out(LRCore* core, int* type, uint8_t* out, int capacity);
void lr_coop_battle_link(LRCore* core, bool connected);

/* The companion DOCKED (PokeDaisy's GBA core): its menus (PARTY, DEX, MAP, BAG, GUIDE, SETTINGS) drawn into a canvas of
 * their own for a panel of the frontend's, while the game runs on and shows. All on the emulation thread.
 * lr_dock: the canvas's size in companion pixels (320 x 240 to 640 x 480), 0 x 0 = none. lr_dock_open: opens or closes
 * it (the game's keys are the companion's while open). lr_dock_is_open: it can close itself (B on its first page) and open
 * from the HUD. lr_dock_pixels: 0xRRGGBB, valid until the next frame; serial moves when they're drawn again.
 * lr_dock_touch: the finger, in the canvas's pixels, down while held. */
/* PokeDaisy's companion in this language ("fr"; "en" or NULL = English): its menus, words and guide. */
void lr_set_language(LRCore* core, const char* code);

/* The scene the frontend's weather and light effects follow, after a frame (PokeDaisy's GBA core): [0] the map's weather
 * (the games' WEATHER_*: 3 rain, 4 snow, 5 storm, 6 / 9 fog, 7 ash, 8 sandstorm, 2 / 12 sun, 10 / 14 underwater, 13
 * downpour; -1 unknown), [1] the map type (-1), [2] a battle, [3] the free field on screen, [4] a cave's darkness (0 lit),
 * [5..7] the day and night tint (r, g, b; 256 = day). Returns how many were written (0: no such core). */
#define LR_SCENE_VALUES 10
int lr_scene(const LRCore* core, int32_t* out, int count);

/* The night's lights on the last frame (PokeDaisy's GBA core on the field): each door and window glass as x, y, w, h in
 * the frame's own 0..1 and a kind (0 door, 1 window), 5 floats a light. Returns how many (at most max). */
#define LR_LIGHTS_MAX 32

/* BATTLE SPRITES: the player's Black / White (2) cart whose animated pictures replace a GBA battle's (Emerald),
 * or NULL to stop. Emulation thread. */
void lr_battle_sprites(LRCore* core, const char* ndsPath);
/* Capsule's companion (the assistant): the running game's team (IVs, EVs, nature, stats, moves), place and the place's
 * wild creature with their odds, as JSON into out (cap bytes). Its length; more than cap - 1 = the size needed; -1 = none
 * (a core without it, or no game read). On the emulation thread, between two frames. */
int lr_assist(LRCore* core, char* out, int cap);
/* The assistant's map: the region map with the player's head, 0xAARRGGBB pixels into out (cap of them), *w x *h.
 * 1 = drawn, -1 = out too small (*w, *h: the size needed), 0 = none. Emulation thread, between two frames. */
int lr_assist_map(LRCore* core, uint32_t* out, int cap, int* w, int* h);
/* A place on that map: what's at pixel (x, y) of lr_assist_map's picture - its name, whether the player is there, its
 * wild monster (as lr_assist's "wild") and its items with each one taken or not, as JSON ({place, here, wild, items,
 * itemsLeft, missing}). Its length (more than cap - 1: the size needed); 0 = no place there; -1 = none (no map, a core
 * or a game without it). Emulation thread, between two frames. */
int lr_assist_zone(LRCore* core, int x, int y, char* out, int cap);
/* PokeDaisy's own companion off: X, the HUD's parts and the quick menu's row ask for the app's assistant instead. */
void lr_companion_off(LRCore* core, bool off);
/* What the core asked the assistant to open (1, once): tab 0 team (+ slot), 1 the place's wild creature, 2 the bag,
 * 3 the map. Emulation thread. */
int lr_assist_request(LRCore* core, int* tab, int* slot);
/* DIFFICULTÉ (a GBA game of the third generation): 0 normal; 1 the trainers' teams with their IVs at the most, leading
 * with the monster that fares best against the player's, the battle style SET (« Défini ») in their battles; 2 EVs on
 * their best stats too. Emulation thread. */
void lr_difficulty(LRCore* core, int level);
/* The core's own HUD hidden: the app draws its own (team, map, buttons). */
void lr_hud_hidden(LRCore* core, bool hidden);
/* A DS game's screens: [small] the touch screen small in the bottom right corner over the top one, else one screen
 * (the touch screen when the game needs it). Nothing on a GBA game. Emulation thread. */
void lr_ds_layout(LRCore* core, bool small);
/* The picture's zoom (a GBA game in EXPAND): whole scales bigger (+) or smaller (-) than it fills the screen, 0 = as it
 * fills it. Emulation thread. */
void lr_zoom(LRCore* core, int step);
/* The app's HUD buttons: 1 = the game's PC. 1 = started, 0 = not here. Emulation thread. */
int lr_action(LRCore* core, int action);

/* MÉTÉO DS: the player's HeartGold / SoulSilver cart whose weather sprites replace a GBA game's rain, snow and sand, or NULL.
 * SAISONS: lr_ambience's seasons 0 off, 1 Black / White's, 2 the calendar's. Emulation thread. lr_scene's values 8 / 9 say
 * the core drew the weather / a season's particles that frame. */
void lr_weather_cart(LRCore* core, const char* ndsPath);
void lr_ambience(LRCore* core, bool dsWeather, int seasons);

/* MONSTER QUI SUIT: the party's lead walks behind the player in a GBA game, drawn from the player's HeartGold /
 * SoulSilver cart's following creature ([ndsPath]), or NULL for none. Emulation thread. */
void lr_follower(LRCore* core, const char* ndsPath);
/* MÉTÉO DYNAMIQUE: weather that comes and goes on the game's fine days (needs the weather cart, lr_weather_cart). */
void lr_dynamic_weather(LRCore* core, bool on);
/* NATURE VIVANTE: fireflies on summer nights, shooting stars, autumn morning mist, the rain and thunder heard. */
void lr_nature(LRCore* core, bool on);
/* SON EN ACCÉLÉRÉ (Gen 3 games): before each batch of FF frames, whether FF runs ([on]); true when FF sound runs now ([on]
 * and the game can have its music and sounds at 1x through FF). Then, once per frame of real time, lr_ff_audio queues that frame's sound (the FF
 * frames themselves run with discardAudio). Emulation thread. */
bool lr_ff_sound(LRCore* core, bool on);
/* SPRITES EN ACCÉLÉRÉ: the animated battle pictures (Black / White's) move by the clock, as at x1, when the game runs
 * fast (on), or a step each of its frames (off). */
void lr_ff_sprites(LRCore* core, bool on);
void lr_ff_audio(LRCore* core);
int lr_lights(const LRCore* core, float* out, int max);

bool lr_dock_available(const LRCore* core);
void lr_dock(LRCore* core, int width, int height);
void lr_dock_open(LRCore* core, bool open);
bool lr_dock_is_open(const LRCore* core);
const uint32_t* lr_dock_pixels(const LRCore* core, int* width, int* height, unsigned* serial);
void lr_dock_touch(LRCore* core, int x, int y, bool down);

#ifdef __cplusplus
}
#endif

#endif
