/* Co-op joined battles on Unbound (COOP_UNBOUND.md): FireRed's own four-player link multi battle on both games, two of
 * its players the two humans (the host link player 0, battler 0; the partner link player 1, battler 2) and two of them
 * stood in for by the bridge (link players 2 and 3, battlers 1 and 3: the AI side). link.c's block layer is the Thumb
 * bridge of coop_link_fr.s; the blocks the two AI players would send are written here into both games alike, from the
 * host's chosen opponents (the same bytes on both sides); on the host the AI battlers get the AI's controller, on the
 * partner the link opponent's that shows what the host's AI did. Included by pd_coop_battle.inc. GPL-3.0. */

#include "pd_coop_fr_link_gen.h"

#define FRL_MON 100u
#define FRL_BLOCK 0x100
#define FRL_Q 32
#define FRL_LINK_PLAYER 0x1Cu
#define FRL_MULTIUSE_STATE 0 /* gBattleCommunication[0] */
#define FRL_BATTLE_TYPE (0x01u | 0x02u | 0x08u | 0x40u) /* DOUBLE | LINK | TRAINER | MULTI */

static struct {
  bool installed, active, master, ctrlSet, ended;
  bool duel; /* a duel: the two players against each other (a link single battle, each its whole party), nothing kept */
  int patches;
  uint8_t backup[6 * FRL_MON];
  uint8_t partyCount;
  uint8_t ai[6 * FRL_MON]; /* the opponents' side as gEnemyParty will hold it */
  uint8_t out[FRL_Q][FRL_BLOCK];
  int outLen[FRL_Q], outHead, outCount;
  uint8_t in[FRL_Q][FRL_BLOCK];
  int inLen[FRL_Q], inHead, inCount;
  int frames;
  const char *why;
  bool held, aiHave, resultReady, wild;
  /* the end: the host's copy of the partner's three (the battle's own: EXP, levels, moves, HP of all three) for the partner */
  uint8_t final[3 * FRL_MON];
  int finalSent, finalGot, endWait; /* the host: parts sent (2 = all); the partner: parts got (bits) */
  uint32_t partnerOt;               /* the partner's trainer ID: the OT of a Pokemon its ball caught */
  uint8_t before[3][5];             /* this player's three as the battle took them: personality, level */
  uint32_t hostFlags;               /* the host's trainer battle: its own battle type, given back at the end */
  int trainerA, trainerB;           /* the trainers fought (0: none, a wild battle) */
  uint32_t moneyBefore;             /* the money as the battle began (a loss: what the white-out took) */
  int outcome, aiSent;
  uint8_t seqOut;
} frl;

static uint32_t frl_r32(uint32_t a) { return (uint32_t)core->busRead32(core, a); }
static uint8_t frl_r8(uint32_t a) { return (uint8_t)core->busRead8(core, a); }
static void frl_w8(uint32_t a, uint8_t v) { core->busWrite8(core, a, v); }
static void frl_w16(uint32_t a, uint16_t v) { core->busWrite16(core, a, v); }
static void frl_w32(uint32_t a, uint32_t v) { core->busWrite32(core, a, v); }
static void frl_put(uint32_t a, const uint8_t *p, uint32_t n) {
  for (uint32_t i = 0; i < n; i++)
    frl_w8(a + i, p[i]);
}
static void frl_get(uint32_t a, uint8_t *p, uint32_t n) {
  for (uint32_t i = 0; i < n; i++)
    p[i] = frl_r8(a + i);
}
/* The player's trainer ID (SaveBlock2 + 0xA: not word-aligned, read a byte at a time). */
static uint32_t frl_own_ot(uint32_t sb2) {
  uint8_t b[4];
  frl_get(sb2 + 0xA, b, 4);
  return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}
static uint32_t frl_call4(uint32_t fn, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
  const uint32_t args[4] = {a, b, c, d};
  return cb_call(core, fn | 1u, args);
}
static uint32_t frl_call(uint32_t fn, uint32_t a, uint32_t b) {
  const uint32_t args[4] = {a, b, 0, 0};
  return cb_call(core, fn | 1u, args);
}

/* The code in the ROM's free tail (once a game). */
static bool frl_install(void) {
  if (frl.installed)
    return true;
  if (!frlgCfru) {
    frl.why = "not Unbound";
    return false;
  }
  for (size_t i = 0; i < sizeof FRL_HOOKS / sizeof FRL_HOOKS[0]; i++)
    if (frl_r32(FRL_HOOKS[i].fn) != FRL_HOOKS[i].orig0 || frl_r32(FRL_HOOKS[i].fn + 4) != FRL_HOOKS[i].orig1) {
      frl.why = FRL_HOOKS[i].name;
      return false;
    }
  if (frl_r32(0x0809AA88u) != FRL_ITEMS) { /* the item table the bag's hook reads (ItemId_GetBattleFunc's literal) */
    frl.why = "items";
    return false;
  }
  if (!pk_cheats_block(core, FRL_CODE, FRL_CODE_BYTES, (int)sizeof FRL_CODE_BYTES, FRL_CODE_FREE_CRC)) {
    frl.why = "code block";
    return false;
  }
  frl.installed = true;
  return true;
}

/* CFRU's own changes taken out for the link battle (FireRed's bytes back): its hook in BattleIntroDrawTrainersOrMonsSprites
 * draws the second foe's trainer again (MultiBattleAddSecondOpponent), which a link multi battle already draws - a second
 * DRAWTRAINERPIC to the same battler, and the controllers wait for each other for good. */
static const struct { uint32_t addr, cfru, fr; } FRL_UNDO[] = {
    {0x080132F8u, 0x47004800u, 0x7810464Au}, /* ldr r0, =MultiBattleAddSecondOpponentHook; bx r0 -> mov r2, r9; ldrb r0, [r2] */
    {0x080132FCu, 0x089A3DCDu, 0x70103001u}, /* .word                                             -> adds r0, #1; strb r0, [r2] */
    /* CFRU's atk23_getexp gives no EXP in a LINK battle: its flags mask without LINK (the battle's EXP is the master's, and
     * each player's three come back from the battle party) */
    {0x089E1E54u, 0x0E080982u, 0x0E080980u},
    /* the battle script's level-up box and move learning for the partner's Pokemon (coop_link_fr.s: LVLBOX, LEARN) */
    {0x0899FFFCu + 0x6Cu * 4, FRL_Cmd_drawlvlupbox | 1u, FRL_ENTRY_LVLBOX},
    {0x0899FFFCu + 0x59u * 4, FRL_Cmd_handlelearnnewmove | 1u, FRL_ENTRY_LEARN},
    /* catching (coop_link_fr.s: CATCH_DEX, CATCH_GIVE), and the bag, which CFRU's IsBagDisabled shuts in any LINK battle: its
     * flags mask without LINK (ItemId_GetBattleFunc's hook lets only Poke Balls through) */
    {0x0899FFFCu + 0xF1u * 4, FRL_CFRU_TRYSETCAUGHTMONDEXFLAGS, FRL_ENTRY_CATCH_DEX},
    {0x0899FFFCu + 0xF0u * 4, 0x089C97ADu, FRL_ENTRY_CATCH_GIVE},
    {0x089FAD44u, 0x06000902u, 0x06000900u},
};
#define FRL_PATCHES ((int)(sizeof FRL_HOOKS / sizeof FRL_HOOKS[0]) * 2 + (int)(sizeof FRL_UNDO / sizeof FRL_UNDO[0]))

static uint32_t frl_patch_addr(int i) {
  int h = (int)(sizeof FRL_HOOKS / sizeof FRL_HOOKS[0]) * 2;
  return i < h ? FRL_HOOKS[i / 2].fn + 4u * (uint32_t)(i % 2) : FRL_UNDO[i - h].addr;
}

static void frl_patches_out(void) {
  for (int i = frl.patches - 1; i >= 0; i--)
    pk_cheats_unpatch_range(core, frl_patch_addr(i), 4);
  frl.patches = 0;
}

/* Each hook's 8 bytes in two words (the cheat engine's patches are 4 bytes at most). */
static bool frl_patches_in(void) {
  const int hooks = (int)(sizeof FRL_HOOKS / sizeof FRL_HOOKS[0]) * 2;
  for (int i = 0; i < FRL_PATCHES; i++) {
    int h = i / 2, half = i % 2;
    uint8_t expect[4], value[4];
    uint32_t addr = frl_patch_addr(i);
    if (i >= hooks) {
      put32(expect, FRL_UNDO[i - hooks].cfru), put32(value, FRL_UNDO[i - hooks].fr);
    } else {
      put32(expect, half ? FRL_HOOKS[h].orig1 : FRL_HOOKS[h].orig0);
      if (half)
        put32(value, FRL_HOOKS[h].entry);
      else
        put16(value, 0x4B00), put16(value + 2, 0x4718); /* ldr r3, [pc, #0]; bx r3; .word entry */
    }
    /* a duel is a link battle as the game knows it: no EXP (getexp's mask), no bag (IsBagDisabled's mask) */
    if (frl.duel && i >= hooks && (addr == 0x089E1E54u || addr == 0x089FAD44u)) {
      frl.patches = i + 1;
      continue;
    }
    if (pk_cheats_patch_overlaps(addr, 4) || !pk_cheats_patch(core, addr, expect, 4, addr, value, 4)) {
      frl_patches_out();
      frl.why = i >= hooks ? "CFRU's intro hook" : FRL_HOOKS[h].name;
      return false;
    }
    frl.patches = i + 1;
  }
  return true;
}

static void frl_link_player(int index, const uint8_t *name, int gender, uint32_t ot, int id) {
  uint32_t a = FRL_gLinkPlayers + (uint32_t)index * FRL_LINK_PLAYER;
  for (uint32_t b = 0; b < FRL_LINK_PLAYER; b++)
    frl_w8(a + b, 0);
  frl_w16(a, 4 | (2 << 8)); /* VERSION_FIRE_RED, the game's own version tag in the high byte */
  frl_w32(a + 4, ot);
  frl_put(a + 8, name, 8);
  frl_w8(a + 0x13, (uint8_t)gender);
  frl_w32(a + 0x14, 0x2211); /* LINKTYPE_BATTLE: TryReceiveLinkBattleData takes only its blocks */
  frl_w16(a + 0x18, (uint16_t)id);
  frl_w16(a + 0x1A, 2); /* LANGUAGE_ENGLISH */
}

