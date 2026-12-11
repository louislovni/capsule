// The types the cores' HUD, settings and quick menu share: the settings (pd_settings.h loads and saves them), the
// HUD's parts and looks, the party palette. (PokeDaisy's companion drawn from them is gone: Capsule's assistant is the app's.)
#ifndef PD_UI_H
#define PD_UI_H

#include <stdbool.h>

#include "pd_canvas.h"
#include "pd_game.h"
#include "pd_games.h"
#include "pd_snapshot.h"

#define PD_UI_WIDTH 320
#define PD_UI_HEIGHT 240

enum pd_tab {
    PD_TAB_PARTY,
    PD_TAB_BAG,
    PD_TAB_MAP,
    PD_TAB_GUIDE,
    PD_TAB_DEX,
    PD_TAB_BATTLE,
    PD_TAB_SETTINGS,
    PD_TAB_CARD,
    PD_TAB_STATES,
    PD_TAB_BOXES,
    PD_TAB_NUZLOCKE,
    PD_TAB_ACHIEVEMENTS,
    PD_TAB_COUNT,
};

// How the game fills the top screen.
enum pd_screen_mode {
    PD_SCREEN_PIXEL,   // 1x, pixel for pixel
    PD_SCREEN_SHARP_125, // 1.25x, sharp bilinear
    PD_SCREEN_SHARP,   // 1.5x (fills the height), sharp bilinear
    PD_SCREEN_STRETCH, // the whole 400x240, sharp bilinear
    PD_SCREEN_MODES,
};

// How the game fills a host's screen, where the host can draw past the game's
// edges (pd_host_info.hasExpand; the Linux host: the app's ASPECT > EXPAND).
enum pd_aspect {
    PD_ASPECT_ORIGINAL, // the game's own picture, centred
    PD_ASPECT_EXPAND,   // the overworld rebuilt to the screen's edges, same scale
    PD_ASPECT_ZOOM_OUT, // EXPAND one whole scale smaller: more of the map
    PD_ASPECTS,
};

#define PD_FF_MIN 2
// plorpOS: the fast-forward speeds offered (the app's RATES less 1.5x), 0 = MAX: as many frames as a
// screen refresh has time for.
#define PD_FF_CHOICES 8
extern const int PD_FF_SPEEDS[PD_FF_CHOICES];
int pd_ff_index(int speed);

// plorpOS: how ORIGINAL's picture fills the screen - whole pixels, the largest 3:2, or all of it.
enum pd_scaling { PD_SCALE_INTEGER, PD_SCALE_FIT, PD_SCALE_STRETCH, PD_SCALINGS };

// What the player set; the host loads and saves it (pd_settings.h).
struct pd_settings {
    int screenMode; // enum pd_screen_mode
    int ffSpeed;    // PD_FF_MIN..PD_FF_MAX
    int guideNotice; // a bit per game kind whose GUIDE notice was accepted
    int aspect;      // enum pd_aspect (hosts with hasExpand only)
    bool autoZoom;   // AUTO ZOOM IN: ZOOM OUT steps back in off the plain overworld
    bool wildOff;    // WILD ENCOUNTERS off (hosts that can: the Linux host's quick menu)
    int tabBar;      // TAB BAR: a bit per enum pd_tab on the bar (PARTY .. DEX, CARD); the rest open from MORE
    bool showPerf;   // FPS / CPU in the corner of the game (hosts with hasPerf)
    bool hud;        // HUD over the overworld (hosts with hasHud) ...
    int hudHidden;   // ... less these parts: a bit per enum pd_hud_part
    int hudLayout;   // enum pd_hud_layout (the app's FieldHudLayout)
    int hudLook;     // enum pd_hud_look (FieldHudLook)
    int hudSize;     // enum pd_hud_size (FieldHudSize)
    // plorpOS (its in-game menu writes these too):
    int scaling;     // enum pd_scaling, ASPECT ORIGINAL's picture
    bool ffAudio;    // the game's sound sped up under fast-forward, else silent
    bool rewind;     // REWIND: the last ~20 s kept for the rewind hotkey
    bool runIndoors; // RUN INDOORS: every map lets the player run
    bool lcdFilter;  // optional host LCD display mask
    bool quickGrid;  // hosts with hasQuickMenu: false = RING, true = GRID
    // Hosts with hasButtonRows: the pad buttons for the quick menu, the companion and the HUD cursor (enum pd_button).
    int quickBtn, companionBtn, hudBtn;
    // The 3DS's (the companion's SETTINGS rows on hosts that show them):
    bool hideHints;  // BATTLE HINTS off
    bool oneTapMoves; // ONE-TAP MOVES: the moves on the action menu where FIGHT is
    bool battleGen5;  // BATTLE STYLE: GEN 5 (Black / White's touch screen); off = GEN 4
    bool noBattleInfo;    // BATTLE INFO off: the battle buttons alone, no INFO / SUGGESTIONS or move ratings
    bool battleInfoFirst; // BATTLE VIEW: INFO; off = BUTTONS (what the BATTLE tab opens on)
    bool expandOff;       // the one-time switch from 1.6.0's EXPAND to SHARP 1.5x done (1.6.1; ctr/main.c): a later pick stays
    bool flyClassic;      // FLY STYLE: CLASSIC (the game's own FLY); off = SCENIC, flown over the field where the game can
    bool flightAnywhere;  // FLIGHT AREA: ANYWHERE; off = VISITED, the app's WHERE YOU'VE BEEN (only the maps this save has seen)
    int flightVehicle;    // FLY ON: linux/flight.h's enum flight_vehicle (0 the game's bird)
    int gameSpeed;   // GAME SPEED: an index into PD_GAME_SPEEDS
    int gameVolume;  // GAME VOLUME: 20 ... 100
    bool gameMuted;  // MUTE GAME
    bool autoRun;    // AUTO-RUN: B held for the player while walking
    bool darkMode;   // DARK MODE
    bool dayNight;   // DAY AND NIGHT: the field tinted by the time of day (hosts with hasDayNight)
    bool ffNormal;   // FF MODE: NORMAL; off = SMART, 1x while the game waits for the player
    bool cheats;     // CHEATS: the game's file's codes on
    int theme;       // THEME: a pd_themes[] id
    bool libraryGrid;    // the library's VIEW: GRID; off = LIST
    bool libraryRecent;  // the library's SORT: LAST PLAYED; off = NAME
    bool reusableTms;    // REUSABLE TMS: a TM stays in the bag after it teaches (ReusableTms.kt's patch)
    bool instantText;    // INSTANT TEXT: a text box's words at once (InstantText.kt's patch)
    bool tradeEvos;      // TRADE EVOS: the summary's EVOLVE for a monster that evolves by trading
    int sceneSpeed[5];   // SCENE SPEEDS (BATTLE, TEXT, MENU, BIKE, SURF) while FF is off: an index into PD_SCENE_SPEEDS, 0 = SAME
};

