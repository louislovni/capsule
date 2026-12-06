// The assistant's type matchups for a monster (its types, then what hits it hard, what it resists and what can't touch
// it), as JSON fields for the frontends' foe card: "types":["Feu","Vol"],"weak":[{"type":"Eau","x":400}..],
// "resist":[..],"immune":[..]; x in percent of a normal hit (400, 200, 50, 25, 0).
#include "pd_tables.h"
#include "pd_game.h"

#include <stdio.h>
#include <string.h>

static const char* const FR[18] = {"Normal", "Combat", "Vol", "Poison", "Sol", "Roche", "Insecte", "Spectre", "Acier",
                                   "???", "Feu", "Eau", "Plante", "Électrik", "Psy", "Glace", "Dragon", "Ténèbres"};

static const char* type_label(const struct pd_game* g, int type, int french) {
    if (type == 9 && pd_type_fairy9) return french ? "Fée" : "Fairy";
    if (french && type >= 0 && type < 18 && !(g && g->cfg && g->cfg->text && g->cfg->text->typeNames)) return FR[type];
    return pd_type_name(g, type);
}

// Origin HeartGold's Fairy (type 9, ???'s place): the chart has none of it, so its own matchups (Gen 6's).
static int fairy_pct(int atk, int def) {
    if (atk == 9) return def == 1 || def == 16 || def == 17 ? 200 : def == 10 || def == 3 || def == 8 ? 50 : 100;
    if (def == 9) return atk == 3 || atk == 8 ? 200 : atk == 1 || atk == 6 || atk == 17 ? 50 : atk == 16 ? 0 : 100;
    return -1;
}
static int pct_of(const struct pd_game* g, int atk, int t1, int t2) {
    if (pd_type_fairy9 && (atk == 9 || t1 == 9 || t2 == 9)) {
        int p = 100;
        int d[2] = {t1, t2 != t1 ? t2 : PD_TYPE_NONE};
        for (int i = 0; i < 2; i++) {
            if (d[i] == PD_TYPE_NONE) continue;
            int f = fairy_pct(atk, d[i]);
            p = p * (f >= 0 ? f : pd_type_multiplier_pct(g, atk, d[i], PD_TYPE_NONE)) / 100;
        }
        return p;
    }
    return pd_type_multiplier_pct(g, atk, t1, t2);
}

static void put(char* out, int cap, int* n, const char* text) {
    int len = (int)strlen(text);
    if (*n + len < cap) {
        memcpy(out + *n, text, (size_t)len + 1);
        *n += len;
    }
}

int pd_matchups_json(const struct pd_game* g, int t1, int t2, int french, char* out, int cap) {
    if (!out || cap <= 0) return 0;
    out[0] = 0;
    if (t1 == PD_TYPE_NONE) return 0;
    if (t2 == PD_TYPE_NONE) t2 = t1;
    int n = 0;
    char item[96];
    put(out, cap, &n, ",\"types\":[");
    snprintf(item, sizeof item, "\"%s\"", type_label(g, t1, french));
    put(out, cap, &n, item);
    if (t2 != t1) {
        snprintf(item, sizeof item, ",\"%s\"", type_label(g, t2, french));
        put(out, cap, &n, item);
    }
    put(out, cap, &n, "]");
    static const char* const KEYS[3] = {"weak", "resist", "immune"};
    for (int k = 0; k < 3; k++) {
        snprintf(item, sizeof item, ",\"%s\":[", KEYS[k]);
        put(out, cap, &n, item);
        int count = 0;
        // The strongest first: x4 before x2, x0.25 before x0.5.
        static const int ORDER[3][2] = {{400, 200}, {25, 50}, {0, 0}};
        for (int pass = 0; pass < 2; pass++)
            for (int atk = 0; atk < 18; atk++) {
                if (atk == 9 && !pd_type_fairy9) continue;
                if (pass == 1 && ORDER[k][1] == ORDER[k][0]) break;
                if (pct_of(g, atk, t1, t2) != ORDER[k][pass]) continue;
                snprintf(item, sizeof item, "%s{\"type\":\"%s\",\"x\":%d}", count++ ? "," : "", type_label(g, atk, french),
                         ORDER[k][pass]);
                put(out, cap, &n, item);
            }
        put(out, cap, &n, "]");
    }
    return n;
}