static void frl_text_in(void);

/* Into the battle, from the free field. [ai]: the opponents' six (gEnemyParty's order: the second AI's three, then the
 * first's), the same bytes on both games. 1 = begun. */
static int frl_begin(bool master, const uint8_t partnerName[8], int partnerGender, uint32_t partnerOt, const uint8_t *ai, bool held) {
  if (frl.active) {
    frl.why = "already";
    return 0;
  }
  if (!frl_install())
    return 0;
  if (((uint32_t)frl_r32(FRL_gMain + 4) & ~1u) != FRL_CB2_Overworld || (frl_r8(FRL_gMain + 0x439) & 2)) {
    frl.why = "not on the field";
    return 0;
  }
  uint32_t sb2 = frl_r32(FRL_gSaveBlock2Ptr);
  if (sb2 < 0x02000000u || sb2 >= 0x02040000u) {
    frl.why = "no save block";
    return 0;
  }
  if (!frl_patches_in())
    return 0;
  frl_text_in();
  memset(frl.out, 0, sizeof frl.out);
  frl.outHead = frl.outCount = frl.inHead = frl.inCount = 0;
  frl.master = master;
  frl.ctrlSet = frl.ended = false;
  frl.frames = 0;
  frl.held = held;
  frl.aiHave = ai != NULL;
  frl.aiSent = master && !frl.duel ? 0 : 3; /* the host sends the opponents' six first (three blocks), the partner waits */
  frl.resultReady = false;
  frl.outcome = 0;
  frl.trainerA = frl.trainerB = 0;
  frl.moneyBefore = frl_call(FRL_GetMoney, frl_r32(FRL_gSaveBlock1Ptr) + 0x290u, 0);
  frl.finalSent = 2, frl.finalGot = 0, frl.endWait = 0; /* nothing owed until the end */
  frl.seqOut = 0;
  if (ai)
    memcpy(frl.ai, ai, sizeof frl.ai);
  frl_get(FRL_gPlayerParty, frl.backup, sizeof frl.backup);
  frl.partyCount = frl_r8(FRL_gPlayerPartyCount);
  for (int i = 0; i < 3; i++)
    memcpy(frl.before[i], frl.backup + i * FRL_MON, 4), frl.before[i][4] = frl.backup[i * FRL_MON + 0x54];
  /* the bridge's RAM */
  for (uint32_t b = 0; b < 8; b++)
    frl_w8(FRL_RAM + b, 0);
  frl_w8(FRL_RAM + 0x20, 0); /* no catch */
  frl_w8(FRL_RAM + 0x0C, 0); /* not one trainer (yet) */
  frl_w8(FRL_RAM + 0x0E, frl.duel ? 1 : 0); /* a duel: link opponents stay link opponents (coop_link_fr.s) */
  frl.partnerOt = partnerOt;
  frl_w8(FRL_RAM + 0, 1);
  frl_w8(FRL_RAM + 1, master ? 0 : 1);
  /* the players: 0 the host (battler 0), 1 the partner (battler 2), 2 and 3 the AI side (battlers 1 and 3) */
  uint8_t own[8];
  frl_get(sb2, own, 8);
  int ownGender = frl_r8(sb2 + 8);
  uint32_t ownOt = frl_own_ot(sb2);
  const uint8_t foe[8] = {0xBB, 0xC3, 0xFF, 0, 0, 0, 0, 0}; /* "AI" until the trainers' own names */
  if (frl.duel) { /* two link players: 0 the host, 1 the partner */
    frl_link_player(master ? 0 : 1, own, ownGender, ownOt, master ? 0 : 1);
    frl_link_player(master ? 1 : 0, partnerName, partnerGender, partnerOt, master ? 1 : 0);
    for (uint32_t b = 0; b < 2 * FRL_LINK_PLAYER; b++)
      frl_w8(FRL_gLinkPlayers + 2 * FRL_LINK_PLAYER + b, 0);
  } else {
    frl_link_player(master ? 0 : 1, own, ownGender, ownOt, master ? 0 : 2);
    frl_link_player(master ? 1 : 0, partnerName, partnerGender, partnerOt, master ? 2 : 0);
    frl_link_player(2, foe, 0, 0, 1);
    frl_link_player(3, foe, 0, 0, 3);
  }
  {
    uint32_t a = FRL_gLocalLinkPlayer;
    for (uint32_t b = 0; b < FRL_LINK_PLAYER; b++)
      frl_w8(a + b, frl_r8(FRL_gLinkPlayers + (uint32_t)(master ? 0 : 1) * FRL_LINK_PLAYER + b));
  }
  for (int p = 0; p < 4; p++)
    frl_w8(FRL_gBlockReceivedStatus + (uint32_t)p, 0);
  frl_w16(FRL_gLinkType, 0x2211);
  frl_w32(FRL_gLinkStatus, (2u << 2) | (master ? 0x20u : 0u) | 0x40u | (master ? 0u : 1u));
  frl_w8(FRL_gReceivedRemoteLinkPlayers, 1);
  frl_w8(FRL_gWirelessCommType, 0);
  frl_w32(FRL_gLinkCallback, 0);
  frl_call(FRL_SaveLinkPlayers, 2, 0);
  frl_w32(FRL_gBattleTypeFlags, frl.duel ? 0x02u | 0x08u : FRL_BATTLE_TYPE); /* a duel: LINK | TRAINER, a single battle */
  if (!held) { /* from the field; a held battle start goes on into CB2_InitBattle itself, with its trainer's end */
    frl_w16(FRL_gTrainerBattleOpponent_A, 1);
    frl_call(FRL_CleanupOverworldWindowsAndTilemaps, 0, 0);
    /* savedCallback: a duel lost is no white-out, back to the field as it was */
    frl_w32(FRL_gMain + 8, (frl.duel ? FRL_CB2_ReturnToField : FRL_CB2_EndWildBattle) | 1u);
    frl_call(FRL_PlayBattleBGM, 0, 0);
    frl_call(FRL_SetMainCallback2, FRL_CB2_InitBattle | 1u, 0);
  }
  frl.active = true;
  frl.why = "";
  return 1;
}

/* The two AI players' blocks, when the game waits for all four and has the humans' two: by where it is. */
static void frl_virtual_slots(void) {
  uint8_t st[4];
  for (int p = 0; p < 4; p++)
    st[p] = frl_r8(FRL_gBlockReceivedStatus + (uint32_t)p);
  if (!st[0] || !st[1] || st[2] || st[3])
    return;
  uint32_t cb2 = frl_r32(FRL_gMain + 4) & ~1u;
  int state = frl_r8(FRL_gBattleCommunication + FRL_MULTIUSE_STATE);
  uint8_t blk[2][FRL_BLOCK];
  memset(blk, 0, sizeof blk);
  if (cb2 == FRL_CB2_PreInitMultiBattle && state == 1) {
    /* the party showcase: an AI player's three aren't shown (not the partner's) */
  } else if (cb2 == FRL_CB2_HandleStartMultiBattle && state == 2) {
    frl_get(FRL_gBlockRecvBuffer, blk[0], FRL_BLOCK); /* the host's header: the same version, the master stays 0 */
    memcpy(blk[1], blk[0], FRL_BLOCK);
  } else if ((state == 4 || state == 8) && !frl.aiHave) {
    return; /* the host's opponents not here yet */
  } else if (cb2 == FRL_CB2_HandleStartMultiBattle && state == 4) {
    memcpy(blk[0], frl.ai + 3 * FRL_MON, 2 * FRL_MON); /* link id 1: gEnemyParty + 3 */
    memcpy(blk[1], frl.ai, 2 * FRL_MON);               /* link id 3: gEnemyParty */
  } else if (cb2 == FRL_CB2_HandleStartMultiBattle && state == 8) {
    memcpy(blk[0], frl.ai + 5 * FRL_MON, FRL_MON);
    memcpy(blk[1], frl.ai + 2 * FRL_MON, FRL_MON);
  } else {
    return;
  }
  frl_put(FRL_gBlockRecvBuffer + 2 * FRL_BLOCK, blk[0], FRL_BLOCK);
  frl_put(FRL_gBlockRecvBuffer + 3 * FRL_BLOCK, blk[1], FRL_BLOCK);
  frl_w8(FRL_gBlockReceivedStatus + 2, 1);
  frl_w8(FRL_gBlockReceivedStatus + 3, 1);
}

static void frl_opt_in(uint32_t addr, uint32_t orig, uint32_t value);

/* A wild battle: the multi intro draws the right flank's trainers (PLAYER_RIGHT, OPPONENT_RIGHT); the wild foe on the right
 * gets its monster's sprite instead (`cmp r0, #3` -> `cmp r0, #255` at 0x080132E8). And no trainer's flag from the start:
 * CFRU reads it once as the battle sets up (gNewBS->isTrainerBattle, "the Trainer blocked the Ball!"), before the link's
 * own start puts it back (frl_tick takes it off again). */