// NUZLOCKE's changes from its tab (PD_ACTION_NUZLOCKE_EDIT).
struct pd_nuz_run;

// SCENE SPEEDS' choices (the app's SCENE_SPEEDS): SAME = GAME SPEED's, then the speeds.
#define PD_SCENE_SPEED_COUNT 6
extern const char* const PD_SCENE_SPEEDS[PD_SCENE_SPEED_COUNT];
enum pd_scene { PD_SCENE_BATTLE, PD_SCENE_TEXT, PD_SCENE_MENU, PD_SCENE_BIKE, PD_SCENE_SURF, PD_SCENES };

enum pd_button { PD_BTN_X, PD_BTN_Y, PD_BTN_L2, PD_BTN_R2, PD_BTN_NONE, PD_BUTTONS };

// GAME SPEED's steps, as the app's SPEED_STEPS: the old five, then the slow two.
#define PD_GAME_SPEED_COUNT 7
extern const char* const PD_GAME_SPEEDS[PD_GAME_SPEED_COUNT];

// TAB BAR: at most this many tabs beside the gear (the app's MAX_BAR_TABS).
#define PD_TAB_BAR_DEFAULT (1 << PD_TAB_PARTY | 1 << PD_TAB_DEX | 1 << PD_TAB_MAP | 1 << PD_TAB_BAG | 1 << PD_TAB_GUIDE)

// The HUD's parts (the app's FieldHudPart, in its order) and SETTINGS > HUD's LAYOUT / LOOK / SIZE
// (FieldHudSettings.kt). The buttons (PC, BAG, WILD) are reached with the HUD hotkey on a host without touch.
enum pd_hud_part { PD_HUD_PARTY, PD_HUD_MAP, PD_HUD_BALLS, PD_HUD_REPEL, PD_HUD_PC, PD_HUD_BAG, PD_HUD_WILD, PD_HUD_PARTS };
enum pd_hud_layout { PD_HUD_CORNERS, PD_HUD_CORNERS_2, PD_HUD_RAILS, PD_HUD_DOCK, PD_HUD_LAYOUTS };
enum pd_hud_look { PD_HUD_GLASS, PD_HUD_WHITE_GLASS, PD_HUD_WINDOW, PD_HUD_LOOKS };
enum pd_hud_size { PD_HUD_SMALL, PD_HUD_NORMAL, PD_HUD_LARGE, PD_HUD_SIZES };

// Optional presentation data for another emulator; IDs stay native to that backend.
struct pd_party_slot_colors {
    uint32_t outline, light, fill, shade, band, stripe;
};
struct pd_party_source_palette {
    struct pd_party_slot_colors normal, selected, fainted, selectedFainted, empty;
    uint32_t text, shadow, hpFrame, hpInner, hpLabel, hpLabelShade, ball[4];
    bool hideBall, chamfer;
    int emptyAlpha; // 0 means draw the explicit empty slot
    uint32_t emptyLines;
    struct pd_hp_band hpGreen, hpYellow, hpRed, hpEmpty;
    uint32_t male, maleShadow, female, femaleShadow;
};
uint32_t pd_ui_status_color(const char* label);
struct pd_bag_palette;

#endif
