/* ÉVÉNEMENTS (Capsule): the distribution events of the third generation, long over, that opened a monster's island to
 * those who went - their ticket (a key item) and the flag the gift set, put in the running game's save as the
 * distribution did, so the ferry takes the player there; the rest (the ferry's own rule: the game finished, the Rainbow
 * Pass) is the game's. Retail carts only (each family's own flags, items and bag), recognised by their header's code;
 * hacks keep their own. Included by pd_libretro.c after pd_assist.inc (its JSON helpers, the snapshot, the config).
 *   retro_pd_events(out, cap)  the game's events as JSON: {"events":[{"id", "item", "monster", "where", "when", "have"}]}
 *   retro_pd_event_give(id)    0 given, 1 had it already, 2 not now (a battle, no save read), 3 the key items' pocket is
 *                              full, 4 no such event in this game
 * Licensed under the GNU GPL v3 (see LICENSE). */

#define EV_EMERALD 1
#define EV_FRLG 2
#define EV_RS 4

static const struct pd_event {
  int id, families;
  uint16_t item;
  uint16_t flagEmerald, flagFrlg, flagRs; /* the ferry's flag in each family (0 = not there) */
  const char *name, *monster, *where; /* where: Emerald's and Ruby / Sapphire's port (FireRed / LeafGreen's below) */
} EVENTS[] = {
    {1, EV_EMERALD | EV_RS, 275, 0x8B3, 0, 0x853, "Passe Éon", "Latios ou Latias", "Île du Sud, par le bateau du port de Nénucrique"},
    {2, EV_EMERALD | EV_FRLG, 371, 0x8D5, 0x84B, 0, "Ticket Aurora", "Deoxys", "Île Aurore, par le bateau du port de Nénucrique"},
    {3, EV_EMERALD | EV_FRLG, 370, 0x8E0, 0x84A, 0, "Ticket Mystik", "Lugia et Ho-Oh", "Rocher Nombril, par le bateau du port de Nénucrique"},
    {4, EV_EMERALD, 376, 0x8D6, 0, 0, "Vieille Carte", "Mew", "Île Lointaine, par le bateau du port de Nénucrique"},
};

/* The cart's family from its header's code. */
static int ev_family(void) {
  // A retail cart: 16 MB, its own title (a hack of the same size and header keeps the game's flags and items: harmless).
  if (!core || !PD_BE_IS_GBA() || !romData || romLen != 16u * 1024 * 1024 || !game.cfg || game.cfg->gb)
    return 0;
  if (memcmp(romData + 0xA0, "POKEMON ", 8))
    return 0;
  const char *code = (const char *)romData + 0xAC;
  if (!memcmp(code, "BPE", 3))
    return EV_EMERALD;
  if (!memcmp(code, "BPR", 3) || !memcmp(code, "BPG", 3))
    return EV_FRLG;
  if (!memcmp(code, "AXV", 3) || !memcmp(code, "AXP", 3))
    return EV_RS;
  return 0;
}

static uint16_t ev_flag(const struct pd_event *e, int family) {
  return family == EV_EMERALD ? e->flagEmerald : family == EV_FRLG ? e->flagFrlg : e->flagRs;
}

/* SaveBlock1, SaveBlock2 and the key items' pocket (its slots, capacity) where the game keeps them now. */
static bool ev_blocks(uint32_t *sb1, uint32_t *sb2, uint32_t *keySlots, int *keyCap) {
  const struct pd_config *cfg = game.cfg;
  uint32_t a = 0, b = 0;
  if (cfg->staticSaveBlocks) {
    a = cfg->saveBlock1Ptr, b = cfg->saveBlock2Ptr;
  } else if (!pd_lr_read_memory(core, cfg->saveBlock1Ptr, &a, 4) || !pd_lr_read_memory(core, cfg->saveBlock2Ptr, &b, 4)) {
    return false;
  }
  if ((a >> 24) != 2 || (b >> 24) != 2)
    return false;
  *sb1 = a, *sb2 = b, *keySlots = 0, *keyCap = 0;
  for (int p = 0; p < cfg->bagCount && p < PD_BAG_POCKETS_MAX; p++) {
    if (cfg->bagOrder[p] != PD_POCKET_KEY)
      continue;
    uint8_t pocket[8];
    if (!pd_lr_read_memory(core, cfg->bagPockets + (uint32_t)p * 8, pocket, 8))
      return false;
    *keySlots = (uint32_t)(pocket[0] | pocket[1] << 8 | pocket[2] << 16 | (uint32_t)pocket[3] << 24);
    *keyCap = pocket[4];
  }
  return (*keySlots >> 24) == 2 && *keyCap > 0 && *keyCap <= 64;
}