#define FRL_WILD_INTRO 0x080132E8u
static bool frlWildPatch;
static bool frl_wild_in(void) {
  const uint8_t expect[2] = {0x03, 0x28}, value[2] = {0xFF, 0x28};
  if (pk_cheats_patch_overlaps(FRL_WILD_INTRO, 2) || !pk_cheats_patch(core, FRL_WILD_INTRO, expect, 2, FRL_WILD_INTRO, value, 2))
    return false;
  frl.wild = frlWildPatch = true;
  frl_w32(FRL_gBattleTypeFlags, frl_r32(FRL_gBattleTypeFlags) & ~0x08u);
  /* no AI players to name: the VS screen's names blank, the end's "Joueur a battu / a perdu contre AI et AI" empty */
  for (uint32_t p = 2; p < 4; p++)
    frl_w8(FRL_gLinkPlayers + p * FRL_LINK_PLAYER + 8, 0xFF);
  frl_opt_in(0x089BE14Cu, 0x087FAC29u, FRL_TEXT_EMPTY);
  frl_opt_in(0x089BE148u, 0x08E57108u, FRL_TEXT_EMPTY);
  /* CFRU's IsMultiBattle wants DOUBLE | TRAINER | MULTI (0x49): without TRAINER the party menu took the battle for a
   * plain double one - each side's party order (gBattleStruct->battlerPartyOrders) not the multi battle's, so a switch
   * copied one Pokemon over another, and the partner's three could be sent in. DOUBLE | MULTI (0x41) is enough here. */
  frl_opt_in(0x089FBFD4u, 0x4B082249u, 0x4B082241u); /* movs r2, #0x49 -> #0x41 */
  frl_opt_in(0x089FBFDCu, 0xD0052A49u, 0xD0052A41u); /* cmp r2, #0x49 -> #0x41 */
  /* the host's catch, on the partner's screen: "Données de X ajoutées au Pokédex de Louis." (gBattleStringsTable's
   * STRINGID_PKMNDATAADDEDTODEX); the partner's own catch never shows it there */
  if (!frl.master)
    frl_opt_in(0x083FE348u, 0x083FD82Bu, FRL_TEXT_DEX_HOST);
  /* a ball leaves the bag as it's thrown, not as it's chosen (coop_link_fr.s: BALL, BALLTHROW) */
  frl_w16(FRL_RAM + 0x10, 0);
  frl_opt_in(FRL_PLAYER_COMMANDS + 13 * 4, FRL_PLAYER_BALLTHROWANIM, FRL_ENTRY_BALLTHROW);
  return true;
}

/* Unbound's French text for the link's standby, never shown outside a link battle, has two stray letters before it
 * ("{PAUSE 16}OEAttente de liaison..."): while a joined battle runs they're a font reset (FC 07: nothing drawn). Only where
 * those bytes are, in PrintLinkStandbyMsg's string (its literal at 0x08030B8C). */
#define FRL_STANDBY_TEXT_LITERAL 0x08030B8Cu
static uint32_t frlTextPatch;
static void frl_text_in(void) {
  const uint8_t head[3] = {0xFC, 0x08, 0x10}, expect[2] = {0xC9, 0xBF}, value[2] = {0xFC, 0x07};
  uint32_t s = frl_r32(FRL_STANDBY_TEXT_LITERAL);
  if (frlTextPatch || s < 0x08000000u || s >= 0x0A000000u)
    return;
  for (uint32_t i = 0; i < 3; i++)
    if (frl_r8(s + i) != head[i])
      return;
  if (!pk_cheats_patch_overlaps(s + 3, 2) && pk_cheats_patch(core, s + 3, expect, 2, s + 3, value, 2))
    frlTextPatch = s + 3;
}

/* A trainer's battle, both games: the link battle's messages for its AI players ("Tu es défié par AI et AI !", "AI envoie
 * ...") point to the trainer battle's own ones (the trainer's class and name: gTrainerBattleOpponent_A, the partner's set to
 * the host's trainer) - CFRU's BufferStringBattle literals, each swapped only where it holds the link text. The partner's
 * link opponents draw the trainer's picture (coop_link_fr.s: TRAINERPIC), not a link player's. */
static const struct { uint32_t addr, link, trainer; } FRL_TRAINER_TEXTS[] = {
    {0x089BDDB8u, 0x08A4C49Bu, 0x08A4C4BDu}, /* the intro: "{20} et {21}" -> "{1C} {1D}" */
    {0x089BE124u, 0x083FD41Eu, 0x083FD3C7u}, /* both sent out: "{20} envoie {0A}! {21} envoie {0C}!" -> "{1C} {1D} envoie {06} et {08}!" */
    {0x089BE138u, 0x083FD44Eu, 0x083FD3E4u}, /* one sent out: "{22} envoie {00}!" -> "{1C} {1D} envoie {00} !" */
    {0x089BE098u, 0x083FD545u, 0x083FD522u}, /* one withdrawn: "{22} retire {00}!" -> "{1C} {1D} retire {00}!" */
    {0x089BE14Cu, 0x087FAC29u, 0x083FD1C7u}, /* won: "Joueur a battu {20} et {21}!" -> "Tu as battu {1C} {1D}!" */
};
static uint32_t frlOpt[8]; /* the optional patches in (each undone at the end) */
static int frlOptN;
static bool frlOppSaved;
static uint16_t frlOppKeep;
static void frl_opt_in(uint32_t addr, uint32_t orig, uint32_t value) {
  uint8_t e[4], v[4];
  put32(e, orig), put32(v, value);
  if (frlOptN < 8 && !pk_cheats_patch_overlaps(addr, 4) && pk_cheats_patch(core, addr, e, 4, addr, v, 4))
    frlOpt[frlOptN++] = addr;
}
#define FRL_TWO_OPPONENTS 0x200000u /* CFRU's BATTLE_TYPE_TWO_OPPONENTS */
#define FRL_TRAINERS 0x0823EAC8u /* gTrainers (Unbound's where FireRed's is: 0x28 bytes each, the name at +4) */
/* Two trainers (TRAINERBATTLE_TWO_OPPONENTS): the link texts that name both point to the two-opponent battle's own; the
 * ones for one side ("{22} envoie {00}") keep the link names, each AI player's own trainer. */
static const struct { uint32_t addr, link, trainer; } FRL_TWO_TRAINER_TEXTS[] = {
    {0x089BDDB8u, 0x08A4C49Bu, 0x08A4C30Cu}, /* the intro: "{1C} {1D} et {2E} {2F}" */
    {0x089BE124u, 0x083FD41Eu, 0x08A4C38Cu}, /* both sent out: "{1C} {1D} envoie {06} ! {2E} {2F} envoie {08} !" */
    {0x089BE14Cu, 0x087FAC29u, 0x08A4C458u}, /* won: "{1C} {1D} et {2E} {2F} ont été vaincus !" */
};
static uint16_t frlOppBKeep, frlVarBKeep;
#define FRL_VAR_SECOND_OPPONENT 0x50BEu /* Unbound's (BufferStringBattle's {2E} {2F}: the second trainer's class, name) */
static void frl_trainer_name(int trainer, uint32_t player) { /* a link name: the trainer's first 7 letters */
  uint8_t name[8];
  memset(name, 0xFF, sizeof name);
  for (uint32_t i = 0; i < 7; i++)
    if ((name[i] = frl_r8(FRL_TRAINERS + (uint32_t)trainer * 0x28u + 4 + i)) == 0xFF)
      break;
  name[7] = 0xFF;
  if (name[0] != 0xFF)
    frl_put(FRL_gLinkPlayers + player * FRL_LINK_PLAYER + 8, name, 8);
}
static void frl_trainer_in(int trainer, int trainerB) {
  if (trainer <= 0 || trainer >= 0x1000)
    return;
  bool two = trainerB > 0 && trainerB < 0x1000;
  frl.trainerA = trainer, frl.trainerB = two ? trainerB : 0;
  /* the AI players' link names (the VS screen, the texts for one side) */
  frl_trainer_name(trainer, 2);
  frl_trainer_name(two ? trainerB : trainer, 3);
  if (!frl.master) {
    frlOppKeep = (uint16_t)(frl_r8(FRL_gTrainerBattleOpponent_A) | frl_r8(FRL_gTrainerBattleOpponent_A + 1) << 8);
    frlOppBKeep = (uint16_t)(frl_r8(FRL_TRAINER_B) | frl_r8(FRL_TRAINER_B + 1) << 8);
    frlOppSaved = true;
    frl_w16(FRL_gTrainerBattleOpponent_A, (uint16_t)trainer);
    frl_w16(FRL_TRAINER_B, (uint16_t)(two ? trainerB : 0));
    frlVarBKeep = (uint16_t)frl_call(FRL_VarGet, FRL_VAR_SECOND_OPPONENT, 0);
    if (two)
      frl_call(FRL_VarSet, FRL_VAR_SECOND_OPPONENT, (uint32_t)trainerB);
    frl_opt_in(FRL_LINKOPP_COMMANDS + 7 * 4, FRL_LINKOPP_DRAWTRAINERPIC, FRL_ENTRY_TRAINERPIC);
  } else {
    frl_opt_in(FRL_OPP_COMMANDS + 7 * 4, FRL_OPP_DRAWTRAINERPIC, FRL_ENTRY_TRAINERPIC_HOST);
  }
  /* the pictures (coop_link_fr.s: link_trainer_one): one trainer once, centred; two trainers each its own */
  frl_w8(FRL_RAM + 0x0C, two ? 2 : 1);
  frl_opt_in(0x089BE148u, 0x08E57108u, two ? FRL_TEXT_LOST_TWO : FRL_TEXT_LOST_ONE); /* lost: "Joueur a perdu contre..." */
  if (two)
    for (size_t i = 0; i < sizeof FRL_TWO_TRAINER_TEXTS / sizeof FRL_TWO_TRAINER_TEXTS[0]; i++)
      frl_opt_in(FRL_TWO_TRAINER_TEXTS[i].addr, FRL_TWO_TRAINER_TEXTS[i].link, FRL_TWO_TRAINER_TEXTS[i].trainer);
  else
    for (size_t i = 0; i < sizeof FRL_TRAINER_TEXTS / sizeof FRL_TRAINER_TEXTS[0]; i++)
      frl_opt_in(FRL_TRAINER_TEXTS[i].addr, FRL_TRAINER_TEXTS[i].link, FRL_TRAINER_TEXTS[i].trainer);
}

