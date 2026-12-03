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

## Progress

**Step 1: done** (tested with two Unbound games, two processes; the test build's retro_pd_test_frl_* exports). The
link multi battle starts on both games, goes through the party showcase and the VS screen, and draws both players and
both AI trainers. The monsters go out, turns are played, a fainted monster is replaced on both sides, and the AI
switches in its next monster. What it took:
- The bridge (coop_link_fr.s, a one-block outbox) at 0x09FF7000, its RAM at 0x0203F800 (newlib's malloc arena: zero in
  Unbound; 0x0203FC70 is used).
- Link players 2 and 3's blocks written on both games, by the multi start's state (pd_coop_fr_link.inc).
- `linkType` LINKTYPE_BATTLE (0x2211): TryReceiveLinkBattleData takes no other.
- The positions made the battlers' own after InitLinkBtlControllers. FireRed puts link id 1 on the right; CFRU takes a
  battler for its position.
- OpponentBufferExecCompleted hooked to acknowledge over the link, as LinkOpponent's does.
- CFRU's MultiBattleAddSecondOpponent hook (0x080132F8) undone for the battle: a second DRAWTRAINERPIC to the same
  battler made the controllers wait for each other.

**Fixed:** the AI stopped choosing after a foe's DataTransfer. CFRU ends that command with
LinkOpponentBufferExecCompleted in any link battle, which turned the host's AI battler into a link opponent. That
function is hooked too (LINKOPPDONE): on the host the AI keeps its own controller.

**Step 2: done.** A whole battle against two AI trainers is played to the end: both games go back to the field,
and each player's party comes back with its three as the battle left them. The animation "hang" was the test's: its
first move did nothing to a Flying foe, so the battle never ended.

**Step 3: the offer / join flow.** Unbound has its own coop_api (COOP_UB, pd_coop_fr_link.inc), and
pd_coop_battle.inc's flow drives it as it drives Emerald's:
- A trainer battle starting on the host (Task_BattleStart, its transition) is held and offered to a partner nearby
  (kind SINGLE: one trainer).
- On a yes, the host builds the trainer's party with CFRU's own BuildTrainerPartySetup and shares it out between the
  two AI players. It sends that party to the partner ahead of the game's blocks, and lets the battle start go on into
  the link battle.
- The partner joins from its field.
- Tested with two games and the real flow (offer, prompt, JOIN): a level 82 trainer's team on both screens.

**Step 4: wild battles.** A plain wild battle on the host (Task_BattleStart, no flag) is offered too (kind WILD):
- The rolled monster goes on the left. The second one, on the right, is rolled as the game rolls the first: from the
  encounter table the first one is in (CFRU's LoadProperMonsData at 0x08A155B0, its head checked; the table the player
  stands on searched first), a slot by the game's odds (ChooseWildMonIndex_Land / WaterRock / Fishing with the first
  one's rod) and a level in the slot's range (the first one's level if it lies outside its slots' ranges: level
  scaling, a flute). Made by CFRU's CreateWildMon without purging (into gEnemyParty[1]). Not found in any table (a
  swarm, a map without one): a twin of the first. Tested: Ratentif L9 rolled with Azurill L8 on Unbound's 3.69.
- The TRAINER flag that LinkBattleComputeBattleTypeFlags always sets goes again before the intro reads it.
- The multi intro's DRAWTRAINERPIC for OPPONENT_RIGHT is patched out (`cmp r0, #3` at 0x080132E8), so the right wild
  foe gets its monster's sprite.
- Tested with two games: two wild Rattata, the battle won, both back on the field. Running is the link battle's own
  (LOST | LINK_BATTLE_RAN: no white-out).

**EXP:** CFRU's atk23_getexp masks LINK out of its EXP. Its mask literal at 0x089E1E54 (0x0E080982) loses the LINK
bit for the battle. The master's battle gives the EXP, and each player's three come back from the battle party
levelled. Tested: both players' monsters gained EXP and levels.

**EXP, the partner's side.** Only the host runs the battle script, so:
- The level-up box of a partner's Pokemon closes by itself on the host's screen (Cmd_drawlvlupbox's table entry: an A
  press every 49 frames).
- A partner's Pokemon with four moves isn't offered a new one there (Cmd_handlelearnnewmove's: the script's
  nothingToLearnPtr).
- The host's copy of the partner's three doesn't evolve on the host's game (gLeveledUpInBattle bits 3-5 cleared).
- At the end the host sends its copy of the partner's three. For each one, the partner keeps whichever copy gained
  more EXP: the host's for those that stayed in the party (EXP Share), its own for the one on the field (its own
  controller adds the EXP its bar shows).

A partner's Pokemon levelled up on the field learns no move in battle (the host's copy of it never levelled): it
learns after the battle, in its own game (below).

