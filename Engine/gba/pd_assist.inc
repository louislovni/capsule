/* Capsule's own companion (the assistant): what the running game holds, read here once for every frontend (iPhone,
 * Android, PC) - the team with its IVs, EVs, nature and stats, where the player stands, and the wild monster of that
 * place with their odds - as one JSON text the frontend draws in its own way. Included by pd_libretro.c (its game,
 * snapshot and core). Licensed under the GNU GPL v3 (see LICENSE). */

struct assist_buf {
  char *p;
  int cap, len;
};

static void ab_put(struct assist_buf *b, const char *s, int n) {
  if (b->len + n < b->cap)
    memcpy(b->p + b->len, s, (size_t)n);
  b->len += n;
}

static void ab_raw(struct assist_buf *b, const char *s) { ab_put(b, s, (int)strlen(s)); }

static void ab_fmt(struct assist_buf *b, const char *fmt, ...) {
  char tmp[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(tmp, sizeof tmp, fmt, ap);
  va_end(ap);
  if (n > 0)
    ab_put(b, tmp, n < (int)sizeof tmp ? n : (int)sizeof tmp - 1);
}

/* A JSON string (UTF-8 in, control characters escaped). */
static void ab_str(struct assist_buf *b, const char *s) {
  ab_raw(b, "\"");
  for (; s && *s; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') {
      char e[2] = {'\\', (char)c};
      ab_put(b, e, 2);
    } else if (c < 0x20) {
      ab_fmt(b, "\\u%04x", c);
    } else {
      ab_put(b, (const char *)&c, 1);
    }
  }
  ab_raw(b, "\"");
}

static void ab_ints(struct assist_buf *b, const char *key, const int *v, int n) {
  ab_fmt(b, ",\"%s\":[", key);
  for (int i = 0; i < n; i++)
    ab_fmt(b, "%s%d", i ? "," : "", v[i]);
  ab_raw(b, "]");
}

/* An English cart's names for a French player (Unbound...): PKHeX's French, species by national number, moves and items
 * by the English name (a French cart's own names aren't found there: they stay). */