static void frl_finish(void) {
  frl_patches_out();
  /* the host's trainer battle ends as its own: the battle type it started with (the game's after-battle script reads it:
   * CFRU's SetTrainerFlags marks the second trainer beaten only in a TWO_OPPONENTS battle) */
  if (frl.master && frl.hostFlags)
    frl_w32(FRL_gBattleTypeFlags, frl.hostFlags), frl.hostFlags = 0;
  while (frlOptN)
    pk_cheats_unpatch_range(core, frlOpt[--frlOptN], 4);
  if (frlOppSaved)
    frl_w16(FRL_gTrainerBattleOpponent_A, frlOppKeep), frl_w16(FRL_TRAINER_B, frlOppBKeep),
        frl_call(FRL_VarSet, FRL_VAR_SECOND_OPPONENT, frlVarBKeep), frlOppSaved = false;
  if (frlWildPatch)
    pk_cheats_unpatch_range(core, FRL_WILD_INTRO, 2), frlWildPatch = false;
  if (frlTextPatch)
    pk_cheats_unpatch_range(core, frlTextPatch, 2), frlTextPatch = 0;
  frl_w8(FRL_RAM, 0);
  frl_w8(FRL_gReceivedRemoteLinkPlayers, 0);
  frl_w32(FRL_gLinkStatus, 0);
  /* the party as it was, with this player's three as the battle left them (HP, status, PP): the host's are the battle
   * party's first three, the partner's its last three (link id 2). A duel leaves nothing: the party as it was. */
  if (!frl.duel)
    frl_get(FRL_gPlayerParty + (frl.master ? 0u : 3u) * FRL_MON, frl.backup, 3 * FRL_MON);
  frl_put(FRL_gPlayerParty, frl.backup, sizeof frl.backup);
  frl_w8(FRL_gPlayerPartyCount, frl.partyCount);
  frl.active = false;
}

/* The active task running [fn] (gTasks' sixteen), or -1. */
static int frl_task(uint32_t fn) {
  for (uint32_t t = 0; t < 16; t++) {
    uint32_t task = FRL_gTasks + t * 0x28u;
    if (frl_r8(task + 4) && (frl_r32(task) & ~1u) == (fn & ~1u))
      return (int)t;
  }
  return -1;
}

/* After every frame. */
static void frl_tick(void) {
  if (!frl.active)
    return;
  frl.frames++;
  if (frl_r8(FRL_RAM + 2)) { /* the game's last block: the app's now */
    int size = frl_r8(FRL_RAM + 4) | frl_r8(FRL_RAM + 5) << 8;
    if (frl.outCount < FRL_Q && size > 0 && size <= FRL_BLOCK) {
      int at = (frl.outHead + frl.outCount) % FRL_Q;
      frl_get(FRL_gBlockRecvBuffer + (frl.master ? 0u : 1u) * FRL_BLOCK, frl.out[at], (uint32_t)size);
      frl.outLen[at] = size;
      frl.outCount++;
      frl_w8(FRL_RAM + 2, 0);
    }
  }
  /* the other's blocks, one at a time into its slot once the game read the last */
  uint32_t other = FRL_gBlockReceivedStatus + (frl.master ? 1u : 0u);
  if (frl.inCount && !frl_r8(other)) {
    frl_put(FRL_gBlockRecvBuffer + (frl.master ? 1u : 0u) * FRL_BLOCK, frl.in[frl.inHead], (uint32_t)frl.inLen[frl.inHead]);
    frl_w8(other, 1);
    frl.inHead = (frl.inHead + 1) % FRL_Q;
    frl.inCount--;
  }
  frl_virtual_slots();
  /* a wild battle: FireRed's link start always makes it a trainer battle (LinkBattleComputeBattleTypeFlags, at the
   * headers' exchange); the flag goes again before anything reads it (the intro, the controllers) */
  if (frl.wild && (frl_r32(FRL_gMain + 4) & ~1u) == FRL_CB2_HandleStartMultiBattle && frl_r8(FRL_gBattleCommunication) >= 3 &&
      (frl_r32(FRL_gBattleTypeFlags) & 0x08u))
    frl_w32(FRL_gBattleTypeFlags, frl_r32(FRL_gBattleTypeFlags) & ~0x08u);
  /* the AI side's controllers on the host, once the game set the link ones (state 12: before any controller runs) */
  if (!frl.ctrlSet && (frl_r32(FRL_gMain + 4) & ~1u) == FRL_CB2_HandleStartMultiBattle &&
      frl_r8(FRL_gBattleCommunication + FRL_MULTIUSE_STATE) == 12) {
    frl.ctrlSet = true;
    /* FireRed's link multi puts link id 1 (battler 1) on the right and id 3 (battler 3) on the left; CFRU takes a battler
     * for its position (battler 1 the left foe, the first three of gEnemyParty): the positions made the battlers' own */
    for (uint32_t b = 0; b < 4; b++)
      frl_w8(FRL_gBattlerPositions + b, (uint8_t)b);
    frl_w16(FRL_gBattlerPartyIndexes + 2, 0);
    frl_w16(FRL_gBattlerPartyIndexes + 6, 3);
    if (frl.master) {
      frl_w32(FRL_gBattlerControllerFuncs + 4, FRL_SetControllerToOpponent | 1u);
      frl_w32(FRL_gBattlerControllerFuncs + 12, FRL_SetControllerToOpponent | 1u);
    }
  }
  /* the host's catch of a Pokemon its Pokedex didn't have: the Pokedex's page (displaydexinfo) resets every task, the
   * link's two with them - back at once (the link is idle meanwhile: the page waits for the messages' end), the sender at
   * work straight away (data[11] 3: past its 100 frames' wait) */
  if (frl.master && frl.ctrlSet && (frl_r32(FRL_gMain + 4) & ~1u) == FRL_BattleMainCB2 &&
      frl_r8(frl_r32(FRL_gBattlescriptCurrInstr)) == 0xF2 && frl_task(FRL_Task_HandleSendLinkBuffersData) < 0) {
    frl_call(FRL_CreateTasksForSendRecvLinkBuffers, 0, 0);
    int t = frl_task(FRL_Task_HandleSendLinkBuffersData);
    if (t >= 0)
      frl_w16(FRL_gTasks + (uint32_t)t * 0x28u + 8 + 11 * 2, 3);
  }
  /* the host's battle levels up the partner's Pokemon too (its copy): no evolution of those here (the battle party's last
   * three are this game's own other Pokemon once the party is back) */
  if (frl.master)
    frl_w8(FRL_gLeveledUpInBattle, (uint8_t)(frl_r8(FRL_gLeveledUpInBattle) & ~0x38u));
  if (frl_r8(FRL_RAM + 3) && (frl_r32(FRL_gMain + 4) & ~1u) != FRL_BattleMainCB2) {
    if (frl.master && !frl.duel) {
      frl_get(FRL_gPlayerParty + 3 * FRL_MON, frl.final, sizeof frl.final);
      frl.finalSent = 0;
#ifdef PD_COOP_TEST
      if (getenv("PD_FRL_LOG"))
        for (int i = 0; i < 6; i++) {
          uint8_t m[FRL_MON];
          frl_get(FRL_gPlayerParty + (uint32_t)i * FRL_MON, m, FRL_MON);
          fprintf(stderr, "frl end: battle party %d: %d exp %u lv %d\n", i, m[0x20] | m[0x21] << 8, m[0x24] | m[0x25] << 8 | m[0x26] << 16, m[0x54]);
        }
#endif
    }
    frl.endWait = 0;
    frl.ended = true;
    frl.outcome = frl_r8(FRL_gBattleOutcome) & 0x7F;
    frl_finish();
  }
}

static int frl_take(uint8_t *out, int cap) {
  if (!frl.outCount)
    return 0;
  int n = frl.outLen[frl.outHead];
  if (n > cap)
    return -1;
  memcpy(out, frl.out[frl.outHead], (size_t)n);
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_LOG"))
    fprintf(stderr, "frl%d> t%d b%d d%02X sz%d\n", frl.master ? 0 : 1, out[0], out[1], n > 8 ? out[8] : 0, out[4] | out[5] << 8);
#endif
  frl.outHead = (frl.outHead + 1) % FRL_Q;
  frl.outCount--;
  return n;
}

static int frl_give(const uint8_t *p, int n) {
  if (!frl.active || n < 1 || n > FRL_BLOCK || frl.inCount >= FRL_Q)
    return 0;
  int at = (frl.inHead + frl.inCount) % FRL_Q;
  memset(frl.in[at], 0, FRL_BLOCK);
  memcpy(frl.in[at], p, (size_t)n);
  frl.inLen[at] = n;
  frl.inCount++;
  return 1;
}

/* ---- the coop_api for Unbound (pd_coop_battle.inc's offer / join flow; the trades stay pd_coop_frlg.inc's) ---- */

#define FRL_BUILD_PARTY 0x089C7EBCu      /* CFRU's BuildTrainerPartySetup (CB2_InitBattleInternal's hook at 0x0800FF7C) */
#define FRL_BUILD_PARTY_HEAD 0xF8C6F025u /* the hook's `bl BuildTrainerPartySetup` at 0x089A2D2C, checked (this release's) */
#define FRL_Task_BattleStart 0x0807F620u

static int ub_task_battle_start(void) { return frl_task(FRL_Task_BattleStart); }

static int ub_install(struct mCore *c) { (void)c; return frl_install(); }
static const char *ub_refused(void) { return frl.why ? frl.why : ""; }
static int ub_link_install(struct mCore *c, pk_coop_call_fn f) { (void)c, (void)f; return frl_install(); }