**Catching (wild battles).** CFRU's IsBagDisabled shuts the bag in any LINK battle: its flags mask (0x089FAD44) loses
the LINK bit for the battle. ItemId_GetBattleFunc is hooked while the battle runs (coop_link_fr.s: GETBATTLEFUNC):
- A Poke Ball goes through BALL: refused in a trainer's battle ("Pas maintenant !"), while both wild Pokemon stand
  ("Deux Pokémon : impossible de viser !", from the party HP both games keep), or with party and boxes full ("Plus de
  place !"). Otherwise the game's own steps: the ball leaves the bag, the bag closes, and the host's battle throws it at
  the one left (CFRU's GetCatchingBattler).
- Any other item with a battle use is "Pas maintenant !": a medicine used from the bag changes only its own game's
  copy and sends a controller command from that game, which only the host may do.
- The thrower is the battler whose action it is (gBattlerByTurnOrder[gCurrentTurnActionNumber]). gBattlerAttacker
  can't tell: the catch's EXP and level-ups leave it on another battler.
- trysetcaughtmondexflags (CATCH_DEX): the host's catch is CFRU's own (its Pokedex page, its nickname). The partner's
  skips both on the host's screen.
- givecaughtmon (CATCH_GIVE): the caught Pokemon and its thrower (1 the host, 2 the partner) go into the bridge's RAM
  (0x0203F820, the Pokemon at 0x0203F824), not into the battle's party, which the end takes back. Then gBattleOutcome
  is CAUGHT and endlinkbattle ends both games.
- After the battle the host's own catch is given on its field (GiveMonToPlayer: the party or a box). The partner's goes
  over the coop channel with the partner's OT ID and is given on the partner's field (pd_coop_battle.inc's
  CB_CAUGHT_MON).
- Fixed on the way: CFRU reads BATTLE_TYPE_TRAINER once as the battle sets up (gNewBS->isTrainerBattle, "The Trainer
  blocked the Ball!"), so a wild join starts without it. The Pokedex page for a new species resets every task
  (DexScreen_LoadResources), the link's send and receive tasks too: they are made again at once
  (CreateTasksForSendRecvLinkBuffers), the sender past its 100 frames' wait.
- Unbound's French standby text ("{PAUSE 16}OEAttente de liaison...") has two stray letters, made a font reset while
  the battle runs.
- A ball leaves the bag as it's thrown, not as it's chosen: BALL keeps it (RAM+0x10) and the player's own
  controller's BALLTHROWANIM (sPlayerBufferCommands' entry 13, each game's own battler) takes it out. Both players'
  balls in one turn: the first one's catch ends the battle, and the second, never thrown, stays in its bag.
- The host's catch on the partner's screen reads "Données de Zarbi ajoutées au Pokédex de Louis." (the partner's
  gBattleStringsTable entry for STRINGID_PKMNDATAADDEDTODEX; the partner's own catch never shows it there).
- CFRU's IsMultiBattle wants DOUBLE | TRAINER | MULTI, and a wild join has no TRAINER: the party menu took it for a plain
  double battle, its party orders (gBattleStruct->battlerPartyOrders) not the multi battle's ("00 12 34": slot 0 twice),
  so a switch copied one Pokemon over another (the host lost its lead) and the partner's three could be sent in. While
  a wild join runs the mask is DOUBLE | MULTI (0x089FBFD4, 0x089FBFDC).
- Tested with two games: the host's catch (Pokedex page, no nickname) into its party and, party full, a box; the
  partner's into its party; the two-foes and medicine refusals; both balls in one turn (the host's thrown and caught,
  the partner's still in its bag); a switch on each side (parties whole, the multi party screen).

**The trainer on both screens.** A joined trainer battle used the link battle's texts and pictures for its two AI
players ("Tu es défié par AI et AI !", the player's own sprite on the partner's screen). Now:
- CFRU's BufferStringBattle literals for the link texts point to the trainer battle's own while the battle runs
  (FRL_TRAINER_TEXTS: the intro, both sent out, one sent out, one withdrawn, the win), each swapped only where it holds
  the link text: "Tu es défié par Boss Zeph !", "Boss Zeph envoie Flambusard et Fulguris !", "Tu as battu Boss Zeph !".
- The partner's gTrainerBattleOpponent_A is the host's trainer for the battle, and its link opponents' DRAWTRAINERPIC
  (sLinkOpponentBufferCommands' entry) is CFRU's opponent one, the trainer's picture (coop_link_fr.s: TRAINERPIC).
- One trainer shared out between the two AI players is drawn once, where a single trainer stands: after each
  DRAWTRAINERPIC (the host's opponent controller's entry too: TRAINERPIC_HOST), battler 1's picture goes to x 176 and
  battler 3's is hidden (coop_link_fr.s: link_trainer_one, RAM+0x0C set by frl_trainer_in).
- The AI players' link names (the VS screen) are the trainer's name (7 letters). In a wild join they are blank, and the
  end's "Joueur a battu / a perdu contre AI et AI" is an empty message.

**Unbound's own double wild battles** (two wild Pokemon rolled by the game) are offered too: their second Pokemon is
the game's, and FLAG_DOUBLE_WILD_BATTLE (0x9F9) is cleared at the join.

**The A menu's FIGHT TOGETHER** (pd_coop_battle.inc: coop_api fight_why / fight_here): a wild battle on the map the
player stands on, rolled as the game rolls one (the table the player stands on first, its slot odds and level range),
started by the game's DoStandardWildBattle, then held and offered to the partner as any battle start is. Shown greyed
with why not: no wild Pokemon on this map, the friend busy. Tested with two games: the offer, the join, the battle won.

**The partner's Pokemon grow after the battle** (ub_grow_step, from cb_late_step on the free field): only the host runs
the battle's script, so the partner's own three that levelled up learn and evolve in the partner's game afterwards:
- For each level gained, the moves of that level (MonTryLearningNewMove with the level set for the call): a free slot
  is learned ("X a appris Y !"); with four moves the game's question, the move deleter's summary screen to pick the
  one to forget (SelectMoveDeleterMove: VAR_0x8005), then "1, 2 et… Tadaaa ! X a oublié Z. Et… X a appris Y !".
  The scripts and their French texts are in coop_link_fr.s (`.frtext`, encoded by the generator).
- Then the evolutions: GetEvolutionTargetSpecies (EVO_MODE_NORMAL) and the game's own scene (BeginEvolutionScene,
  back to the field), which B stops and which teaches the new form's move.
- Tested with two games: a Spheal at 31 that reached 32 evolved into Sealeo (and was offered its new move); a Gabite
  that gained levels was asked to forget a move for Bite, and learned it in place of the one picked.

**Two trainers at once** (TRAINER | DOUBLE | TWO_OPPONENTS, 0x200009: two trainers who spotted the player together, or
trainerbattle TWO_OPPONENTS) are offered as kind 2 (TRAINERS, both IDs sent). CFRU's BuildTrainerPartySetup puts A's
team in slots 0-2 and B's in 3-5: A is the left AI player, B the right one.
- gTrainerBattleOpponent_B is ExtensionState + 0x34 (0x03000F5C: BufferStringBattle reads it there), the texts' {2E}
  {2F} take VarGet(0x50BE) (Unbound's VAR_SECOND_OPPONENT). The partner gets both, and its own values back at the end.
- The texts: the two-opponent intro, both sent out and "{1C} {1D} et {2E} {2F} ont été vaincus !"; one side's
  sendout or withdrawal names its AI player, the trainer's first 7 letters (the link names: A's, B's).
- The pictures: each trainer its own (link_trainer_swap: battler 3 is drawn with A and B swapped for the call).
- The host's battle type is given back at the end (frl.hostFlags), so the game's after-battle script marks both
  trainers beaten (CFRU's SetTrainerFlags checks TWO_OPPONENTS).
- Tested with two games (the test's PD_FRL_FAKE_B): "Tu es défié par Boss Zeph et Admin Ombre Marlon !", each sending
  out its own, both pictures, "... ont été vaincus !", the results screen with Zeph and Marlon.

**The end of a joined trainer battle.** The link battle's end pays no prize and lost with "Joueur a perdu contre {20} et
{21} !":
- Won: each game pays its player the prize itself once back on the free field (ub_prize, then ub_grow_step: AddMoney
  on SaveBlock1's money, and "Louis reçoit 32000¥ pour sa victoire !", ¥ drawn as the game's money sign). The sum is
  CFRU's MultiMoneyCalc: the class's rate (gTrainerMoneyTable, its pointer at 0x080259CC) x 4 x the level of the
  trainer's last Pokemon, each trainer's own for two.
- Lost: "Tu as perdu contre Boss Zeph…" / "... Boss Zeph et Admin Ombre Marlon…" (the bridge's own texts, `.frtext`
  with `{$1C}` battle placeholders). The money a loss costs is the game's own white-out's (DoWhiteOut:
  ComputeWhiteOutMoneyLoss, the badges and the best level), taken without a word: once back on the field each game
  tells it ("Louis a donné 400¥ au gagnant…", a wild battle's "... dans la panique…"), the difference between the money
  as the battle began (frl.moneyBefore) and after. The scripts close a message box first (closemessage) and wait a
  second of free field (ub_grow_free), after the game's own heal script.

## Duel

The A menu's **DUEL** row asks the friend for a battle against each other
("WANTS A DUEL", FIGHT / NO). It is a link single battle between the two
players: each uses their whole team, the opponent drawn is the friend's own
player sprite on both screens. No EXP, no items from the bag, no prize, no
money lost and no white-out: both parties and the bag are restored from the
backup taken before the battle. The end texts read "Tu as battu Louis !" and
"Tu as perdu contre Louis…" instead of the link "Joueur a battu…".

Not offered outside free field ("NOT NOW") or in other versions.

**Next:** (nothing planned)

Test (the test build, -DPD_COOP_TEST): two processes each load the core and call retro_pd_test_frl_begin(master).
They pass the blocks retro_pd_test_frl_take gives to the other's retro_pd_test_frl_give, then press A in battle.
PD_FRL_WEAK=1 makes the foes harmless and the players strong, for a short battle. PD_FRL_DBGAI=1 counts the AI's
choices at 0x0203F808. PD_FRL_RIGHT1HP=1 gives a wild join's right foe 1 HP (one foe left after the first turn, for a
ball); PD_FRL_LOG=1 logs the blocks, the gives and the growth. retro_pd_test_fight chooses the A menu's FIGHT
TOGETHER.
