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

/* Into the battle, from the free field. [ai]: the opponents' six (gEnemyParty's order: the second AI's three, then the
 * first's), the same bytes on both games. 1 = begun. */
static int frl_begin(bool master, const uint8_t partnerName[8], int partnerGender, uint32_t partnerOt, const uint8_t ai[600]) {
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
  memset(frl.out, 0, sizeof frl.out);
  frl.outHead = frl.outCount = frl.inHead = frl.inCount = 0;
  frl.master = master;
  frl.ctrlSet = frl.ended = false;
  frl.frames = 0;
  memcpy(frl.ai, ai, sizeof frl.ai);
  frl_get(FRL_gPlayerParty, frl.backup, sizeof frl.backup);
  frl.partyCount = frl_r8(FRL_gPlayerPartyCount);
  /* the bridge's RAM */
  for (uint32_t b = 0; b < 8; b++)
    frl_w8(FRL_RAM + b, 0);
  frl_w8(FRL_RAM + 0, 1);
  frl_w8(FRL_RAM + 1, master ? 0 : 1);
  /* the players: 0 the host (battler 0), 1 the partner (battler 2), 2 and 3 the AI side (battlers 1 and 3) */
  uint8_t own[8];
  frl_get(sb2, own, 8);
  int ownGender = frl_r8(sb2 + 8);
  uint32_t ownOt = frl_r32(sb2 + 0xA);
  const uint8_t foe[8] = {0xBB, 0xC3, 0xFF, 0, 0, 0, 0, 0}; /* "AI" until the trainers' own names */
  frl_link_player(master ? 0 : 1, own, ownGender, ownOt, master ? 0 : 2);
  frl_link_player(master ? 1 : 0, partnerName, partnerGender, partnerOt, master ? 2 : 0);
  frl_link_player(2, foe, 0, 0, 1);
  frl_link_player(3, foe, 0, 0, 3);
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
  frl_w32(FRL_gBattleTypeFlags, FRL_BATTLE_TYPE);
  frl_w16(FRL_gTrainerBattleOpponent_A, 1);
  frl_call(FRL_CleanupOverworldWindowsAndTilemaps, 0, 0);
  frl_w32(FRL_gMain + 8, FRL_CB2_EndWildBattle | 1u); /* savedCallback */
  frl_call(FRL_PlayBattleBGM, 0, 0);
  frl_call(FRL_SetMainCallback2, FRL_CB2_InitBattle | 1u, 0);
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

static void frl_finish(void) {
  frl_patches_out();
  frl_w8(FRL_RAM, 0);
  frl_w8(FRL_gReceivedRemoteLinkPlayers, 0);
  frl_w32(FRL_gLinkStatus, 0);
  /* the party as it was, with this player's three as the battle left them (HP, status, PP): the host's are the battle
   * party's first three, the partner's its last three (link id 2) */
  frl_get(FRL_gPlayerParty + (frl.master ? 0u : 3u) * FRL_MON, frl.backup, 3 * FRL_MON);
  frl_put(FRL_gPlayerParty, frl.backup, sizeof frl.backup);
  frl_w8(FRL_gPlayerPartyCount, frl.partyCount);
  frl.active = false;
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
  if (frl_r8(FRL_RAM + 3) && (frl_r32(FRL_gMain + 4) & ~1u) != FRL_BattleMainCB2) {
    frl.ended = true;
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

#ifdef PD_COOP_TEST
/* The two-game test: begin with the opponents taken from this game's own first three (both games the same save). */
RETRO_API int retro_pd_test_frl_begin(int master) {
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
  int r = frl_begin(master != 0, name, 0, 0x12345678u, ai);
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