/* A trainer battle on its way (its transition running, Task_BattleStart): held while the partner is asked. */
static int ub_host_hold(struct mCore *c) {
  (void)c;
  if (frl.active || !frlgCfru)
    return 0;
  uint32_t flags = frl_r32(FRL_gBattleTypeFlags);
  /* a trainer's battle, two trainers' (TWO_OPPONENTS, both set), a plain wild one (no legendary, scripted...), or Unbound's own double wild
   * one (its two wild Pokemon already rolled) */
  if (flags == 0x01u && !(frl_r8(FRL_gEnemyParty + FRL_MON + 0x20) | frl_r8(FRL_gEnemyParty + FRL_MON + 0x21)))
    return 0;
  if (flags == (FRL_TWO_OPPONENTS | 0x09u) && !(frl_r8(FRL_TRAINER_B) | frl_r8(FRL_TRAINER_B + 1)))
    return 0;
  return ub_task_battle_start() >= 0 &&
                 (flags == 0x08u || flags == (FRL_TWO_OPPONENTS | 0x09u) || flags == 0 || flags == 0x01u)
             ? 1
             : 0;
}
static int ub_join_kind(struct mCore *c) {
  if (!ub_host_hold(c))
    return 0;
  uint32_t flags = frl_r32(FRL_gBattleTypeFlags);
  return flags & FRL_TWO_OPPONENTS ? 2 : flags & 0x08u ? 3 : 1; /* two trainers; SINGLE: one, shared out; WILD */
}
static void ub_join_trainers(struct mCore *c, int *t) {
  (void)c;
  uint32_t flags = frl_r32(FRL_gBattleTypeFlags);
  t[0] = flags & 0x08u ? frl_r8(FRL_gTrainerBattleOpponent_A) | frl_r8(FRL_gTrainerBattleOpponent_A + 1) << 8 : 0;
  t[1] = flags & FRL_TWO_OPPONENTS ? frl_r8(FRL_TRAINER_B) | frl_r8(FRL_TRAINER_B + 1) << 8 : 0;
}

/* The host: the held trainer battle's opponents built (CFRU's own party setup, as the battle would), shared out between the
 * two AI players, then the link battle in its place (the battle start goes on into it, with the trainer's own end). */
#define FRL_CreateWildMon 0x080829FCu /* CFRU's CreateWildMon(species, level, header index, purge party), at FireRed's GenerateWildMon */

/* The host's wild battle: the monster the game rolled on the left, a second of its kind and level (its own nature, IVs)
 * on the right. */
/* The second wild Pokemon, rolled as the game rolls the first: the encounter table the first one is in (CFRU's
 * LoadProperMonsData(type): land, water, fishing, rock smash; the one the player stands on first), a slot by the game's
 * own odds for it (ChooseWildMonIndex_*; fishing: the rod of the first one's slot) and a level in that slot's range. A
 * first level outside its slots' ranges (level scaling, a flute) is taken as it is. False: a twin of the first. */
#define FRL_FLAG_DOUBLE_WILD_BATTLE 0x9F9u /* Unbound's FLAG_DOUBLE_WILD_BATTLE (StandardWildEncounter's FlagGet) */
#define FRL_LOAD_MONS_DATA 0x08A155B0u
#define FRL_LOAD_MONS_DATA_HEAD 0x68134A2Bu
static bool ub_wild_second(int species, int level, int *outSpecies, int *outLevel, int *outIndex) {
  if (frl_r32(FRL_LOAD_MONS_DATA) != FRL_LOAD_MONS_DATA_HEAD)
    return false;
  static const int onLand[4] = {0, 3, 2, 1}, onWater[4] = {1, 2, 0, 3}, counts[4] = {12, 5, 10, 5};
  const int *order = (frl_r8(FRL_gPlayerAvatar) & 0x08u) ? onWater : onLand; /* PLAYER_AVATAR_FLAG_SURFING */
  for (int k = 0; k < 4; k++) {
    int type = order[k], count = counts[type], slot = -1;
    uint32_t info = frl_call(FRL_LOAD_MONS_DATA, (uint32_t)type, 0), mons;
    if (info < 0x08000000u || info >= 0x0A000000u || (mons = frl_r32(info + 4)) < 0x08000000u || mons >= 0x0A000000u)
      continue;
    bool inRange = false;
    for (int i = 0; i < count; i++) {
      uint32_t e = mons + (uint32_t)i * 4u;
      if ((frl_r8(e + 2) | frl_r8(e + 3) << 8) != species)
        continue;
      int lo = frl_r8(e), hi = frl_r8(e + 1);
      if (slot < 0)
        slot = i;
      if (level >= (lo < hi ? lo : hi) && level <= (lo < hi ? hi : lo))
        inRange = true;
    }
    if (slot < 0)
      continue;
    uint32_t pick = type == 0   ? frl_call(FRL_ChooseWildMonIndex_Land | 1u, 0, 0)
                    : type == 2 ? frl_call(FRL_ChooseWildMonIndex_Fishing | 1u, slot < 2 ? 0u : slot < 5 ? 1u : 2u, 0)
                                : frl_call(FRL_ChooseWildMonIndex_WaterRock | 1u, 0, 0);
    pick &= 0xFFu;
    if ((int)pick >= count)
      return false;
    uint32_t e = mons + pick * 4u;
    int sp = frl_r8(e + 2) | frl_r8(e + 3) << 8, lo = frl_r8(e), hi = frl_r8(e + 1);
    if (!sp)
      return false;
    if (lo > hi) {
      int t = lo;
      lo = hi, hi = t;
    }
    *outSpecies = sp;
    *outLevel = inRange && lo >= 1 && hi <= 100 ? lo + (int)((frl_call(FRL_Random | 1u, 0, 0) & 0xFFFFu) % (uint32_t)(hi - lo + 1))
                                                : level;
    *outIndex = (int)pick;
    return true;
  }
  return false;
}

static int ub_host_go_wild(const struct pk_coop_link_setup *s) {
  static uint8_t ai[6 * FRL_MON];
  memset(ai, 0, sizeof ai);
  frl_get(FRL_gEnemyParty, ai, FRL_MON);
  int species = ai[0x20] | ai[0x21] << 8, level = ai[0x54];
  if (!species || level < 1 || level > 100) {
    frl.why = "no wild monster";
    return 0;
  }
  int species2 = species, level2 = level, index2 = 0;
  if (frl_r32(FRL_gBattleTypeFlags) & 0x01u) { /* Unbound's own double wild battle: its second one, its flag cleared */
    frl_get(FRL_gEnemyParty + FRL_MON, ai + 3 * FRL_MON, FRL_MON);
    species2 = ai[3 * FRL_MON + 0x20] | ai[3 * FRL_MON + 0x21] << 8;
    frl_call(FRL_FlagClear, FRL_FLAG_DOUBLE_WILD_BATTLE, 0);
  } else {
    if (!ub_wild_second(species, level, &species2, &level2, &index2))
      species2 = species, level2 = level, index2 = 0;
    frl_call4(FRL_CreateWildMon, (uint32_t)species2, (uint32_t)level2, (uint32_t)index2, 0); /* not purged: gEnemyParty[1] */
    frl_get(FRL_gEnemyParty + FRL_MON, ai + 3 * FRL_MON, FRL_MON);
  }
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_LOG"))
    fprintf(stderr, "frl wild: %d L%d + %d L%d (slot %d)\n", species, level, species2, level2, index2);
#endif
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_RIGHT1HP")) /* the test: the right foe goes at the first hit */
    ai[3 * FRL_MON + 0x56] = 1, ai[3 * FRL_MON + 0x57] = 0;
#endif
  if ((ai[3 * FRL_MON + 0x20] | ai[3 * FRL_MON + 0x21] << 8) != species2) {
    frl.why = "second wild monster";
    return 0;
  }
  if (!frl_begin(true, s->partnerName, s->partnerGender, s->partnerOtId, ai, true))
    return 0;
  if (!frl_wild_in()) {
    frl.why = "wild intro";
    frl_finish();
    return 0;
  }
  return 1;
}

/* A duel (the A menu's DUEL, kind 5): both games start a link single battle from the free field, each with its whole
 * party; the party comes back as it was (no EXP, no item, no white-out). */
#define UB_DUEL 5
static int ub_duel_go(bool master, const struct pk_coop_link_setup *s) {
  frl.duel = true;
  if (!frl_begin(master, s->partnerName, s->partnerGender, s->partnerOtId, NULL, false)) {
    frl.duel = false;
    return 0;
  }
  frl.wild = false;
  /* the end: "Tu as battu Louis !" / "Tu as perdu contre Louis…", not "Joueur a battu / a perdu contre" */
  frl_opt_in(0x089BE114u, 0x083FCCE4u, FRL_TEXT_DUEL_WON);
  frl_opt_in(0x089BE118u, 0x08167844u, FRL_TEXT_DUEL_LOST);
  return 1;
}
static const char *ub_duel_why(struct mCore *c) {
  if (!frlgCfru)
    return "NOT IN THIS VERSION";
  if (!frlg_free_field(c))
    return "NOT NOW";
  return NULL;
}

static int ub_host_go(struct mCore *c, const struct pk_coop_link_setup *s) {
  (void)c;
  if (s->kind == UB_DUEL)
    return ub_duel_go(true, s);
  frl.duel = false;
  if (!(frl_r32(FRL_gBattleTypeFlags) & 0x08u))
    return ub_host_go_wild(s);
  if (frl_r32(0x089A2D2Cu) != FRL_BUILD_PARTY_HEAD) {
    frl.why = "party setup";
    return 0;
  }
  for (uint32_t b = 0; b < 6 * FRL_MON; b++)
    frl_w8(FRL_gEnemyParty + b, 0);
  frl_call(FRL_BUILD_PARTY, 0, 0);
  static uint8_t built[6 * FRL_MON], ai[6 * FRL_MON];
  frl_get(FRL_gEnemyParty, built, sizeof built);
  int n = 0;
  while (n < 6 && (built[n * FRL_MON + 0x20] | built[n * FRL_MON + 0x21]))
    n++;
  if (!n) {
    frl.why = "no party";
    return 0;
  }
  memset(ai, 0, sizeof ai);
  if (n > 3 || (frl_r32(FRL_gBattleTypeFlags) & FRL_TWO_OPPONENTS)) {
    memcpy(ai, built, sizeof ai); /* six, or two trainers' three each: as built */
  } else {                        /* one trainer's three or fewer: in turn to the left foe and the right one */
    int l = 0, r = 0;
    for (int i = 0; i < n; i++)
      memcpy(ai + ((i & 1) ? 3 + r++ : l++) * FRL_MON, built + i * FRL_MON, FRL_MON);
  }
#ifdef PD_COOP_TEST
  for (int i = 0; i < 6 && getenv("PD_FRL_WEAK"); i++) /* the test: foes the players' first move hits, gone at the first hit */
    if (ai[i * FRL_MON + 0x20] | ai[i * FRL_MON + 0x21]) {
      frl_get(FRL_gPlayerParty, ai + i * FRL_MON, FRL_MON);
      ai[i * FRL_MON + 0x56] = 1, ai[i * FRL_MON + 0x57] = 0;
    }
#endif
  uint32_t flags = frl_r32(FRL_gBattleTypeFlags);
  int trainerB = (flags & FRL_TWO_OPPONENTS) ? frl_r8(FRL_TRAINER_B) | frl_r8(FRL_TRAINER_B + 1) << 8 : 0;
  if (!frl_begin(true, s->partnerName, s->partnerGender, s->partnerOtId, ai, true))
    return 0;
  frl.hostFlags = flags;
  frl.wild = false;
  frl_trainer_in(frl_r8(FRL_gTrainerBattleOpponent_A) | frl_r8(FRL_gTrainerBattleOpponent_A + 1) << 8, trainerB);
  return 1;
}