#include "pd_assist_fr_gen.h"
#include "pd_dex_details.h"
#include "../../Core/pkcore/pk_regional.h"
extern const struct pd_text pd_text_unbound_fr, pd_text_unbound_with_dex; /* Unbound, its French patch too: English names */
static bool assist_fr(void) {
  const char *lang = pd_tr_language();
  // Only a cart with English names - an English one, or Unbound (its French patch leaves the moves, species and items
  // in English): a French cart's are French already ("CHARGE" is Tackle there, Charge's "Chargeur").
  const bool unbound = game.cfg && (game.cfg->text == &pd_text_unbound_fr || game.cfg->text == &pd_text_unbound_with_dex);
  return lang && !strcmp(lang, "fr") && (game.language == 'E' || unbound);
}
static void assist_key(const char *name, char *out, size_t cap) {
  size_t o = 0;
  for (const unsigned char *c = (const unsigned char *)name; *c && o + 1 < cap; c++) {
    if (c[0] == 0xC3 && (c[1] == 0xA9 || c[1] == 0x89)) { /* é É */
      out[o++] = 'e';
      c++;
    } else if ((*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9'))
      out[o++] = (char)*c;
    else if (*c >= 'A' && *c <= 'Z')
      out[o++] = (char)(*c - 'A' + 'a');
  }
  out[o] = 0;
}
#define ASSIST_FR_LOOKUP(table)                                                                                         \
  static const char *assist_fr_##table(const char *name) {                                                             \
    if (!name || !*name || !assist_fr())                                                                               \
      return name;                                                                                                     \
    char k[64];                                                                                                        \
    assist_key(name, k, sizeof k);                                                                                     \
    int lo = 0, hi = (int)(sizeof pd_fr_##table / sizeof pd_fr_##table[0]) - 1;                                        \
    while (lo <= hi) {                                                                                                 \
      int mid = (lo + hi) / 2, c = strcmp(k, pd_fr_##table[mid].en);                                                   \
      if (!c)                                                                                                          \
        return pd_fr_##table[mid].fr;                                                                                  \
      if (c < 0)                                                                                                       \
        hi = mid - 1;                                                                                                  \
      else                                                                                                             \
        lo = mid + 1;                                                                                                  \
    }                                                                                                                  \
    return name;                                                                                                       \
  }
ASSIST_FR_LOOKUP(moves)
ASSIST_FR_LOOKUP(items)
/* A hack's regional form (Unbound's Alolan Sandshrew...): a species past the games' 411 sharing a National number, told
 * by its types (pk_regional.h). Its index + 1, 0 none. */
static int assist_regional(int species, int national) {
  if (species <= 411 || national <= 0)
    return 0;
  int t1, t2;
  if (!pd_dex_species_types(&game, species, &t1, &t2))
    return 0;
  return pk_regional_find((unsigned)national, pk_regional_type_named(pd_type_name(&game, t1)),
                          pk_regional_type_named(pd_type_name(&game, t2)));
}

static const char *assist_species(int species, int national, char *buf, size_t cap) {
  const char *base = assist_fr() && national > 0 && national < (int)(sizeof pd_fr_species / sizeof *pd_fr_species)
                         ? pd_fr_species[national]
                         : pd_species_name(&game, species, buf, cap);
  const int regional = assist_regional(species, national);
  if (!regional)
    return base;
  static char named[4][96];
  static int next;
  char *out = named[next++ & 3];
  pk_regional_name(out, sizeof named[0], base, regional, assist_fr());
  return out;
}

/* A type's name in the player's language (Hidden Power's): the companion's tables say "SOMBRE" where the games say
 * "TÉNÈBRES", so the French is this list's. */
static const char *assist_type(const char *en) {
  static const char *const EN[18] = {"Normal", "Fighting", "Flying", "Poison", "Ground", "Rock", "Bug", "Ghost", "Steel",
                                     "Fire", "Water", "Grass", "Electric", "Psychic", "Ice", "Dragon", "Dark", "Fairy"};
  static const char *const FR[18] = {"Normal", "Combat", "Vol", "Poison", "Sol", "Roche", "Insecte", "Spectre", "Acier",
                                     "Feu", "Eau", "Plante", "Électrik", "Psy", "Glace", "Dragon", "Ténèbres", "Fée"};
  const char *lang = pd_tr_language();
  if (!en || !lang || strcmp(lang, "fr"))
    return en ? en : "";
  for (int i = 0; i < 18; i++)
    if (!strcasecmp(en, EN[i]))
      return FR[i];
  return en;
}

static const char *assist_nature(int nature) {
  static const char *const FR[25] = {"Hardi", "Solo", "Brave", "Rigide", "Mauvais", "Assuré", "Docile", "Relax",
                                     "Malin", "Lâche", "Timide", "Pressé", "Sérieux", "Jovial", "Naïf", "Modeste",
                                     "Doux", "Discret", "Pudique", "Foufou", "Calme", "Gentil", "Malpoli", "Prudent",
                                     "Bizarre"};
  const char *lang = pd_tr_language();
  if (nature < 0 || nature >= pd_nature_names_count)
    return "";
  return lang && !strcmp(lang, "fr") && nature < 25 ? FR[nature] : pd_nature_names[nature];
}

/* How a family's step happens, in the player's language. */
static void assist_evo_how(const struct pd_evo *e, char *out, size_t len) {
  const bool fr = pd_tr_language() && !strcmp(pd_tr_language(), "fr");
  const int p = e->param;
  switch (e->method) {
  case 1: snprintf(out, len, fr ? "Bonheur" : "Friendship"); break;
  case 2: snprintf(out, len, fr ? "Bonheur, de jour" : "Friendship, day"); break;
  case 3: snprintf(out, len, fr ? "Bonheur, de nuit" : "Friendship, night"); break;
  case 4: case 13: snprintf(out, len, fr ? "N. %d" : "Lv. %d", p); break;
  case 5: snprintf(out, len, fr ? "Échange" : "Trade"); break;
  case 6: snprintf(out, len, fr ? "Échange, en tenant %s" : "Trade holding %s", assist_fr_items(pd_item_name(&game, p))); break;
  case 7: snprintf(out, len, "%s", assist_fr_items(pd_item_name(&game, p))); break;
  case 8: snprintf(out, len, fr ? "N. %d, Attaque > Défense" : "Lv. %d, Atk > Def", p); break;
  case 9: snprintf(out, len, fr ? "N. %d, Attaque = Défense" : "Lv. %d, Atk = Def", p); break;
  case 10: snprintf(out, len, fr ? "N. %d, Défense > Attaque" : "Lv. %d, Def > Atk", p); break;
  case 11: case 12: snprintf(out, len, fr ? "N. %d, au hasard" : "Lv. %d, by chance", p); break;
  case 14: snprintf(out, len, fr ? "N. %d, une place libre" : "Lv. %d, a free slot", p); break;
  case 15: snprintf(out, len, fr ? "Beauté" : "Beauty"); break;
  default: snprintf(out, len, fr ? "Condition spéciale" : "Special condition"); break;
  }
}

/* gEvolutionTable where the game's config doesn't place it (Emerald, FireRed, a CFRU hack): found by Bulbasaur's,
 * Ivysaur's and Charmander's rows (level 16 -> 2, level 32 -> 3, level 16 -> 5), with the row's size (5 entries of 8
 * bytes in the games, 16 in Unbound's, whose table isn't 4-aligned). Once per game. */
static uint32_t evoBase;
static int evoStride, evoFor = -1;
static void assist_find_evos(void) {
  if (evoFor == (int)(intptr_t)game.cfg)
    return;
  evoFor = (int)(intptr_t)game.cfg;
  evoBase = 0;
  evoStride = 0;
  if (!romData || romLen < 0x1000)
    return;
  static const int strides[] = {40, 64, 80, 128, 40 * 2};
  for (size_t o = 0; o + 1024 <= romLen; o += 2) {
    const unsigned char *r = romData + o;
    if (!(r[0] == 4 && r[1] == 0 && r[2] == 16 && r[3] == 0 && r[4] == 2 && r[5] == 0))
      continue;
    for (size_t k = 0; k < sizeof strides / sizeof *strides; k++) {
      const size_t st = (size_t)strides[k];
      if (o < st || o + 3 * st + 6 > romLen)
        continue;
      const unsigned char *b = r + st, *c = r + 3 * st;
      if (b[0] == 4 && b[2] == 32 && b[4] == 3 && c[0] == 4 && c[2] == 16 && c[4] == 5) {
        evoBase = 0x08000000u + (uint32_t)(o - st);
        evoStride = (int)st;
        return;
      }
    }
  }
}
static int assist_evos(int species, struct pd_evo *out, int max) {
  if (pd_dex_has_details(&game)) {
    struct pd_evo all[PD_EVO_MAX];
    int n = pd_dex_family(&game, species, all, PD_EVO_MAX), k = 0;
    for (int i = 0; i < n && k < max; i++)
      if (all[i].from == species)
        out[k++] = all[i];
    return k;
  }
  assist_find_evos();
  if (!evoBase || species <= 0 || species > 2048)
    return 0;
  const size_t at = evoBase - 0x08000000u + (size_t)species * (size_t)evoStride;
  if (at + (size_t)evoStride > romLen)
    return 0;
  int k = 0;
  for (int i = 0; i < evoStride / 8 && k < max; i++) {
    const unsigned char *e = romData + at + (size_t)i * 8;
    int method = e[0] | e[1] << 8, param = e[2] | e[3] << 8, to = e[4] | e[5] << 8;
    if (method && to && to <= 2048)
      out[k++] = (struct pd_evo){species, to, method, param};
  }
  return k;
}

/* What comes next for a monster: the moves it learns at the levels ahead (the first few), and its evolutions. */
static void assist_next(struct assist_buf *b, const struct pd_mon *m) {
  if (m->egg || m->species <= 0)
    return;
  char name[64], how[96];
  struct pd_level_move lm[PD_LEVEL_MOVES_MAX];
  int n = pd_dex_level_moves(&game, m->species, lm, PD_LEVEL_MOVES_MAX), k = 0;
  ab_raw(b, ",\"nextMoves\":[");
  for (int i = 0; i < n && k < 6; i++) {
    if (lm[i].level <= m->level || lm[i].move <= 0)
      continue;
    ab_raw(b, k++ ? ",{\"name\":" : "{\"name\":");
    ab_str(b, assist_fr_moves(pd_move_name(&game, lm[i].move, name, sizeof name)));
    ab_fmt(b, ",\"level\":%d}", lm[i].level);
  }
  ab_raw(b, "],\"evolutions\":[");
  struct pd_evo ev[PD_EVO_MAX];
  int ne = assist_evos(m->species, ev, PD_EVO_MAX);
  k = 0;
  for (int i = 0; i < ne; i++) {
    int national = pd_dex_national(&game, ev[i].to);
    assist_evo_how(&ev[i], how, sizeof how);
    ab_raw(b, k++ ? ",{\"name\":" : "{\"name\":");
    ab_str(b, assist_species(ev[i].to, national, name, sizeof name));
    ab_fmt(b, ",\"national\":%d,\"how\":", national);
    ab_str(b, how);
    ab_fmt(b, ",\"level\":%d}", ev[i].method == 4 || ev[i].method == 13 || (ev[i].method >= 8 && ev[i].method <= 12) || ev[i].method == 14 ? ev[i].param : 0);
  }
  ab_raw(b, "]");
}

static void assist_mon(struct assist_buf *b, const struct pd_mon *m) {
  char name[64], move[64];
  int national = m->egg ? 0 : pd_dex_national(&game, m->species);
  ab_fmt(b, "{\"species\":%d,\"national\":%d,\"name\":", m->species, national);
  ab_str(b, m->egg ? "" : assist_species(m->species, national, name, sizeof name));
  ab_raw(b, ",\"nickname\":");
  ab_str(b, m->nickname);
  ab_fmt(b, ",\"level\":%d,\"hp\":%d,\"maxHp\":%d,\"status\":", m->level, m->hp, m->maxHp);
  ab_str(b, m->status ? pd_status_label(m->status) : "");
  ab_fmt(b, ",\"shiny\":%s,\"egg\":%s,\"gender\":%d", m->shiny ? "true" : "false", m->egg ? "true" : "false", (int)m->gender);
  if (m->hasHeldItem && m->heldItem > 0) {
    ab_raw(b, ",\"item\":");
    ab_str(b, assist_fr_items(pd_item_name(&game, m->heldItem)));
  }
  ab_raw(b, ",\"moves\":[");
  int n = 0;
  for (int i = 0; i < PD_NUM_MOVES; i++) {
    if (m->moves[i] <= 0)
      continue;
    ab_raw(b, n++ ? ",{\"name\":" : "{\"name\":");
    ab_str(b, assist_fr_moves(pd_move_name(&game, m->moves[i], move, sizeof move)));
    ab_fmt(b, ",\"pp\":%d}", m->pp[i]);
  }
  ab_raw(b, "]");
  const struct pd_mon_stats *st = &m->stats;
  if (st->valid) {
    int v[6];
    if (st->hasIvs) {
      for (int i = 0; i < 6; i++)
        v[i] = st->ivs[i];
      ab_ints(b, "ivs", v, 6);
    }
    if (st->hasEvs) {
      for (int i = 0; i < 6; i++)
        v[i] = st->evs[i];
      ab_ints(b, "evs", v, 6);
    }
    ab_ints(b, "stats", st->values, 6);
    if (st->hasNature) {
      ab_raw(b, ",\"nature\":");
      ab_str(b, assist_nature(st->nature));
      ab_fmt(b, ",\"natureUp\":%d,\"natureDown\":%d", pd_nature_raises(st->nature), pd_nature_lowers(st->nature));
    }
    if (st->hasHiddenPower && st->hiddenPowerPower > 0) {
      ab_raw(b, ",\"hiddenPower\":");
      ab_str(b, assist_type(pd_type_name(&game, st->hiddenPowerType)));
    }
  }
  assist_next(b, m);
  ab_raw(b, "}");
}

static const char *assist_pocket(int pocket) {
  static const char *const FR[PD_POCKET_COUNT] = {"Objets", "Poké Balls", "CT & CS", "Baies", "Objets rares", "Soins",
                                                  "Lettres", "Objets de combat", "Méga-Gemmes"};
  static const char *const EN[PD_POCKET_COUNT] = {"Items", "Poké Balls", "TMs & HMs", "Berries", "Key items", "Medicine",
                                                  "Mail", "Battle items", "Mega Stones"};
  const char *lang = pd_tr_language();
  if (pocket < 0 || pocket >= PD_POCKET_COUNT)
    return "";
  return lang && !strcmp(lang, "fr") ? FR[pocket] : EN[pocket];
}

/* The wild monster of a set, by way of meeting them ({methodId, method, mons}), as the assistant lists them: a monster's
 * forms as one, highest odds first; the national numbers not caught yet added to missing (64 at most). */
static void assist_wild(struct assist_buf *bp, struct pd_wild_set *wp, int *missing, int *missingCount) {
#define b (*bp)
#define w (*wp)
  {
    int methods = 0;
    char name[64];
    for (int m = 0; m < PD_WILD_METHODS; m++) {
      if (w.count[m] <= 0)
        continue;
      ab_fmt(&b, "%s{\"methodId\":%d,\"method\":", methods++ ? "," : "", m);
      ab_str(&b, pd_tr(pd_wild_method_name(m)));
      ab_raw(&b, ",\"mons\":[");
      int n = 0;
      for (int i = 0; i < w.count[m]; i++) {
        struct pd_wild x = w.mons[m][i];
        int nat = pd_dex_national(&game, x.species), j = 0;
        while (j < n && (nat <= 0 || pd_dex_national(&game, w.mons[m][j].species) != nat))
          j++;
        if (j < n) {
          struct pd_wild *y = &w.mons[m][j];
          y->pct += x.pct;
          if (x.minLv < y->minLv)
            y->minLv = x.minLv;
          if (x.maxLv > y->maxLv)
            y->maxLv = x.maxLv;
        } else {
          w.mons[m][n++] = x;
        }
      }
      w.count[m] = n;
      for (int i = 1; i < n; i++) {
        struct pd_wild x = w.mons[m][i];
        int j = i;
        for (; j > 0 && w.mons[m][j - 1].pct < x.pct; j--)
          w.mons[m][j] = w.mons[m][j - 1];
        w.mons[m][j] = x;
      }
      for (int i = 0; i < w.count[m]; i++) {
        const struct pd_wild *x = &w.mons[m][i];
        int national = pd_dex_national(&game, x->species);
        ab_fmt(&b, "%s{\"species\":%d,\"national\":%d,\"name\":", i ? "," : "", x->species, national);
        ab_str(&b, assist_species(x->species, national, name, sizeof name));
        bool caught = pd_dex_caught(&snap, national);
        ab_fmt(&b, ",\"minLevel\":%d,\"maxLevel\":%d,\"percent\":%d,\"caught\":%s}", x->minLv, x->maxLv, x->pct,
               caught ? "true" : "false");
        bool seen = false;
        for (int k = 0; k < *missingCount; k++)
          seen |= missing[k] == national;
        if (!caught && !seen && *missingCount < 64)
          missing[(*missingCount)++] = national;
      }
      ab_raw(&b, "]}");
    }
  }
#undef b
#undef w
}

/* Items ({name, kind, got}), those still to take first: [ni] of pk_wide_items' triples in it; [k0] already written. */
static int assist_items(struct assist_buf *b, const int *it, int ni, int *itemsLeft, int k0) {
  static const char *const KIND[3] = {"Au sol", "Caché", "Donné"};
  int k = k0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < ni; i++) {
      if (it[3 * i + 2] != pass)
        continue;
      const char *name = assist_fr_items(pd_item_name(&game, it[3 * i]));
      ab_raw(b, k++ ? ",{\"name\":" : "{\"name\":");
      ab_str(b, name && *name ? name : "?");
      ab_raw(b, ",\"kind\":");
      ab_str(b, KIND[it[3 * i + 1] % 3]);
      ab_fmt(b, ",\"got\":%s}", pass ? "true" : "false");
      if (!pass)
        (*itemsLeft)++;
    }
  return k;
}

/* The assistant's JSON into out (cap bytes, terminated): its length, or the size it needs when cap is too small, or
 * -1 when no game is read (a Game Boy game's party isn't, yet). Stats in the order HP, Attack, Defense, Speed,
 * Sp. Atk, Sp. Def. Call it between two frames (it reads the game's memory). */
RETRO_API int retro_pd_assist(char *out, int cap) {
  if (!core || !game.cfg)
    return -1;
  snapshot();
  if (!snap.valid)
    return -1;
  struct assist_buf b = {out, cap, 0};
  ab_raw(&b, "{\"game\":");
  ab_str(&b, game.title ? game.title : "");
  ab_raw(&b, ",\"place\":");
  const char *place = snap.mapsec >= 0 ? pd_mapsec_name(&game, snap.mapsec) : NULL;
  ab_str(&b, place ? place : "");
  ab_fmt(&b, ",\"money\":%ld,\"inBattle\":%s,\"team\":[", snap.money, snap.inBattle ? "true" : "false");
  for (int i = 0; i < snap.partyCount && i < PD_PARTY_SIZE; i++) {
    if (i)
      ab_raw(&b, ",");
    assist_mon(&b, &snap.party[i]);
  }
  ab_raw(&b, "]");
  // In a battle: the foe out (a wild one's IVs too, where the game's layout reads them).
  if (snap.inBattle && snap.foeActive >= 0 && snap.foeActive < snap.foeCount) {
    ab_fmt(&b, ",\"wildBattle\":%s,\"foe\":", snap.isTrainer ? "false" : "true");
    assist_mon(&b, &snap.foes[snap.foeActive]);
    // Its types and what hits it how (the foe card's matchups): inside its object.
    const struct pd_mon *f = &snap.foes[snap.foeActive];
    int t1, t2;
    pd_species_type_pair(&game, f->species, &t1, &t2);
    char mu[1600];
    const bool fr = pd_tr_language() && !strcmp(pd_tr_language(), "fr");
    if (!f->egg && pd_matchups_json(&game, t1, t2, fr, mu, sizeof mu) > 0 && b.len > 0 && b.len <= b.cap &&
        b.p[b.len - 1] == '}') {
      b.len--;
      ab_raw(&b, mu);
      ab_raw(&b, "}");
    }
  }
  // The bag, pocket by pocket (the game's own item names).
  ab_raw(&b, ",\"bag\":[");
  if (snap.bagOk) {
    int pockets = 0;
    for (int p = 0; p < PD_POCKET_COUNT; p++) {
      if (snap.bag[p].count <= 0)
        continue;
      ab_raw(&b, pockets++ ? ",{\"pocket\":" : "{\"pocket\":");
      ab_str(&b, assist_pocket(p));
      ab_raw(&b, ",\"items\":[");
      int n = 0;
      for (int i = 0; i < snap.bag[p].count && i < PD_POCKET_SLOTS; i++) {
        const struct pd_item *it = &snap.bag[p].items[i];
        if (!it->id)
          continue;
        const char *name = assist_fr_items(pd_item_name(&game, it->id));
        ab_raw(&b, n++ ? ",{\"name\":" : "{\"name\":");
        ab_str(&b, name && *name ? name : "?");
        ab_fmt(&b, ",\"count\":%d}", it->quantity);
      }
      ab_raw(&b, "]}");
    }
  }
  ab_raw(&b, "]");
  // The place's wild monster, by way of meeting them, highest odds first (pd_wild_here: merged per species).
  struct pd_wild_set w;
  int missing[64], missingCount = 0;
  ab_raw(&b, ",\"wild\":[");
  if ((game.cfg->gb || game.cfg->wildHeaders) && pd_wild_here(&game, &snap, &w))
    assist_wild(&b, &w, missing, &missingCount);
  // The map's items still to take (pk_wide_items): its balls, hidden ones and people's gifts, the taken ones after.
  ab_raw(&b, "],\"items\":[");
  int itemsLeft = 0;
  if (PD_BE_IS_GBA() && wideSupported) {
    int it[3 * 64];
    assist_items(&b, it, pk_wide_items(core, it, 64), &itemsLeft, 0);
  }
  // What the app's own HUD shows besides: the PC button (the game's PC can be opened), the REPEL's steps, the balls.
  int balls = 0;
  if (snap.bagOk)
    for (int i = 0; i < snap.bag[PD_POCKET_BALLS].count && i < PD_POCKET_SLOTS; i++)
      balls += snap.bag[PD_POCKET_BALLS].items[i].quantity;
  int repel = polishedActions ? 0 : (!PD_BE_IS_GB() && itemsOk && game.cfg) ? repel_steps(core, game.cfg) : 0;
  ab_fmt(&b, "],\"itemsLeft\":%d,\"missing\":%d,\"pc\":%s,\"repel\":%d,\"balls\":%d}", itemsLeft, missingCount,
         (pcOk || gbf || polishedActions) ? "true" : "false", repel > 0 ? repel : 0, balls);
  if (b.len < cap)
    out[b.len] = 0;
  else if (cap > 0)
    out[cap - 1] = 0;
  return b.len < cap ? b.len : b.len + 1;
}

/* The assistant's MAP: the region map page the player is on, with their head, as 0xAARRGGBB pixels (the page's own
 * frame left out). 1 = drawn into out (*w x *h), -1 = out too small (*w, *h say what it needs), 0 = no map. The first
 * call scans the ROM for the art (well under a second). */
RETRO_API int retro_pd_assist_map(uint32_t *out, int cap, int *w, int *h) {
  if (!core || !game.cfg || !w || !h)
    return 0;
  snapshot();
  if (!snap.valid)
    return 0;
  const struct pd_map_art *art = pd_map_art(&game);
  if (!art || !art->ok || art->pages <= 0)
    return 0;
  int page = 0, tx = -1, ty = -1;
  bool here = pd_map_player_tile(&game, &snap, &page, &tx, &ty);
  if (page < 0 || page >= art->pages)
    page = 0;
  int l = art->crop[page][0], t = art->crop[page][1], r = art->crop[page][2], bt = art->crop[page][3];
  if (r <= l || bt <= t) {
    l = t = 0;
    r = art->w;
    bt = art->h;
  }
  int W = r - l, H = bt - t;
  *w = W;
  *h = H;
  if (!out || cap < W * H)
    return -1;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++)
      out[y * W + x] = 0xFF000000u | (art->page[page][(t + y) * art->w + l + x] & 0xFFFFFF);
  // Co-op: each partner where they stand (their map's section and place, from the cart's map headers), their head with
  // a ring of their own colour round it, under the player's.
#ifndef PD_ARMGBA
  static const uint32_t RING[PD_COOP_SLOTS] = {0x3A8DFF, 0xFF8A2A, 0x34C759};
  for (int i = PD_COOP_SLOTS - 1; i >= 0; i--) {
    struct coop_update u;
    if (!sm_last(&sms[i], coopNow, &u))
      continue;
    int mapsec = -1, mapType = 0, mw = 0, mh = 0;
    uint8_t hdr[0x18], lay[8];
    uint32_t at = PD_BE_IS_GBA() ? pk_wide_map_header(core, u.group, u.num) : 0; // WIDE's gMapGroups (Unbound's too)
    if (!at && game.cfg->dexMapGroups) {
      uint8_t ptr[4];
      if (pd_lr_read_memory(core, game.cfg->dexMapGroups + (uint32_t)u.group * 4, ptr, 4) &&
          pd_lr_read_memory(core, (ptr[0] | ptr[1] << 8 | ptr[2] << 16 | (uint32_t)ptr[3] << 24) + (uint32_t)u.num * 4, ptr, 4))
        at = ptr[0] | ptr[1] << 8 | ptr[2] << 16 | (uint32_t)ptr[3] << 24;
    }
    if (at && pd_lr_read_memory(core, at, hdr, sizeof hdr)) {
      mapsec = hdr[0x14];
      mapType = hdr[0x17];
      uint32_t layout = hdr[0] | hdr[1] << 8 | hdr[2] << 16 | (uint32_t)hdr[3] << 24;
      if (pd_lr_read_memory(core, layout, lay, sizeof lay))
        mw = lay[0] | lay[1] << 8, mh = lay[4] | lay[5] << 8;
    }
    int ppage = 0;
    struct pd_tile_rect rr;
    if (mapsec < 0 || pd_map_tiles(&game, mapsec, &ppage, &rr, 1) < 1 || ppage != page)
      continue;
    int px = rr.x, py = rr.y;
    bool outdoors = mapType == 1 || mapType == 2 || mapType == 3 || mapType == 5 || mapType == 6;
    if (outdoors && mw > 0 && mh > 0) {
      int sw = mw / rr.w, sh = mh / rr.h;
      int dx = u.fx / 16 / (sw > 1 ? sw : 1), dy = u.fy / 16 / (sh > 1 ? sh : 1);
      px += dx < 0 ? 0 : dx > rr.w - 1 ? rr.w - 1 : dx;
      py += dy < 0 ? 0 : dy > rr.h - 1 ? rr.h - 1 : dy;
    }
    int pg = u.female ? 1 : 0;
    int hx = px * 8 + 4 - 8 - l, hy = py * 8 + 4 - 8 - t;
    for (int y = -1; y <= 16; y++) // the ring: a circle round the head
      for (int x = -1; x <= 16; x++) {
        int ddx = 2 * x - 15, ddy = 2 * y - 15, d2 = ddx * ddx + ddy * ddy;
        int qx = hx + x, qy = hy + y;
        bool ring = d2 >= 15 * 15 && d2 <= 19 * 19, dot = !art->hasHead[u.female ? 1 : 0] && d2 < 9 * 9;
        if ((ring || dot) && qx >= 0 && qy >= 0 && qx < W && qy < H)
          out[qy * W + qx] = 0xFF000000u | (dot && d2 >= 7 * 7 ? 0xFFFFFF : RING[i]); // no head art: a dot of the colour
      }
    if (art->hasHead[pg])
      for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++) {
          uint32_t c = art->head[pg][y * 16 + x];
          int qx = hx + x, qy = hy + y;
          if (c != PD_MAP_CLEAR && qx >= 0 && qy >= 0 && qx < W && qy < H)
            out[qy * W + qx] = 0xFF000000u | (c & 0xFFFFFF);
        }
  }
#endif
  int gender = snap.gender == 1 ? 1 : 0;
  if (here && !art->hasHead[gender]) { // a map without the heads' art (a hack's): the player a red dot ringed white
    int cx = tx * 8 + 4 - l, cy = ty * 8 + 4 - t;
    for (int y = -6; y <= 6; y++)
      for (int x = -6; x <= 6; x++) {
        int d2 = x * x + y * y, qx = cx + x, qy = cy + y;
        if (d2 <= 30 && qx >= 0 && qy >= 0 && qx < W && qy < H)
          out[qy * W + qx] = 0xFF000000u | (d2 >= 17 ? 0xFFFFFF : 0xE8402A);
      }
  }
  if (here && art->hasHead[gender]) {
    // The head's 16 x 16 centred on its 8 x 8 tile, as the game draws it.
    int hx = tx * 8 + 4 - 8 - l, hy = ty * 8 + 4 - 8 - t;
    for (int y = 0; y < 16; y++)
      for (int x = 0; x < 16; x++) {
        uint32_t p = art->head[gender][y * 16 + x];
        int px = hx + x, py = hy + y;
        if (p != PD_MAP_CLEAR && px >= 0 && py >= 0 && px < W && py < H)
          out[py * W + px] = 0xFF000000u | (p & 0xFFFFFF);
      }
  }
  return 1;
}

