// What the HUD and the save code keep from the old companion's party page (pd_ui_party.c, gone with it): the party's
// Poké Ball where a game has no item icons, the status chip's colour, and EXP by level.
#include <string.h>
#include "pd_canvas.h"
#include "pd_icon.h"
#include "pd_ui.h"
#include "pd_dex.h"

// FireRed's closed party Poke Ball (PartyBall: partyfr/pokeball.png, 20x20).
static const char* const BALL[20] = {
    ".......KKKKKK.......", ".....KKKKKKKKKK.....", "....KKKRRRRRRKKK....", "...KKRRRRRRRRRRKK...",
    "..KKRRRRRRRRRRRRKK..", ".KKRRRRRRRRRRRRRRKK.", ".KKRRRRRRRRRRRRRRKK.", "KKRRRRRRKKKKRRRRRRKK",
    "KKHHHHHKKWWKKRRRRRKK", "KKKKKKKKWWWWKKKKKKKK", "KKKKKKKKWWWWKKKKKKKK", "KKWWWWWKKWWKKWWWWWKK",
    "KKWWWWWWKKKKWWWWWWKK", ".KKWWWWWWWWWWWWWWKK.", ".KKWWWWWWWWWWWWWWKK.", "..KKWWWWWWWWWWWWKK..",
    "...KKWWWWWWWWWWKK...", "....KKKWWWWWWKKK....", ".....KKKKKKKKKK.....", ".......KKKKKK.......",
};

// The party's Poke Ball, 20x20 at 1x: what the HUD draws where a game has no item icons (Ruby / Sapphire; the
// app's PixelIcons.pokeBall in FieldHud).
void pd_draw_party_ball(struct pd_canvas* c, int x, int y) {
    static const uint32_t COLORS[4] = { 0x383840, 0xE04838, 0xA83028, 0xF8F8F8 };
    static const char KEYS[] = "KRHW";
    for (int r = 0; r < 20; r++)
        for (int col = 0; BALL[r][col]; col++) {
            const char* k = strchr(KEYS, BALL[r][col]);
            if (k && BALL[r][col] != '.')
                pd_fill(c, x + col, y + r, 1, 1, COLORS[k - KEYS]);
        }
}

// The status chip (StatusChip): a darker rim around the status colour, FNT grey.
uint32_t pd_ui_status_color(const char* label) {
    return !strcmp(label, "FNT") ? 0x6B6B6B : !strcmp(label, "SLP") ? 0x8A8A8A
        : !strcmp(label, "PSN") ? 0xA259D9 : !strcmp(label, "BRN") ? 0xE0693E : !strcmp(label, "PAR") ? 0xD9C341
        : !strcmp(label, "FRZ") ? 0x56C2E6 : !strcmp(label, "TOX") ? 0x7A3EA1 : 0x8890A0;
}

// EXP at a level by growth rate (the games' gExperienceTables): medium fast, erratic, fluctuating, medium slow, fast, slow.
long pd_exp_at(int rate, int level) {
    long n = level, n3 = n * n * n;
    switch (rate) {
    case 1:
        if (n <= 50) return n3 * (100 - n) / 50;
        if (n <= 68) return n3 * (150 - n) / 100;
        if (n <= 98) return n3 * ((1911 - 10 * n) / 3) / 500;
        return n3 * (160 - n) / 100;
    case 2:
        if (n <= 15) return n3 * ((n + 1) / 3 + 24) / 50;
        if (n <= 36) return n3 * (n + 14) / 50;
        return n3 * (n / 2 + 32) / 50;
    case 3: return 6 * n3 / 5 - 15 * n * n + 100 * n - 140;
    case 4: return 4 * n3 / 5;
    case 5: return 5 * n3 / 4;
    default: return n3;
    }
}