static int ub_partner_go(struct mCore *c, const struct pk_coop_link_setup *s) {
  (void)c;
  if (s->kind == UB_DUEL)
    return ub_duel_go(false, s);
  frl.duel = false;
  if (!frl_begin(false, s->partnerName, s->partnerGender, s->partnerOtId, NULL, false))
    return 0;
  frl.wild = false;
  if (s->kind == PK_COOP_LINK_WILD && !frl_wild_in()) {
    frl.why = "wild intro";
    frl_finish();
    return 0;
  }
  if (s->kind != PK_COOP_LINK_WILD)
    frl_trainer_in(s->trainerA, s->kind == 2 ? s->trainerB : 0);
  return 1;
}

/* The wire: [kind][seq][u16 size][bytes]; kind 1 a game's block, 2 the host's opponents (u8 part, 200 bytes). */
static int ub_take(struct mCore *c, uint8_t *out, int cap) {
  (void)c;
  if (cap < 4 + FRL_BLOCK)
    return 0;
  int n;
  if (frl.master && frl.ended && !frl.active && frl.finalSent < 2) { /* the end: the partner's three as the battle left them */
    int part = frl.finalSent++;
    out[4] = (uint8_t)part;
    n = part ? FRL_MON : 2 * FRL_MON;
    memcpy(out + 5, frl.final + part * 2 * FRL_MON, (size_t)n);
    n += 1;
    out[0] = 3;
    out[1] = frl.seqOut++;
    put16(out + 2, n);
    return 4 + n;
  }
  if (!frl.active)
    return 0;
  if (frl.aiSent < 3) {
    out[4] = (uint8_t)frl.aiSent;
    memcpy(out + 5, frl.ai + frl.aiSent * 2 * FRL_MON, 2 * FRL_MON);
    n = 1 + 2 * FRL_MON;
    out[0] = 2;
    frl.aiSent++;
  } else {
    n = frl_take(out + 4, cap - 4);
    if (n <= 0)
      return 0;
    out[0] = 1;
  }
  out[1] = frl.seqOut++;
  put16(out + 2, n);
  return 4 + n;
}

static int ub_give(struct mCore *c, const uint8_t *p, int n) {
  (void)c;
  if (n < 4 || get16(p + 2) != n - 4)
    return 1; /* malformed: dropped */
  if (p[0] == 3) {
    if (!frl.master && (n - 4 == 1 + 2 * FRL_MON || n - 4 == 1 + FRL_MON) && p[4] < 2) {
      memcpy(frl.final + p[4] * 2 * FRL_MON, p + 5, (size_t)(n - 5));
      frl.finalGot |= 1 << p[4];
    }
    return 1;
  }
  if (p[0] == 2) {
    if (n - 4 == 1 + 2 * FRL_MON && p[4] < 3) {
      memcpy(frl.ai + p[4] * 2 * FRL_MON, p + 5, 2 * FRL_MON);
      if (p[4] == 2)
        frl.aiHave = true;
    }
    return 1;
  }
  return frl_give(p + 4, n - 4);
}

static int ub_state(struct mCore *c) {
  (void)c;
  if (frl.ended)
    return PK_COOP_LINK_ENDED;
  if (!frl.active)
    return PK_COOP_LINK_IDLE;
  return frl_r8(FRL_gMain + 0x439) & 2 ? PK_COOP_LINK_BATTLE : PK_COOP_LINK_SETUP;
}
static void ub_tick(struct mCore *c) { (void)c; } /* frl_tick runs after every frame (cb_after_frame) */
static int ub_bad_blocks(uint8_t *p, int n) { (void)p, (void)n; return 0; }
static void ub_leave(struct mCore *c, int blackout) {
  (void)c, (void)blackout;
  if (frl.active)
    frl_finish();
}
/* The result once back on the field: [0] 1, [1] the outcome, the rest 0 (the host's trainer flag and prize are its own
 * script's: CB2_EndTrainerBattle). */
/* The partner: of each of its three, the copy that gained the more EXP - the host's for one that stayed in the party (the
 * host's battle gives it EXP Share's share), its own for the one on the field (its own controller adds the EXP its bar
 * shows) - once both parts came (or never, a minute on: its own copies stay). The same monster only (personality, OT id). */
static void ub_apply_final(void) {
  for (uint32_t i = 0; i < 3; i++) {
    const uint8_t *m = frl.final + i * FRL_MON;
    uint8_t own[FRL_MON];
    frl_get(FRL_gPlayerParty + i * FRL_MON, own, FRL_MON);
    if (!(m[0x20] | m[0x21]) || memcmp(own, m, 8))
      continue;
    if (get32(m + 0x24) > get32(own + 0x24))
      frl_put(FRL_gPlayerParty + i * FRL_MON, m, FRL_MON);
  }
}

/* The partner's own Pokemon that levelled up in the host's battle grow in its own game once back on the field, as the
 * battle and its end would have done (only the host runs the battle's script): the moves of each level gained (a free
 * slot: learned; four moves: the game's question, the move deleter's screen to pick one to forget), then the evolutions
 * (EVO_MODE_NORMAL, the game's own scene, which can be stopped with B and teaches the new form's move). One step at a
 * time, each a script or a scene of the game's: ub_grow_step again once the field is free. */