static bool ev_flag_get(uint32_t sb1, uint16_t flag) {
  uint8_t b = 0;
  return pd_lr_read_memory(core, sb1 + game.cfg->flagsOff + flag / 8, &b, 1) && (b >> (flag % 8) & 1);
}

/* The key items' pocket's slot holding [item] (-1 none), and its first free one. */
static int ev_slot(uint32_t slots, int cap, uint16_t item, int *free) {
  *free = -1;
  for (int i = 0; i < cap; i++) {
    uint8_t s[2] = {0, 0};
    pd_lr_read_memory(core, slots + (uint32_t)i * 4, s, 2);
    int id = s[0] | s[1] << 8;
    if (id == item)
      return i;
    if (!id && *free < 0)
      *free = i;
  }
  return -1;
}

static void ev_write(uint32_t addr, const uint8_t *b, int n) {
  for (int i = 0; i < n; i++)
    core->busWrite8(core, addr + (uint32_t)i, b[i]);
}

RETRO_API int retro_pd_events(char *out, int cap) {
  struct assist_buf b = {out, cap, 0};
  int family = ev_family();
  uint32_t sb1 = 0, sb2 = 0, slots = 0;
  int kcap = 0;
  bool read = family && ev_blocks(&sb1, &sb2, &slots, &kcap);
  ab_raw(&b, "{\"events\":[");
  bool first = true;
  for (size_t i = 0; family && i < sizeof EVENTS / sizeof EVENTS[0]; i++) {
    const struct pd_event *e = &EVENTS[i];
    if (!(e->families & family))
      continue;
    int freeSlot;
    bool have = read && ev_flag_get(sb1, ev_flag(e, family)) && ev_slot(slots, kcap, e->item, &freeSlot) >= 0;
    ab_fmt(&b, "%s{\"id\":%d,\"item\":", first ? "" : ",", e->id);
    ab_str(&b, e->name);
    ab_raw(&b, ",\"monster\":");
    ab_str(&b, e->monster);
    ab_raw(&b, ",\"where\":");
    ab_str(&b, family != EV_FRLG ? e->where
               : e->id == 2   ? "Île Aurore, par le bateau de Carmin sur Mer"
                              : "Rocher Nombril, par le bateau de Carmin sur Mer");
    ab_raw(&b, ",\"when\":");
    ab_str(&b, family == EV_FRLG ? "Avec le Passe Arc-en-ciel (après la Ligue)" : "Après la Ligue");
    ab_fmt(&b, ",\"have\":%s}", have ? "true" : "false");
    first = false;
  }
  ab_fmt(&b, "],\"ready\":%s}", read && !snap.inBattle ? "true" : "false");
  if (b.len < b.cap)
    out[b.len] = 0;
  return b.len;
}

RETRO_API int retro_pd_event_give(int id) {
  int family = ev_family();
  const struct pd_event *e = NULL;
  for (size_t i = 0; i < sizeof EVENTS / sizeof EVENTS[0]; i++)
    if (EVENTS[i].id == id && (EVENTS[i].families & family))
      e = &EVENTS[i];
  if (!e)
    return 4;
  uint32_t sb1, sb2, slots;
  int kcap;
  if (snap.inBattle || !ev_blocks(&sb1, &sb2, &slots, &kcap))
    return 2;
  uint16_t flag = ev_flag(e, family);
  int freeSlot;
  int at = ev_slot(slots, kcap, e->item, &freeSlot);
  bool flagSet = ev_flag_get(sb1, flag);
  if (at >= 0 && flagSet)
    return 1;
  if (at < 0 && freeSlot < 0)
    return 3;
  if (at < 0) {
    // The ticket in the key items' pocket: its count 1, hidden with SaveBlock2's key where the game has one.
    uint16_t qty = 1;
    if (game.cfg->encryptionKeyOff >= 0) {
      uint8_t k[2] = {0, 0};
      pd_lr_read_memory(core, sb2 + (uint32_t)game.cfg->encryptionKeyOff, k, 2);
      qty ^= (uint16_t)(k[0] | k[1] << 8);
    }
    uint8_t slot[4] = {(uint8_t)e->item, (uint8_t)(e->item >> 8), (uint8_t)qty, (uint8_t)(qty >> 8)};
    ev_write(slots + (uint32_t)freeSlot * 4, slot, 4);
  }
  if (!flagSet) {
    uint8_t v = 0;
    uint32_t addr = sb1 + game.cfg->flagsOff + flag / 8;
    pd_lr_read_memory(core, addr, &v, 1);
    v |= (uint8_t)(1 << (flag % 8));
    ev_write(addr, &v, 1);
  }
  return 0;
}
