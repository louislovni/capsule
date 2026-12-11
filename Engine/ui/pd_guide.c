// The wild monsters where the player stands (the HUD's WILD, Capsule's assistant): read from the cart's own tables
// (GBA), or Crystal's / Gen 1's. The old companion's GUIDE pages, its areas and bosses, are gone with it.
#include "pd_gb.h"
#include "pd_guide.h"
#include "pd_gb_world.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "pd_dex.h"
#include "pd_games.h"
#include "pd_tables.h"

static uint16_t u16(const uint8_t* p) {
    return (uint16_t)(p[0] | p[1] << 8);
}
static uint32_t u32(const uint8_t* p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

#define TRAINER_STRIDE 0x28
#define MAX_HEADERS 512

static int tr_stride(const struct pd_config* c) { return c->trainerStride ? c->trainerStride : TRAINER_STRIDE; }

// The cart's tables are where its config says: the probe trainer's name read where it should be.
bool pd_guide_rom_ok(const struct pd_game* g) {
    const struct pd_config* cfg = g->cfg;
    if (cfg && cfg->gb) return cfg->gb->teams != NULL || pd_gbw_for(g);  // a Game Boy guide's teams are embedded, nothing to probe
    if (!cfg || !cfg->trainers || !cfg->probeName) return false;
    if (g->randomized) return true; // retail's tables, proven by the hash; the randomizer renames the probe trainer
    size_t len = (size_t) (cfg->trainerStride ? cfg->trainerNameLen : 12);
    uint32_t at = cfg->trainers + (uint32_t) cfg->probeTrainer * tr_stride(cfg) + (cfg->trainerStride ? cfg->trainerNameOff : 4);
    if (cfg->trainerNamePtr) {
        const uint8_t* p = pd_rom_at(g, at, 4);
        if (!p) return false;
        at = u32(p);
    }
    const uint8_t* name = pd_rom_at(g, at, len);
    const uint8_t* wild = pd_rom_at(g, cfg->wildHeaders, 1);
    if (!name || !wild || *wild == 0xFF) return false;
    char decoded[64];
    pd_gen3_text(name, len, decoded, sizeof(decoded));
    return !strcmp(decoded, cfg->probeName);
}

// --- wild encounters ---

static const uint8_t LAND_ODDS[12] = { 20, 20, 10, 10, 10, 10, 5, 5, 4, 4, 1, 1 };
static const uint8_t WATER_ODDS[5] = { 60, 30, 5, 4, 1 };
static const uint8_t FISH_ODDS[10] = { 70, 30, 60, 20, 20, 40, 40, 15, 4, 1 };

static void add_slot(struct pd_wild_set* w, int method, int species, int minLv, int maxLv, int pct) {
    // A slot that can't be one (levels out of order or past 100) is dropped, as the app's merge(): TMT2 lists 11 land
    // slots, so its 12th is the next table's pointer.
    if (!species || minLv < 1 || minLv > 100 || maxLv < minLv || maxLv > 100) return;
    for (int i = 0; i < w->count[method]; i++) {
        struct pd_wild* m = &w->mons[method][i];
        if (m->species != species) continue;
        if (minLv < m->minLv) m->minLv = minLv;
        if (maxLv > m->maxLv) m->maxLv = maxLv;
        m->pct += pct;
        return;
    }
    if (w->count[method] < PD_WILD_MAX) {
        w->mons[method][w->count[method]++] = (struct pd_wild) { species, minLv, maxLv, pct };
    }
}

// The slots of one table (WildPokemonInfo -> mons), slots first..first+n-1.
static void read_table(const struct pd_game* g, uint32_t info, int first, int n, const uint8_t* odds,
                       struct pd_wild_set* w, int method) {
    const uint8_t* i = info ? pd_rom_at(g, info, 8) : NULL;
    if (!i) return;
    const uint8_t* mons = pd_rom_at(g, u32(i + 4), (size_t) (first + n) * 4);
    if (!mons) return;
    for (int s = 0; s < n; s++) {
        const uint8_t* m = mons + (first + s) * 4;
        add_slot(w, method, u16(m + 2), m[0], m[1], odds[s]);
    }
}

// Likeliest first, equal odds kept in the order they came: a stable sort, as the app's sortedByDescending.
static void sort_wild(struct pd_wild* w, int n) {
    for (int i = 1; i < n; i++) {
        struct pd_wild x = w[i];
        int j = i;
        for (; j > 0 && w[j - 1].pct < x.pct; j--) w[j] = w[j - 1];
        w[j] = x;
    }
}

// The app's GuideRomSource: a header is 4 + wildSets * a set (4 pointers, + a word when there are several), or the
// game's own shape.
#define WILD_SET_SIZE 16
static int set_stride(const struct pd_config* c) { return c->wildSets > 1 ? WILD_SET_SIZE + 4 : WILD_SET_SIZE; }
static int header_stride(const struct pd_config* c) {
    return c->wildLayout ? c->wildLayout->stride : 4 + (c->wildSets > 1 ? c->wildSets : 1) * set_stride(c);
}

// Which of the map's back-to-back headers the game reads now (the app's wildSetOf): a var's value, or the clock's night.
static int wild_set_of(const struct pd_config* c, const struct pd_snapshot* s, int group, int num) {
    for (const uint32_t* p = c->wildSetVars; p && p[0] != 0xFFFFFFFFu; p += 2)
        if (p[0] == (uint32_t) (group << 8 | num)) return pd_var(s, (int) p[1]);
    const struct pd_night_wild* n = c->nightWild;
    if (!n || group == n->skipGroup || num == n->skipNum) return 0;
    return s->hour >= 0 && s->hour <= 23 && (s->hour < n->dayFrom || s->hour > n->dayTo) ? 1 : 0;
}

// Gen 1 (Gen1World.encounters): the map's grass and surfing slots, its super rod and, where it has water, the old and good
// rods; slots of one species merged, odds summed and rounded.
static void gb_add(struct pd_wild_set* w, int method, int species, int level, double pct, double* sums) {
    if (!species) return;
    for (int i = 0; i < w->count[method]; i++) {
        struct pd_wild* m = &w->mons[method][i];
        if (m->species != species) continue;
        if (level < m->minLv) m->minLv = level;
        if (level > m->maxLv) m->maxLv = level;
        sums[method * PD_WILD_MAX + i] += pct;
        return;
    }
    if (w->count[method] >= PD_WILD_MAX) return;
    sums[method * PD_WILD_MAX + w->count[method]] = pct;
    w->mons[method][w->count[method]++] = (struct pd_wild) { species, level, level, 0 };
}

// Crystal (CrystalWorld.encounters): the time of day's grass slots, surfing (levels up to +4), the map's rods (a
// time-of-day slot by the clock) and rock smash; headbutt trees aren't listed here.
static bool crystal_wild_here(const struct pd_game* g, const struct pd_snapshot* s, struct pd_wild_set* out) {
    // Crystal's tables, or Crystal Legacy's (the same engine, its own wild data)
    bool legacy = g->guide == PD_GUIDE_GB_CRYSTAL_LEGACY;
    const struct pd_gb2_fish* fishes = legacy ? pd_gb_fish_crystal_legacy : pd_gb_fish_crystal;
    const struct pd_gb2_rocks* rocks = legacy ? pd_gb_rocks_crystal_legacy : pd_gb_rocks_crystal;
    const uint8_t (*timeFish)[4] = legacy ? pd_gb_time_fish_crystal_legacy : pd_gb_time_fish_crystal;
    int timeFishCount = legacy ? pd_gb_time_fish_crystal_legacy_count : pd_gb_time_fish_crystal_count;
    static const uint8_t GRASS[7] = { 30, 30, 20, 10, 5, 4, 1 }, WATER[3] = { 60, 30, 10 };
    if (!s->posOk) return false;
    int key = s->mapGroup << 8 | s->mapNum, tod = s->hour >= 0 && s->hour <= 2 ? s->hour : 1;
    const struct pd_gb2_wild* t = legacy ? pd_gb_wild_crystal_legacy : pd_gb_wild_crystal;
    for (; t->key >= 0 && t->key != key; t++) {}
    if (t->key < 0) return true;
    double sums[PD_WILD_METHODS * PD_WILD_MAX] = { 0 };
    if (t->rates[tod])
        for (int i = 0; i < 7; i++) gb_add(out, 0, t->grass[tod * 7 + i][1], t->grass[tod * 7 + i][0], GRASS[i], sums);
    if (t->waterRate)
        for (int i = 0; i < 3; i++) {
            gb_add(out, 1, t->water[i][1], t->water[i][0], WATER[i], sums);
            gb_add(out, 1, t->water[i][1], t->water[i][0] + 4, 0, sums);
        }
    for (const struct pd_gb2_fish* f = fishes; t->fishGroup >= 0 && f->group >= 0; f++) {
        if (f->group != t->fishGroup) continue;
        for (int r = 0; r < 3; r++)
            for (int i = 0; i < f->count[r]; i++) {
                int sp = f->rows[r][i][1], lv = f->rows[r][i][2];
                if (!sp) {  // a time-of-day slot: its group's day or night monster
                    if (lv >= timeFishCount) continue;
                    const uint8_t* tf = timeFish[lv];
                    sp = tod == 2 ? tf[2] : tf[0];
                    lv = tod == 2 ? tf[3] : tf[1];
                }
                gb_add(out, 3 + r, sp, lv, f->rows[r][i][0] * 100.0 / 256, sums);
            }
    }
    for (const struct pd_gb2_rocks* r = rocks; t->rockSet >= 0 && r->set >= 0; r++)
        if (r->set == t->rockSet)
            for (int i = 0; i < r->count; i++) gb_add(out, 2, r->rows[i][1], r->rows[i][2], r->rows[i][0], sums);
    // Headbutt: the map's tree set, its common trees (method 6) and its rare ones (7).
    for (const struct pd_gb2_rocks* r = rocks; t->treeSet >= 0 && r->set >= 0; r++)
        if (r->set == t->treeSet) {
            for (int i = 0; i < r->count; i++) gb_add(out, 6, r->rows[i][1], r->rows[i][2], r->rows[i][0], sums);
            for (int i = 0; i < r->rareCount; i++) gb_add(out, 7, r->rare[i][1], r->rare[i][2], r->rare[i][0], sums);
        }
    for (int m = 0; m < PD_WILD_METHODS; m++) {
        for (int i = 0; i < out->count[m]; i++) out->mons[m][i].pct = (int) (sums[m * PD_WILD_MAX + i] + 0.5);
        sort_wild(out->mons[m], out->count[m]);
    }
    return true;
}

static bool gb_wild_here(const struct pd_game* g, const struct pd_snapshot* s, struct pd_wild_set* out) {
    if (g->guide == PD_GUIDE_GB_CRYSTAL || g->guide == PD_GUIDE_GB_CRYSTAL_LEGACY) return crystal_wild_here(g, s, out);
    static const uint8_t SLOT_ODDS[10] = { 51, 51, 39, 25, 25, 25, 13, 13, 11, 3 };
    const struct pd_gb_wild* t = NULL;
    const struct pd_gb_fish *old = NULL, *good = NULL;
    switch (g->guide) {
    case PD_GUIDE_GB_YELLOW: t = pd_gb_wild_yellow; old = &pd_gb_old_rod_yellow; good = &pd_gb_good_rod_yellow; break;
    case PD_GUIDE_GB_RED: t = pd_gb_wild_red; old = &pd_gb_old_rod_red; good = &pd_gb_good_rod_red; break;
    case PD_GUIDE_GB_BLUE: t = pd_gb_wild_blue; old = &pd_gb_old_rod_blue; good = &pd_gb_good_rod_blue; break;
    case PD_GUIDE_GB_YELLOW_LEGACY: t = pd_gb_wild_yellow_legacy; old = &pd_gb_old_rod_yellow_legacy; good = &pd_gb_good_rod_yellow_legacy; break;
    default: break;
    }
    if (!t || !s->posOk) return false;
    double sums[PD_WILD_METHODS * PD_WILD_MAX] = { 0 };
    for (; t->map >= 0 && t->map != s->mapNum; t++) {}
    if (t->map >= 0) {
        for (int i = 0; i < t->grassCount; i++) gb_add(out, 0, t->grass[i][1], t->grass[i][0], SLOT_ODDS[i] * 100.0 / 256, sums);
        for (int i = 0; i < t->waterCount; i++) gb_add(out, 1, t->water[i][1], t->water[i][0], SLOT_ODDS[i] * 100.0 / 256, sums);
        for (int i = 0; i < t->superCount; i++) gb_add(out, 5, t->super[i][1], t->super[i][2], t->super[i][0], sums);
        if (t->waterCount || t->superCount) {
            for (int i = 0; i < old->count; i++) gb_add(out, 3, old->rows[i][1], old->rows[i][2], old->rows[i][0], sums);
            for (int i = 0; i < good->count; i++) gb_add(out, 4, good->rows[i][1], good->rows[i][2], good->rows[i][0], sums);
        }
    }
    for (int m = 0; m < PD_WILD_METHODS; m++) {
        for (int i = 0; i < out->count[m]; i++) out->mons[m][i].pct = (int) (sums[m * PD_WILD_MAX + i] + 0.5);
        sort_wild(out->mons[m], out->count[m]);
    }
    return true;
}

bool pd_wild_here(const struct pd_game* g, const struct pd_snapshot* s, struct pd_wild_set* out) {
    memset(out, 0, sizeof(*out));
    if (pd_gbw_for(g)) return pd_gbw_wild_here(g, s, out); // Polished Crystal's world
    if (g->cfg && g->cfg->gb) return gb_wild_here(g, s, out);
    if (!s->posOk || !pd_guide_rom_ok(g)) return false;
    const struct pd_config* c = g->cfg;
    int stride = header_stride(c);
    for (int h = 0; h < MAX_HEADERS; h++) {
        uint32_t at = c->wildHeaders + (uint32_t) (h * stride);
        const uint8_t* hd = pd_rom_at(g, at, (size_t) stride);
        if (!hd || hd[0] == 0xFF) return false;
        if (hd[0] != s->mapGroup || hd[1] != s->mapNum) continue;
        // the set'th header after this one, while it's still this map's (else the first)
        int set = wild_set_of(c, s, s->mapGroup, s->mapNum);
        if (set > 0) {
            const uint8_t* alt = pd_rom_at(g, at + (uint32_t) (set * stride), (size_t) stride);
            if (alt && alt[0] == hd[0] && alt[1] == hd[1]) hd = alt;
        }
        uint32_t ptr[4];
        for (int m = 0; m < 4; m++) {
            if (c->wildLayout) {
                const int slot[4] = { c->wildLayout->land, c->wildLayout->water, c->wildLayout->rockSmash, c->wildLayout->fishing };
                ptr[m] = u32(hd + 4 + 4 * slot[m]);
                continue;
            }
            // each method from the chosen time of day, or the first set that has it
            ptr[m] = 0;
            int sets = c->wildSets > 1 ? c->wildSets : 1;
            for (int k = -1; k < sets && !ptr[m]; k++) {
                int set = k < 0 ? c->wildSet : k;
                if (k >= 0 && k == c->wildSet) continue;
                ptr[m] = u32(hd + 4 + set * set_stride(c) + 4 * m);
            }
        }
        read_table(g, ptr[0], 0, 12, LAND_ODDS, out, 0);
        read_table(g, ptr[1], 0, 5, WATER_ODDS, out, 1);
        read_table(g, ptr[2], 0, 5, WATER_ODDS, out, 2);
        read_table(g, ptr[3], 0, 2, FISH_ODDS, out, 3);
        read_table(g, ptr[3], 2, 3, FISH_ODDS + 2, out, 4);
        read_table(g, ptr[3], 5, 5, FISH_ODDS + 5, out, 5);
        for (int m = 0; m < PD_WILD_METHODS; m++) {
            sort_wild(out->mons[m], out->count[m]);
        }
        return true;
    }
    return false;
}

const char* pd_wild_method_name(int method) {
    static const char* const NAMES[PD_WILD_METHODS] = {
        "GRASS / CAVE", "SURFING", "ROCK SMASH", "OLD ROD", "GOOD ROD", "SUPER ROD", "HEADBUTT", "HEADBUTT (RARE TREES)",
    };
    return method >= 0 && method < PD_WILD_METHODS ? NAMES[method] : "";
}