static struct {
  int n, at, lv;
  bool first, asking, evolving;
  uint8_t slot[3], from[3], to[3];
  uint16_t move;
} ug;
static void ub_grow_queue(void) {
  memset(&ug, 0, sizeof ug);
  for (uint32_t i = 0; i < 3; i++) {
    uint8_t m[8];
    frl_get(FRL_gPlayerParty + i * FRL_MON, m, 8);
    int lv = frl_r8(FRL_gPlayerParty + i * FRL_MON + 0x54);
    if (memcmp(m, frl.before[i], 4) || !(frl.before[i][0] | frl.before[i][1] | frl.before[i][2] | frl.before[i][3]) ||
        lv <= frl.before[i][4] || lv > 100)
      continue;
    ug.slot[ug.n] = (uint8_t)i, ug.from[ug.n] = frl.before[i][4], ug.to[ug.n] = (uint8_t)lv, ug.n++;
  }
  ug.lv = ug.n ? ug.from[0] + 1 : 0, ug.first = true;
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_LOG"))
    for (int i = 0; i < 3; i++)
      fprintf(stderr, "frl grow: slot %d before L%d now L%d, queued %d\n", i, frl.before[i][4],
              frl_r8(FRL_gPlayerParty + (uint32_t)i * FRL_MON + 0x54), ug.n);
#endif
}
static void ub_grow_script(uint32_t script, int slot, uint16_t move, uint16_t old) {
  frl_w16(FRL_gSpecialVar_0x8004, (uint16_t)slot);
  frl_w16(FRL_gSpecialVar_0x8004 + 4, move); /* VAR_0x8006 */
  frl_w16(FRL_gSpecialVar_0x8004 + 6, old);  /* VAR_0x8007 */
  frl_call(FRL_ScriptContext_SetupScript, script, 0);
}
/* 1: a step out (or waiting for the field), 0: nothing (left) to do. */
static uint32_t ugPrize, ugLoss;
static bool ugLossTrainer;
static int ugFree; /* frames on the free field in a row: a second (after a white-out the game's own heal script starts) */
static bool ub_grow_free(struct mCore *c) {
  ugFree = frlg_free_field(c) ? ugFree + 1 : 0;
  return ugFree >= 60;
}
static int ub_grow_step(struct mCore *c) {
  if (ugLoss && frlgCfru) { /* the money a loss took (a trainer's: paid to the winner; a wild one's: lost in a panic) */
    if (!ub_grow_free(c))
      return 1;
    frl_call4(FRL_ConvertIntToDecimalStringN, FRL_gStringVar1, ugLoss, 0, 7);
    frl_call(FRL_ScriptContext_SetupScript, ugLossTrainer ? FRL_SCRIPT_PAID : FRL_SCRIPT_PANIC, 0);
    ugLoss = 0, ugFree = 0;
    return 1;
  }
  if (ugPrize && frlgCfru) { /* first the prize (a trainer battle won) */
    if (!ub_grow_free(c))
      return 1;
    uint32_t sb1 = frl_r32(FRL_gSaveBlock1Ptr);
    frl_call(FRL_AddMoney, sb1 + 0x290u, ugPrize); /* SaveBlock1's money (kept encrypted: AddMoney's own) */
    frl_call4(FRL_ConvertIntToDecimalStringN, FRL_gStringVar1, ugPrize, 0, 7); /* STR_CONV_MODE_LEFT_ALIGN */
    frl_call(FRL_ScriptContext_SetupScript, FRL_SCRIPT_PRIZE, 0);
    ugPrize = 0, ugFree = 0;
    return 1;
  }
  if (!ug.n || !frlgCfru)
    return 0;
#ifdef PD_COOP_TEST
  static int logged;
  if (getenv("PD_FRL_LOG") && logged++ % 300 == 0)
    fprintf(stderr, "frl grow step: free %d at %d lv %d asking %d evolving %d\n", frlg_free_field(c), ug.at, ug.lv, ug.asking, ug.evolving);
#endif
  if (!ub_grow_free(c))
    return 1;
  if (ug.asking) { /* the answer: VAR_0x8005 the slot of the move to forget (4: not learned) */
    ug.asking = false;
    int k = frl_r8(FRL_gSpecialVar_0x8005);
#ifdef PD_COOP_TEST
    if (getenv("PD_FRL_LOG"))
      fprintf(stderr, "frl grow: forget slot %d (move %d)\n", k, ug.move);
#endif
    uint32_t mon = FRL_gPlayerParty + ug.slot[ug.at] * FRL_MON;
    if (k < 4) {
      uint16_t old = (uint16_t)(frl_r8(mon + 0x2C + (uint32_t)k * 2) | frl_r8(mon + 0x2D + (uint32_t)k * 2) << 8);
      frl_call4(FRL_SetMonMoveSlot, mon, ug.move, (uint32_t)k, 0);
      ub_grow_script(FRL_SCRIPT_GROW_FORGOT, ug.slot[ug.at], ug.move, old);
      return 1;
    }
  }
  while (!ug.evolving && ug.at < ug.n) { /* the moves, level by level */
    uint32_t mon = FRL_gPlayerParty + ug.slot[ug.at] * FRL_MON;
    if (ug.lv > ug.to[ug.at]) {
      if (++ug.at < ug.n)
        ug.lv = ug.from[ug.at] + 1, ug.first = true;
      continue;
    }
    uint8_t keep = frl_r8(mon + 0x54);
    frl_w8(mon + 0x54, (uint8_t)ug.lv); /* MonTryLearningNewMove: the moves of the mon's level */
    uint32_t r = frl_call(FRL_MonTryLearningNewMove, mon, ug.first) & 0xFFFFu;
    frl_w8(mon + 0x54, keep);
    ug.first = false;
    if (!r) {
      ug.lv++, ug.first = true;
      continue;
    }
    if (r == 0xFFFEu) /* MON_ALREADY_KNOWS_MOVE */
      continue;
    if (r == 0xFFFFu) { /* MON_HAS_MAX_MOVES */
      ug.move = (uint16_t)(frl_r8(FRL_gMoveToLearn) | frl_r8(FRL_gMoveToLearn + 1) << 8);
      ug.asking = true;
      ub_grow_script(FRL_SCRIPT_GROW_ASK, ug.slot[ug.at], ug.move, 0);
      return 1;
    }
    ub_grow_script(FRL_SCRIPT_GROW_LEARNED, ug.slot[ug.at], (uint16_t)r, 0);
    return 1;
  }
  if (!ug.evolving)
    ug.evolving = true, ug.at = 0;
  while (ug.at < ug.n) { /* then the evolutions */
    int slot = ug.slot[ug.at++];
    uint32_t mon = FRL_gPlayerParty + (uint32_t)slot * FRL_MON;
    uint32_t target = frl_call4(FRL_GetEvolutionTargetSpecies, mon, 0, 0, 0) & 0xFFFFu; /* EVO_MODE_NORMAL */
    if (!target)
      continue;
    frl_w32(FRL_gCB2_AfterEvolution, FRL_CB2_ReturnToField | 1u);
    frl_call4(FRL_BeginEvolutionScene, mon, target, 1, (uint32_t)slot);
    return 1;
  }
  ug.n = 0;
  return 0;
}

/* A joined trainer battle won: each player gets the trainer's prize in its own game (the link battle's end pays none), as
 * CFRU reckons it (MultiMoneyCalc): the class's rate (gTrainerMoneyTable, its pointer at 0x080259CC) x 4 x the level of
 * the trainer's last Pokemon; two trainers, each one's. Paid and told once back on the free field (ub_grow_step). */
static int ub_last_level(int from, int to) { /* the level of the last Pokemon among gEnemyParty[from..to) */
  for (int i = to - 1; i >= from; i--) {
    uint32_t m = FRL_gEnemyParty + (uint32_t)i * FRL_MON;
    if (frl_r8(m + 0x20) | frl_r8(m + 0x21))
      return frl_r8(m + 0x54);
  }
  return 0;
}
static uint32_t ub_prize_for(int trainer, int level) {
  uint32_t table = frl_r32(0x080259CCu), rate = 0;
  int cls = frl_r8(FRL_TRAINERS + (uint32_t)trainer * 0x28u + 1);
  if (table < 0x08000000u || table >= 0x0A000000u)
    return 0;
  for (uint32_t i = 0; i < 256; i++) {
    int c = frl_r8(table + i * 2);
    if (c == cls) {
      rate = frl_r8(table + i * 2 + 1);
      break;
    }
    if (c == 0xFF) {
      rate = frl_r8(table + 1);
      break;
    }
  }
  return rate * 4u * (uint32_t)level;
}
static uint32_t ub_prize(void) {
  if (!frl.trainerA || (frl.outcome & 0x7F) != 1) /* B_OUTCOME_WON */
    return 0;
  if (frl.trainerB)
    return ub_prize_for(frl.trainerA, ub_last_level(0, 3)) + ub_prize_for(frl.trainerB, ub_last_level(3, 6));
  /* one trainer, shared out: three or fewer in turn (built 0 1 2 -> slots 0 3 1), more as built */
  int n = 0;
  for (uint32_t i = 0; i < 6; i++)
    n += (frl_r8(FRL_gEnemyParty + i * FRL_MON + 0x20) | frl_r8(FRL_gEnemyParty + i * FRL_MON + 0x21)) != 0;
  if (!n)
    return 0;
  int last = n > 3 ? n - 1 : ((n - 1) & 1) ? 3 + (n - 1) / 2 : (n - 1) / 2;
  return ub_prize_for(frl.trainerA, ub_last_level(last, last + 1));
}

static int ub_result(struct mCore *c, uint8_t *out, int cap) {
  if (!frl.ended || frl.active || cap < PK_COOP_LINK_RESULT_SIZE || !frlg_free_field(c))
    return 0;
  if (frl.master && frl.finalSent < 2)
    return 0;
  if (!frl.master && !frl.duel && frl.finalGot != 3 && ++frl.endWait < 3600)
    return 0;
  if (!frl.master && frl.finalGot == 3) {
#ifdef PD_COOP_TEST
    if (!getenv("PD_FRL_NOFINAL"))
#endif
    ub_apply_final();
    frl.finalGot = 0;
  }
  if (!frl.master && !frl.duel)
    ub_grow_queue();
  ugPrize = ub_prize();
  /* lost: the game's own white-out took its money (DoWhiteOut) without a word - told as the battle would have */
  uint32_t now = frl_call(FRL_GetMoney, frl_r32(FRL_gSaveBlock1Ptr) + 0x290u, 0);
  ugLoss = (frl.outcome & 0x7F) == 2 && frl.moneyBefore > now ? frl.moneyBefore - now : 0;
  ugLossTrainer = frl.trainerA != 0;
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_LOG"))
    fprintf(stderr, "frl result: outcome %d prize %u loss %u (money %u -> %u)\n", frl.outcome, ugPrize, ugLoss, frl.moneyBefore, now);
#endif
  memset(out, 0, PK_COOP_LINK_RESULT_SIZE);
  out[0] = 1;
  out[1] = (uint8_t)frl.outcome;
  return PK_COOP_LINK_RESULT_SIZE;
}
static void ub_result_clear(struct mCore *c) { (void)c; frl.ended = false; }
static void ub_reset(struct mCore *c) {
  (void)c;
  if (frl.active)
    frl_finish();
  frl.ended = false;
}
/* The host, after the battle: the Pokemon caught (1 by the host, 2 by the partner), made the catcher's (its OT ID: the game
 * that gives it to itself writes its own trainer into it, and the partner's checks the ID first). */
static int ub_caught(struct mCore *c, uint8_t *p) {
  (void)c;
  int by = frl_r8(FRL_RAM + 0x20);
  if (!frl.master || (by != 1 && by != 2) || !p)
    return 0;
  frl_get(FRL_RAM + 0x24, p, FRL_MON);
  /* the catcher's OT ID (Unbound keeps its Pokemon unencrypted: nothing keyed by it) */
  put32(p + 4, by == 1 ? frl_own_ot(frl_r32(FRL_gSaveBlock2Ptr)) : frl.partnerOt);
  return by;
}

/* A caught Pokemon into this game: its own party or a box (GiveMonToPlayer: this player's OT), its Pokedex flags. -1 not
 * now, 2 no room, 1 given. */
static int ub_give_mon(struct mCore *c, const uint8_t *mon) {
  if (!frlg_free_field(c))
    return -1;
  uint8_t keep[FRL_MON];
  frl_get(FRLG_SCRATCH, keep, FRL_MON);
  frl_put(FRLG_SCRATCH, mon, FRL_MON);
  uint32_t r = frl_call(FRL_GiveMonToPlayer, FRLG_SCRATCH, 0);
  frl_put(FRLG_SCRATCH, keep, FRL_MON);
#ifdef PD_COOP_TEST
  if (getenv("PD_FRL_LOG"))
    fprintf(stderr, "frl give: species %d -> %u (0 party, 1 PC, 2 no room)\n", mon[0x20] | mon[0x21] << 8, r);
#endif
  if (r == 0xFFFFFFFFu)
    return -1;
  if ((r & 0xFF) == 2) /* MON_CANT_GIVE */
    return 2;
  int species = mon[0x20] | mon[0x21] << 8, nat = species ? pd_dex_national(&game, species) : 0;
  uint32_t sb1 = frl_r32(frlg->gSaveBlock1Ptr);
  const struct pd_config *cfg = game.cfg;
  if (nat > 0 && cfg && cfg->dexBytes && nat <= cfg->dexBytes * 8 && sb1 >= 0x02000000u && sb1 < 0x02040000u) {
    uint32_t byte = (uint32_t)(nat - 1) / 8, bit = 1u << ((nat - 1) % 8);
    frl_w8(sb1 + cfg->dexSeenOff + byte, (uint8_t)(frl_r8(sb1 + cfg->dexSeenOff + byte) | bit));
    frl_w8(sb1 + cfg->dexCaughtOff + byte, (uint8_t)(frl_r8(sb1 + cfg->dexCaughtOff + byte) | bit));
  }
  return 1;
}
static int ub_white_out(struct mCore *c) { (void)c; return -1; }

