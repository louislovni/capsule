# Co-op joined battles on Unbound: the plan

Wanted: two players fighting together, as on Emerald, in Unbound (CFRU on English FireRed 1.0), both in wild battles
and trainer battles (two humans against the AI). The trainer stays beaten only in the game whose script ran the battle;
there is no shared victory.

## What Emerald does (Engine/native/pk_coop_link*.c, Vendor/pokedaisy/scripts/coop_link_emerald.s)

The game runs its own link multi battle on both devices. The bridge replaces link.c's block layer with Thumb stubs:
- SendBlock goes to an outbox the app sends.
- GetMultiplayerId returns the bridge's id.
- OpenLink and CloseLink act at once.
- The other player's blocks are written straight into gBlockRecvBuffer.

The master runs the battle and the AI opponents' controllers. The partner runs LinkOpponent controllers for them.
Then, task by task, the bridge adds: two AI trainers, wild battles, EXP / bag / catching, the end and blackout, and
story joins.

## What step 0 found (tools/unbound_link_check.py, pret/pokefirered built byte for byte)

- All of link.c's block layer is FireRed's own in Unbound: SendBlock, IsLinkTaskFinished, GetMultiplayerId,
  OpenLink / CloseLink, GetBlockReceivedStatus, SaveLinkPlayers and GetLinkPlayerCount.
- The link controllers are FireRed's own too: InitLinkBtlControllers, LinkOpponent / LinkPartner and the link
  buffer tasks.
- So are the battle start functions (CB2_InitBattle, CB2_HandleStartMultiBattle,
  LinkBattleComputeBattleTypeFlags) and the end functions (CB2_EndLinkBattle, CB2_EndWild / TrainerBattle).
- CFRU replaced CreateNPCTrainerParty, DoStandardWildBattle and TryRunFromBattle (each starts with a
  `ldr; bx` hook). It also changed FreeResetData_ReturnToOvOrDoEvolutions and StartWildBattle.
- CFRU keeps link support in its own code (src/link.c: DataTransfer through link buffers; PlayerPartner's link path).
- There is free ROM for the bridge's code: 0x9E54 bytes at 0x09FF60AC.

## What FireRed lacks that Emerald had

FireRed has no Battle Tower link multi, the mode where two humans face two AI trainers. The pieces to supply:

1. **The start.** CB2_HandleStartMultiBattle waits for four players' blocks (`& 0xF`). The bridge stands in for link
   players 2 and 3: it writes their header and party blocks. The opponents' parties come from the master's
   gEnemyParty, built by CFRU's CreateNPCTrainerParty for a trainer battle, or the wild roll for a wild one.
2. **The controllers.** InitLinkBtlControllers makes every non-own battler a link controller. A head patch assigns
   them instead. On the master, battlers 1 and 3 are Opponent controllers (the AI) and the partner is LinkPartner. On
   the partner, battlers 1 and 3 are LinkOpponent controllers.
3. **Wild battles.** LinkBattleComputeBattleTypeFlags always sets TRAINER. Patch it as Emerald's task 3 did.
4. **The end.** No blackout for the partner in a won battle. The outcome goes back through CB2_EndWildBattle /
   CB2_EndTrainerBattle (the trainer's flag and script on the host).
5. **Rewards.** Link battles give no EXP. Patch Cmd_getexp, items in battle and catching, as Emerald's task 4 did.
   CFRU's own commands must be checked: it replaces the battle script command table.

## Steps, each tested headless with two Unbound games (two processes, the core's own retro_pd_coop_battle_*)

1. Bridge stubs plus a two-player link multi against two AI trainers that starts and reaches the first turn.
2. A whole trainer battle played to the end on both sides, the host's trainer flagged.
3. Wild battles: two wild monsters, running, catching.
4. EXP, items and levels; then saving after the battle.
5. The offer / join flow in pd_coop_battle.inc for Unbound (the A menu's FIGHT TOGETHER, the "!" icon).
