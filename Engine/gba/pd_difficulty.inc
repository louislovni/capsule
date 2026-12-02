/* DIFFICULTÉ (Capsule): the trainers' teams made stronger, as the battle starts - their IVs at the most (DIFFICILE), and
 * EVs on their best stats too (EXTRÊME); and on both, the trainer leads with the monster of its team that fares best
 * against the player's first one (its moves against the player's types, the player's moves against its own), where the
 * game would have sent the first of its list. The game's own AI picks its replacements by the same reasoning already
 * (GetMostSuitableMonToSwitchInto). The third generation's retail carts, any language; never a link, a co-op, a
 * Frontier or a tutorial battle, nor a wild one. Included by pd_libretro.c after pd_events.inc.
 * A gym leader's monsters also come up towards the player's highest level: half the gap (DIFFICILE), three quarters
 * (EXTRÊME), rounded up - a level 10 against a level 20 becomes 15, or 18. The leader is known by its trainer's entry
 * in the cart's gTrainers (found once by its shape, then by the team the game just built from it) and its name.
 * And on both the battle style is SET (« Défini ») in a trainer battle: when its monster faints, the game doesn't offer
 * the player to switch. The player's own choice is put back as the battle ends.
 *   retro_pd_difficulty(level)  0 normal, 1 difficile, 2 extrême
 * Licensed under the GNU GPL v3 (see LICENSE). */

#include "pd_save.h"
#include "pd_tables.h"

static int difficulty;
static uint32_t dfDone; /* the enemy team last strengthened (its personalities' sum); 0 = none since the last battle */
static uint32_t dfSeen; /* the team as it read on the frame before (a hash of it) */
/* The player's battle style while it's forced to SET (SaveBlock2's optionsBattleStyle, bit 1 of the byte at +0x15):
 * 0 shift, 1 set; -1 = not forced. */
static int dfStyle = -1;

RETRO_API void retro_pd_difficulty(int level) { difficulty = level < 0 ? 0 : level > 2 ? 2 : level; }

#define DF_BATTLE_DOUBLE 0x1u
#define DF_BATTLE_TRAINER 0x8u
/* LINK, MULTI, the Battle Tower / tutorials, the e-Reader's trainers, and every flag from 0x10000 (the Frontier's) */
#define DF_BATTLE_SKIP (0x2u | 0x40u | 0x100u | 0x200u | 0x800u | 0xFFFF0000u)

static bool df_game(void) {
  const struct pd_config *cfg = game.cfg;
  // A retail cart (pd_events.inc's ev_family: its own species and base stats, whatever its language).
  return ev_family() && cfg->enemyParty && cfg->playerParty && cfg->battleTypeFlags &&
         (!cfg->partyLayout || cfg->partyLayout == &pd_party_layout_vanilla);
}