/* The A menu's FIGHT TOGETHER: a wild battle on this map, rolled as the game rolls one (the encounter table the player
 * stands on first, water when surfing, then the other; its slot odds and a level in the slot's range), started by the
 * game's own DoStandardWildBattle (CFRU's: its transition and music), then held and offered to the partner as any battle
 * start is. Anywhere on a map with wild Pokemon (no tall grass needed, no Repel). */
static uint32_t ub_fight_table(int *type) {
  if (!frlgCfru || frl_r32(FRL_LOAD_MONS_DATA) != FRL_LOAD_MONS_DATA_HEAD)
    return 0;
  int first = (frl_r8(FRL_gPlayerAvatar) & 0x08u) ? 1 : 0; /* PLAYER_AVATAR_FLAG_SURFING: water */
  for (int k = 0; k < 2; k++) {
    uint32_t info = frl_call(FRL_LOAD_MONS_DATA, (uint32_t)(first ^ k), 0), mons;
    if (info >= 0x08000000u && info < 0x0A000000u && (mons = frl_r32(info + 4)) >= 0x08000000u && mons < 0x0A000000u) {
      *type = first ^ k;
      return mons;
    }
  }
  return 0;
}
static const char *ub_fight_why(struct mCore *c) {
  (void)c;
  int type;
  if (!frlgCfru || frl_r32(FRL_LOAD_MONS_DATA) != FRL_LOAD_MONS_DATA_HEAD)
    return "NOT IN THIS VERSION";
  if (!frlg_free_field(core))
    return "NOT NOW";
  if (!ub_fight_table(&type))
    return "NO WILD POKéMON HERE";
  return NULL;
}
static int ub_fight_here(struct mCore *c) {
  int type;
  uint32_t mons;
  if (ub_fight_why(c) || !(mons = ub_fight_table(&type)))
    return 0;
  uint32_t pick = (type ? frl_call(FRL_ChooseWildMonIndex_WaterRock, 0, 0) : frl_call(FRL_ChooseWildMonIndex_Land, 0, 0)) & 0xFFu;
  if (pick >= (type ? 5u : 12u))
    return 0;
  uint32_t e = mons + pick * 4u;
  int sp = frl_r8(e + 2) | frl_r8(e + 3) << 8, lo = frl_r8(e), hi = frl_r8(e + 1);
  if (lo > hi) {
    int t = lo;
    lo = hi, hi = t;
  }
  if (!sp || lo < 1 || hi > 100)
    return 0;
  int level = lo + (int)((frl_call(FRL_Random, 0, 0) & 0xFFFFu) % (uint32_t)(hi - lo + 1));
  frl_call4(FRL_CreateWildMon, (uint32_t)sp, (uint32_t)level, pick, 1);
  frl_call(FRL_DoStandardWildBattle, 0, 0);
  return 1;
}

static struct coop_api COOP_UB = {ub_install, ub_refused, ub_link_install, ub_refused, ub_take, ub_give, ub_state, ub_tick,
             ub_bad_blocks, ub_leave, ub_result, ub_result_clear, ub_reset, ub_caught, ub_host_hold, ub_host_go,
             ub_partner_go, frlg_free_field, ub_join_kind, ub_join_trainers, frlg_partner_free, ub_give_mon,
             frlg_save_game, ub_white_out, frlg_set_call, frlg_set_cap, frlg_story_arm, frlg_no, frlg_story_go, frlg_minus,
             frlg_void, frlg_minus, frlg_trade_mon, frlg_evolve_trade, 0, 0, 0, 0, 0, 0x1200u, 0xF20u, 1,
             ub_fight_why, ub_fight_here, ub_grow_step, ub_duel_why};

#ifdef PD_COOP_TEST
/* The two-game test: begin with the opponents taken from this game's own first three (both games the same save). */
RETRO_API int retro_pd_test_frl_begin(int master) {
  frl.duel = false;
  uint8_t ai[600], name[8] = {0xBB, 0xFF, 0, 0, 0, 0, 0, 0};
  frl_get(FRL_gPlayerParty, ai, 3 * FRL_MON);
  memcpy(ai + 3 * FRL_MON, ai, 3 * FRL_MON);
  for (int i = 1; i < 6 && getenv("PD_FRL_WEAK"); i++) /* all the first one, whose type the players' first move hits */
    memcpy(ai + i * FRL_MON, ai, FRL_MON);
  for (int i = 0; i < 6 && getenv("PD_FRL_WEAK"); i++)
    for (int o = 0x56; o <= 0x62; o += 2)
      if (o != 0x58)
        ai[i * FRL_MON + o] = 1, ai[i * FRL_MON + o + 1] = 0; /* one HP, attack, speed...: a short battle */
  if (getenv("PD_FRL_DBGAI")) {
    uint8_t e[4] = {0x4B, 0xAB, 0xA1, 0x08}, v[4];
    put32(v, FRL_ENTRY_DBGAI);
    pk_cheats_patch(core, 0x08039C88u, e, 4, 0x08039C88u, v, 4);
    uint8_t e2[4] = {0x95, 0x85, 0x03, 0x08};
    put32(v, FRL_ENTRY_DBG18);
    pk_cheats_patch(core, 0x08250A34u + 18 * 4, e2, 4, 0x08250A34u + 18 * 4, v, 4);
  }
  int r = frl_begin(master != 0, name, 0, 0x12345678u, ai, false);
  for (uint32_t i = 0; r && i < 3 && getenv("PD_FRL_WEAK"); i++) /* the players' side strong (the party comes back after) */
    for (uint32_t o = 0x56; o <= 0x62; o += 2)
      frl_w16(FRL_gPlayerParty + i * FRL_MON + o, 999);
  return r;
}
RETRO_API const char *retro_pd_test_frl_why(void) { return frl.why ? frl.why : ""; }
RETRO_API int retro_pd_test_frl_take(uint8_t *out, int cap) { return frl_take(out, cap); }
RETRO_API int retro_pd_test_frl_give(const uint8_t *p, int n) { return frl_give(p, n); }
RETRO_API int retro_pd_test_frl_state(void) {
  return (frl.active ? 1 : 0) | (frl.ended ? 2 : 0) | (frl.ctrlSet ? 4 : 0) | frl_r8(FRL_gBattleCommunication) << 4 |
         (int)((frl_r32(FRL_gMain + 4) & 0xFFFFFu) << 12);
}
#endif

#ifdef PD_COOP_TEST
/* The test build: a trainer's party built as the host will build it (CFRU's party setup, from the field). */
RETRO_API int retro_pd_test_frl_party(int trainer, uint16_t out[6]) {
  uint32_t flags = frl_r32(FRL_gBattleTypeFlags);
  uint16_t opp = (uint16_t)(frl_r8(FRL_gTrainerBattleOpponent_A) | frl_r8(FRL_gTrainerBattleOpponent_A + 1) << 8);
  frl_w32(FRL_gBattleTypeFlags, 0x08u);
  frl_w16(FRL_gTrainerBattleOpponent_A, (uint16_t)trainer);
  uint32_t r = frl_call(0x089C7EBCu, 0, 0); /* BuildTrainerPartySetup (CB2_InitBattleInternal's hook) */
  for (int i = 0; i < 6; i++)
    out[i] = (uint16_t)(frl_r8(FRL_gEnemyParty + (uint32_t)i * FRL_MON + 0x20) | frl_r8(FRL_gEnemyParty + (uint32_t)i * FRL_MON + 0x21) << 8);
  frl_w32(FRL_gBattleTypeFlags, flags);
  frl_w16(FRL_gTrainerBattleOpponent_A, opp);
  return (int)r;
}
#endif

#ifdef PD_COOP_TEST
/* The test build: a trainer battle starting as a trainer's script starts one (Task_BattleStart, its transition), its end the
 * wild one's (no script waits for it here). */
RETRO_API int retro_pd_test_frl_fake_trainer(int trainer) {
  int b = getenv("PD_FRL_FAKE_B") ? atoi(getenv("PD_FRL_FAKE_B")) : 0; /* two trainers (TWO_OPPONENTS) */
  frl_w32(FRL_gBattleTypeFlags, b ? FRL_TWO_OPPONENTS | 0x09u : 0x08u);
  frl_w16(FRL_gTrainerBattleOpponent_A, (uint16_t)trainer);
  frl_w16(FRL_TRAINER_B, (uint16_t)b);
  if (b)
    frl_call(FRL_VarSet, FRL_VAR_SECOND_OPPONENT, (uint32_t)b); /* as the game's two-trainer start sets it */
  frl_w32(FRL_gMain + 8, FRL_CB2_EndWildBattle | 1u);
  return (int)frl_call(0x0807F690u, 0, 0); /* CreateBattleStartTask(transition 0, song 0) */
}
#endif

#ifdef PD_COOP_TEST
/* The test build: a wild battle starting as the grass starts one. */
RETRO_API int retro_pd_test_frl_fake_wild(int species, int level) {
  frl_call4(FRL_CreateWildMon, (uint32_t)species, (uint32_t)level, 0, 1);
  frl_w32(FRL_gBattleTypeFlags, 0);
  frl_w32(FRL_gMain + 8, FRL_CB2_EndWildBattle | 1u);
  return (int)frl_call(0x0807F690u, 0, 0);
}
#endif