/* The assistant's map, a place on it: what's at pixel (x, y) of the picture retro_pd_assist_map gives (its page and crop)
 * - the section there (a dungeon's too), and for all its maps (gMapGroups' headers naming it) their wild monster, merged
 * by species as the assistant lists them, and their items with each one's flag ({place, here, wild, items, itemsLeft,
 * missing}). Its length (as retro_pd_assist), 0 = nothing there, -1 = no map. Between two frames. */
#define PD_ZONE_MAPS 48
RETRO_API int retro_pd_assist_zone(int x, int y, char *out, int cap) {
  if (!core || !game.cfg || !out || cap <= 0)
    return -1;
  snapshot();
  if (!snap.valid)
    return -1;
  const struct pd_map_art *art = pd_map_art(&game);
  if (!art || !art->ok || art->pages <= 0)
    return -1;
  int page = 0, tx = -1, ty = -1;
  pd_map_player_tile(&game, &snap, &page, &tx, &ty);
  if (page < 0 || page >= art->pages)
    page = 0;
  int l = art->crop[page][0], t = art->crop[page][1], r = art->crop[page][2], bt = art->crop[page][3];
  if (r <= l || bt <= t)
    l = t = 0;
  int sec = -1, dungeon = -1;
  pd_map_pick(&game, page, (x + l) / 8, (y + t) / 8, &sec, &dungeon);
  const int secs[2] = {sec, dungeon != sec ? dungeon : -1};
  if (secs[0] < 0 && secs[1] < 0)
    return 0;
  // The maps of those sections (ROM headers, group by group: a group ends at its first header that isn't one).
  uint32_t hdrs[PD_ZONE_MAPS];
  int groups[PD_ZONE_MAPS], nums[PD_ZONE_MAPS], nm = 0;
  if (PD_BE_IS_GBA())
    for (int g = 0; g < 64 && nm < PD_ZONE_MAPS; g++) {
      int found = 0;
      for (int n = 0; n < 256 && nm < PD_ZONE_MAPS; n++) {
        uint32_t at = pk_wide_map_header(core, g, n);
        uint8_t hdr[0x1C];
        if ((at >> 24) != 8 || !pd_lr_read_memory(core, at, hdr, sizeof hdr) || hdr[3] != 8 || hdr[7] != 8)
          break;
        found++;
        if (hdr[0x14] == secs[0] || (secs[1] >= 0 && hdr[0x14] == secs[1])) {
          hdrs[nm] = at, groups[nm] = g, nums[nm] = n;
          nm++;
        }
      }
      if (!found)
        break;
    }
  struct assist_buf b = {out, cap, 0};
  ab_raw(&b, "{\"place\":");
  const char *name = secs[0] >= 0 ? pd_mapsec_name(&game, secs[0]) : NULL;
  const char *dname = secs[1] >= 0 ? pd_mapsec_name(&game, secs[1]) : NULL;
  char both[96];
  if (name && *name && dname && *dname && strcmp(name, dname)) {
    snprintf(both, sizeof both, "%s · %s", name, dname);
    name = both;
  } else if (!name || !*name)
    name = dname;
  ab_str(&b, name ? name : "");
  ab_fmt(&b, ",\"here\":%s", snap.mapsec >= 0 && (snap.mapsec == secs[0] || snap.mapsec == secs[1]) ? "true" : "false");
  // Wild: every map's sets merged (a cave's floors), a species' slots kept by the highest odds.
  struct pd_wild_set all;
  memset(&all, 0, sizeof all);
  for (int i = 0; i < nm; i++) {
    struct pd_snapshot at = snap;
    at.mapGroup = groups[i], at.mapNum = nums[i], at.posOk = true;
    struct pd_wild_set w;
    if (!(game.cfg->gb || game.cfg->wildHeaders) || !pd_wild_here(&game, &at, &w))
      continue;
    for (int m = 0; m < PD_WILD_METHODS; m++)
      for (int k = 0; k < w.count[m]; k++) {
        int j = 0;
        while (j < all.count[m] && all.mons[m][j].species != w.mons[m][k].species)
          j++;
        if (j < all.count[m]) {
          struct pd_wild *y = &all.mons[m][j];
          if (w.mons[m][k].pct > y->pct)
            y->pct = w.mons[m][k].pct;
          if (w.mons[m][k].minLv < y->minLv)
            y->minLv = w.mons[m][k].minLv;
          if (w.mons[m][k].maxLv > y->maxLv)
            y->maxLv = w.mons[m][k].maxLv;
        } else if (all.count[m] < PD_WILD_MAX)
          all.mons[m][all.count[m]++] = w.mons[m][k];
      }
  }
  int missing[64], missingCount = 0;
  ab_raw(&b, ",\"wild\":[");
  assist_wild(&b, &all, missing, &missingCount);
  ab_raw(&b, "],\"items\":[");
  int itemsLeft = 0;
  {
    // Every map's items together; a gift (one person's script) found in several of its maps listed once.
    static int all3[3 * 192];
    int na = 0;
    for (int i = 0; i < nm && PD_BE_IS_GBA() && wideSupported; i++) {
      int it[3 * 64];
      int ni = pk_wide_items_at(core, hdrs[i], it, 64);
      for (int j = 0; j < ni && na < 192; j++) {
        bool dup = false;
        for (int q = 0; q < na && it[3 * j + 1] == 2; q++)
          dup |= all3[3 * q] == it[3 * j] && all3[3 * q + 1] == 2;
        if (dup)
          continue;
        all3[3 * na] = it[3 * j], all3[3 * na + 1] = it[3 * j + 1], all3[3 * na + 2] = it[3 * j + 2];
        na++;
      }
    }
    assist_items(&b, all3, na, &itemsLeft, 0);
  }
  ab_fmt(&b, "],\"itemsLeft\":%d,\"missing\":%d}", itemsLeft, missingCount);
  if (b.len < cap)
    out[b.len] = 0;
  else
    out[cap - 1] = 0;
  return b.len < cap ? b.len : b.len + 1;
}