static void df_read(uint32_t addr, uint8_t *out, int n) {
  for (int i = 0; i < n; i++)
    out[i] = (uint8_t)core->busRead8(core, addr + (uint32_t)i);
}
static void df_write(uint32_t addr, const uint8_t *in, int n) {
  for (int i = 0; i < n; i++)
    core->busWrite8(core, addr + (uint32_t)i, in[i]);
}
static uint16_t df_u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static void df_put16(uint8_t *p, int v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static uint32_t df_u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void df_put32(uint8_t *p, uint32_t v) { df_put16(p, (int)(v & 0xFFFF)), df_put16(p + 2, (int)(v >> 16)); }

/* A party monster, read: false = an empty slot, an egg, one that doesn't read. */
struct df_mon {
  struct pd_box_mon box;
  uint8_t raw[100];
  int species, level, t1, t2, moves[4];
};
static bool df_mon_at(uint32_t addr, struct df_mon *m) {
  df_read(addr, m->raw, 100);
  pd_box_mon_read(&m->box, m->raw);
  m->species = pd_box_mon_species(&m->box);
  m->level = m->raw[0x54];
  if (!m->box.checksumOk || m->species <= 0 || m->species >= PD_SAVE_SPECIES || pd_box_mon_egg(&m->box) ||
      (m->raw[0x13] & 1) || m->level < 1 || m->level > 100)
    return false;
  pd_species_type_pair(&game, m->species, &m->t1, &m->t2);
  for (int i = 0; i < 4; i++)
    m->moves[i] = pd_box_mon_move(&m->box, i);
  return true;
}

/* The best hit [a] lands on [b]: its damaging moves' type against b's types, x1.5 for its own type (STAB), in
 * hundredths; 100 when it has none. */
static int df_hit(const struct df_mon *a, const struct df_mon *b) {
  int best = 0;
  for (int i = 0; i < 4; i++) {
    int mv = a->moves[i];
    if (mv <= 0 || pd_move_power(&game, mv) <= 1)
      continue;
    int type = pd_move_type(&game, mv);
    int pct = pd_type_multiplier_pct(&game, type, b->t1, b->t2);
    if (type == a->t1 || type == a->t2)
      pct = pct * 3 / 2;
    if (pct > best)
      best = pct;
  }
  return best ? best : 100;
}

/* IVs at 31 (and, at EXTRÊME, 252 EVs on Speed and on its better attack, 6 on HP), the stats worked out again, full
 * health. */
static void df_strengthen(uint32_t addr, struct df_mon *m) {
  uint8_t *d = m->box.data;
  uint32_t ivWord = df_u32(d + 36 + 4);
  df_put32(d + 36 + 4, (ivWord & 0xC0000000u) | 0x3FFFFFFFu);
  int ivs[6] = {31, 31, 31, 31, 31, 31}, evs[6];
  if (difficulty >= 2) {
    const uint8_t *base = pd_save_base_stats[m->species]; /* HP, Attack, Defense, Speed, Sp. Atk, Sp. Def */
    bool special = base[4] > base[1];
    d[24 + 0] = 6, d[24 + 1] = special ? 0 : 252, d[24 + 2] = 0, d[24 + 3] = 252, d[24 + 4] = special ? 252 : 0, d[24 + 5] = 0;
  }
  for (int i = 0; i < 6; i++)
    evs[i] = d[24 + i];
  uint8_t out[PD_SAVE_RECORD];
  pd_box_mon_encode(&m->box, out);
  memcpy(m->raw, out, PD_SAVE_RECORD);
  int stats[6];
  pd_save_stats(m->species, m->level, ivs, evs, (int)(pd_box_mon_personality(&m->box) % 25), stats);
  for (int i = 0; i < 6; i++)
    df_put16(m->raw + 0x58 + i * 2, stats[i]);
  if (df_u16(m->raw + 0x56) > 0)
    df_put16(m->raw + 0x56, stats[0]);
  df_write(addr, m->raw, 100);
}

/* The battle style SET in a trainer battle (difficulty on), the player's own put back after it - or as soon as the
 * difficulty is off. */
static void df_battle_style(bool force) {
  const struct pd_config *cfg = game.cfg;
  uint32_t sb2 = cfg ? cfg->saveBlock2Ptr : 0; // where SaveBlock2 is now (Emerald / FireRed move it about)
  if (cfg && !cfg->staticSaveBlocks && !pd_lr_read_memory(core, cfg->saveBlock2Ptr, &sb2, 4))
    sb2 = 0;
  if ((sb2 >> 24) != 2)
    return;
  uint8_t b = (uint8_t)core->busRead8(core, sb2 + 0x15);
  if (!force) {
    if (dfStyle >= 0) {
      core->busWrite8(core, sb2 + 0x15, (uint8_t)(dfStyle ? b | 2 : b & ~2));
      dfStyle = -1;
    }
    return;
  }
  if (dfStyle < 0)
    dfStyle = (b & 2) ? 1 : 0;
  if (!(b & 2))
    core->busWrite8(core, sb2 + 0x15, (uint8_t)(b | 2));
}

/* GYM LEADERS. The cart's gTrainers, found once: the longest run of 0x28-byte entries that read as trainers (party
 * flags, a name, up to 6 monsters, a party in the cart). 0 = not found. And the gym leaders' trainer class: the one most
 * of the entries named as this region's leaders have (FireRed also names placeholder trainers after Hoenn's leaders,
 * Emerald a trainer after Sabrina, and other trainers share a leader's name). */
static uint32_t dfTrainers, dfTrainerCount;
static int dfLeaderClass = -1;
static const unsigned char *dfRom; /* the cart they were found in */
static bool dfTrainersLooked;

static uint32_t df_rom32(uint32_t off) { return off + 4 <= romLen ? (uint32_t)romData[off] | (uint32_t)romData[off + 1] << 8 | (uint32_t)romData[off + 2] << 16 | (uint32_t)romData[off + 3] << 24 : 0; }

static bool df_trainer_ok(uint32_t off) {
  if (off + 0x28 > romLen || romData[off] > 3)
    return false;
  uint32_t dbl = df_rom32(off + 0x18), ai = df_rom32(off + 0x1C), n = df_rom32(off + 0x20), party = df_rom32(off + 0x24);
  if (dbl > 1 || ai > 0xFFFF || n > 6 || party < 0x08000000u || party - 0x08000000u >= romLen)
    return false;
  for (int i = 0; i < 12; i++)
    if (romData[off + 4 + (uint32_t)i] == 0xFF)
      return true;
  return false;
}

static void df_trainer_name(uint32_t off, char out[16]);
static bool df_leader_name(const char *name);

static void df_find_trainers(void) {
  dfTrainersLooked = true, dfTrainers = dfTrainerCount = 0, dfLeaderClass = -1, dfRom = romData;
  if (!romData || romLen < 0x100000)
    return;
  for (uint32_t off = 0; off + 0x28 <= romLen; off += 4) {
    if (!df_trainer_ok(off))
      continue;
    uint32_t n = 1;
    while (df_trainer_ok(off + n * 0x28))
      n++;
    if (n > dfTrainerCount)
      dfTrainers = off, dfTrainerCount = n;
    off += (n - 1) * 0x28;
  }
  if (dfTrainerCount < 200) {
    dfTrainers = dfTrainerCount = 0;
    return;
  }
  int count[256] = {0}, most = 0;
  for (uint32_t t = 0; t < dfTrainerCount; t++) {
    char name[16];
    df_trainer_name(dfTrainers + t * 0x28, name);
    if (!df_leader_name(name))
      continue;
    int c = romData[dfTrainers + t * 0x28 + 1];
    if (++count[c] > most)
      most = count[c], dfLeaderClass = c;
  }
}

/* The gym leaders' names as the carts write them (English, French; letters only, accents as their plain letter). */
static const char *const DF_LEADERS_HOENN[] = {"ROXANNE", "BRAWLY", "WATTSON", "FLANNERY", "NORMAN", "WINONA",
                                                "TATELIZA", "JUAN", "WALLACE", "BASTIEN", "VOLTERE", "ADRIANE",
                                                "ALIZEE", "LEVYTATIA", "MARC", NULL};
static const char *const DF_LEADERS_KANTO[] = {"BROCK", "MISTY", "LTSURGE", "ERIKA", "KOGA", "SABRINA", "BLAINE",
                                                "GIOVANNI", "PIERRE", "ONDINE", "MAJORBOB", "MORGANE", "AUGUSTE", NULL};

static bool df_leader_name(const char *name) {
  for (const char *const *l = ev_family() == EV_FRLG ? DF_LEADERS_KANTO : DF_LEADERS_HOENN; *l; l++)
    if (!strcmp(name, *l))
      return true;
  return false;
}

/* A trainer entry's name, its letters only (the third generation's charset: A-Z, a-z, a few accented capitals). */
static void df_trainer_name(uint32_t off, char out[16]) {
  int n = 0;
  for (int i = 0; i < 12 && n < 15; i++) {
    uint8_t c = romData[off + 4 + (uint32_t)i];
    if (c == 0xFF)
      break;
    if (c >= 0xBB && c <= 0xD4)
      out[n++] = (char)('A' + c - 0xBB);
    else if (c >= 0xD5 && c <= 0xEE)
      out[n++] = (char)('A' + c - 0xD5);
    else if (c >= 0x01 && c <= 0x03)
      out[n++] = 'A';
    else if (c == 0x04)
      out[n++] = 'C';
    else if (c >= 0x05 && c <= 0x08)
      out[n++] = 'E';
  }
  out[n] = 0;
}

/* Is the team the game just built a gym leader's? Its trainer: the entry whose party reads as these monsters, in
 * order (species, level); a party's monsters are 8 bytes each, 14 or 16 with their own moves (both read). */
static bool df_is_leader(const struct df_mon team[6], const bool have[6]) {
  if (!dfTrainersLooked || dfRom != romData)
    df_find_trainers();
  if (!dfTrainerCount)
    return false;
  int n = 0;
  for (int i = 0; i < 6; i++)
    n += have[i];
  if (!n)
    return false;
  for (uint32_t t = 0; t < dfTrainerCount; t++) {
    uint32_t off = dfTrainers + t * 0x28;
    if (df_rom32(off + 0x20) != (uint32_t)n)
      continue;
    uint32_t party = df_rom32(off + 0x24) - 0x08000000u;
    int flags = romData[off];
    const int strides[3] = {(flags & 1) ? 16 : 8, (flags & 1) ? 14 : 8, 0};
    for (int k = 0; k < 2 && strides[k]; k++) {
      bool same = true;
      for (int i = 0, j = 0; i < 6 && same; i++) {
        if (!have[i])
          continue;
        uint32_t e = party + (uint32_t)(j++ * strides[k]);
        if (e + 6 > romLen || romData[e + 2] != team[i].level ||
            (int)(romData[e + 4] | romData[e + 5] << 8) != team[i].species)
          same = false;
      }
      if (!same)
        continue;
      char name[16];
      df_trainer_name(off, name);
      return romData[off + 1] == dfLeaderClass && df_leader_name(name);
    }
  }
  return false;
}

/* A gym leader's monster brought up towards the player's highest level: the gap times pct, rounded up; its EXP
 * with it (its growth rate's for the level). */
static void df_level_up(struct df_mon *m, int top, int pct) {
  if (top <= m->level)
    return;
  int level = m->level + ((top - m->level) * pct + 99) / 100;
  if (level > 100)
    level = 100;
  uint32_t exp = pd_save_exp_for(m->species, level);
  if (exp)
    df_put32(m->box.data + 4, exp);
  m->level = level;
  m->raw[0x54] = (uint8_t)level;
}

/* Each frame: a trainer battle that just made its team gets it strengthened, once. */
static void df_after_frame(void) {
  if (!difficulty || !df_game()) {
    if (dfStyle >= 0 && core && game.cfg)
      df_battle_style(false);
    return;
  }
  const struct pd_config *cfg = game.cfg;
  uint32_t flags = 0;
  pd_lr_read_memory(core, cfg->battleTypeFlags, &flags, 4);
  uint8_t main = 0;
  pd_lr_read_memory(core, cfg->gMain + (cfg->inBattleOff ? cfg->inBattleOff : 0x439), &main, 1);
  bool trainer = (flags & DF_BATTLE_TRAINER) && !(flags & DF_BATTLE_SKIP);
  df_battle_style(trainer && (main & 2));
  if (!trainer) {
    dfDone = dfSeen = 0;
    return;
  }
  struct df_mon team[6];
  bool have[6];
  uint32_t sig = 0;
  int n = 0;
  for (int i = 0; i < 6; i++) {
    have[i] = df_mon_at(cfg->enemyParty + (uint32_t)i * 100, &team[i]);
    if (have[i])
      sig += pd_box_mon_personality(&team[i].box) + (uint32_t)i, n++;
  }
  if (!n || sig == dfDone)
    return;
  // The game builds its team over a frame's end at times (a frame stops wherever the game is): only a team whole (its
  // stats worked out) and the same as on the frame before.
  uint32_t whole = 2166136261u;
  for (int i = 0; i < 6; i++) {
    if (!have[i])
      continue;
    if (df_u16(team[i].raw + 0x58) == 0 || df_u16(team[i].raw + 0x56) == 0) {
      dfSeen = 0;
      return;
    }
    for (int j = 0; j < 100; j++)
      whole = (whole ^ team[i].raw[j]) * 16777619u;
  }
  if (whole != dfSeen) {
    dfSeen = whole;
    return;
  }
  dfDone = sig;
  // A gym leader: its team towards the player's highest level.
  if (df_is_leader(team, have)) {
    int top = 0;
    for (int i = 0; i < 6; i++) {
      struct df_mon mine;
      if (df_mon_at(cfg->playerParty + (uint32_t)i * 100, &mine) && mine.level > top)
        top = mine.level;
    }
    for (int i = 0; i < 6; i++)
      if (have[i])
        df_level_up(&team[i], top, difficulty >= 2 ? 75 : 50);
  }
  for (int i = 0; i < 6; i++)
    if (have[i])
      df_strengthen(cfg->enemyParty + (uint32_t)i * 100, &team[i]);
  // The lead: the one that fares best against the player's first healthy monster (a single battle; the first of its
  // list when none does clearly better).
  if (flags & DF_BATTLE_DOUBLE || !have[0])
    return;
  struct df_mon you;
  bool found = false;
  for (int i = 0; i < 6 && !found; i++)
    found = df_mon_at(cfg->playerParty + (uint32_t)i * 100, &you) && df_u16(you.raw + 0x56) > 0;
  if (!found)
    return;
  int best = 0, bestScore = 0;
  for (int i = 0; i < 6; i++) {
    if (!have[i])
      continue;
    int score = df_hit(&team[i], &you) * 100 / df_hit(&you, &team[i]);
    if (i == 0 || score > bestScore + 10)
      best = i, bestScore = score;
  }
  if (best) {
    uint8_t a[100], b[100];
    df_read(cfg->enemyParty, a, 100);
    df_read(cfg->enemyParty + (uint32_t)best * 100, b, 100);
    df_write(cfg->enemyParty, b, 100);
    df_write(cfg->enemyParty + (uint32_t)best * 100, a, 100);
  }
}
