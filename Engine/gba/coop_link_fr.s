@ The co-op link bridge on Unbound (CFRU on English FireRed 1.0; COOP_UNBOUND.md): link.c's block layer without the
@ cable, as Emerald's (Vendor/pokedaisy/scripts/coop_link_emerald.s) but with a one-block outbox. tools/gen_coop_link_fr.py
@ assembles it at FRL_CODE (the ROM's free tail) into pd_coop_fr_link_gen.h. Each hooked function's first 8 bytes become
@ `ldr r3, [pc, #0]; bx r3; .word <entry | 1>` while a joined battle runs (pd_coop_fr_link.inc):
@   SendBlock               refused while the last block hasn't been taken; else copied into gBlockRecvBuffer[myId] with
@                           gBlockReceivedStatus[myId] set (the cable's copy of what it sends) and left for the app (pending)
@   IsLinkTaskFinished      1 once the app took the pending block
@   GetMultiplayerId        the bridge's myId (0 the host, 1 the partner)
@   HandleLinkConnection    0: no serial line, gLinkStatus stays the bridge's
@   OpenLink                the link is open at once (gReceivedRemoteLinkPlayers)
@   CloseLink / SetCloseLinkCallback   closed at once; `ended` once the battle itself closes it (LINK_IN_BATTLE)
@ The other player's blocks are written by the app straight into gBlockRecvBuffer[1 - myId] and gBlockReceivedStatus.
@ The generator puts `.set FRL_<name>, value` for the game's addresses in front of this file.

    .syntax unified
    .cpu arm7tdmi
    .thumb
    .text

    .set frl_active, 0
    .set frl_myid, 1
    .set frl_pending, 2
    .set frl_ended, 3
    .set frl_size, 4
    .set frl_boxframes, 6
    .set frl_duel, 0x0E
    .set frl_ball, 0x10              @ this game's ball, chosen and not yet thrown (link_entry_BALL, BALLTHROW)

    .global link_entry_SENDBLOCK
    .thumb_func
link_entry_SENDBLOCK:                @ (u8 unused, const void *src, u16 size)
    push {r4, r5, r6, lr}
    ldr r6, =FRL_RAM
    ldrb r0, [r6, #frl_pending]
    cmp r0, #0
    bne 8f
    lsls r2, r2, #16
    lsrs r2, r2, #16
    movs r0, #1
    lsls r0, r0, #8
    cmp r2, r0
    bhi 8f
    ldrb r3, [r6, #frl_myid]
    lsls r4, r3, #8
    ldr r0, =FRL_gBlockRecvBuffer
    adds r4, r4, r0                  @ r4 = the own slot
    movs r5, #0
1:  cmp r5, r2
    bhs 2f
    ldrb r0, [r1, r5]
    strb r0, [r4, r5]
    adds r5, #1
    b 1b
2:  ldr r0, =FRL_gBlockReceivedStatus
    movs r5, #1
    strb r5, [r0, r3]
    strh r2, [r6, #frl_size]
    strb r5, [r6, #frl_pending]
    movs r0, #1
    b 9f
8:  movs r0, #0
9:  pop {r4, r5, r6}
    pop {r1}
    bx r1

    .global link_entry_ISLINKTASKFINISHED
    .thumb_func
link_entry_ISLINKTASKFINISHED:
    ldr r1, =FRL_RAM
    ldrb r1, [r1, #frl_pending]
    movs r0, #1
    cmp r1, #0
    beq 1f
    movs r0, #0
1:  bx lr

    .global link_entry_GETMULTIPLAYERID
    .thumb_func
link_entry_GETMULTIPLAYERID:
    ldr r0, =FRL_RAM
    ldrb r0, [r0, #frl_myid]
    bx lr

    .global link_entry_HANDLELINKCONNECTION
    .thumb_func
link_entry_HANDLELINKCONNECTION:
    movs r0, #0
    bx lr

    .global link_entry_OPENLINK
    .thumb_func
link_entry_OPENLINK:
    ldr r0, =FRL_gReceivedRemoteLinkPlayers
    movs r1, #1
    strb r1, [r0]
    bx lr

    .global link_entry_CLOSELINK
    .thumb_func
link_entry_CLOSELINK:
    ldr r0, =FRL_gReceivedRemoteLinkPlayers
    movs r1, #0
    strb r1, [r0]
    ldr r0, =FRL_gBattleTypeFlags
    ldr r0, [r0]
    movs r1, #0x20                   @ BATTLE_TYPE_LINK_IN_BATTLE
    tst r0, r1
    beq 1f
    ldr r0, =FRL_RAM
    movs r1, #1
    strb r1, [r0, #frl_ended]
1:  bx lr

@ OpponentBufferExecCompleted as LinkOpponent's: FireRed never had a link battle's foe run by the AI, so its AI controller
@ only ever cleared its own exec bit; in a link battle every game must tell the others it is done (the master's AI too).
    .global link_entry_OPPDONE
    .thumb_func
link_entry_OPPDONE:
    push {r4, lr}
    ldr r4, =FRL_gActiveBattler
    ldrb r4, [r4]
    ldr r2, =FRL_OpponentBufferRunCommand + 1
    b 4f

@ LinkOpponentBufferExecCompleted: CFRU's DataTransfer handler ends a foe's command with it in any link battle, which on
@ the host would make the AI's battler a link opponent (its next CHOOSEACTION answered by nobody): there, the AI's own.
    .global link_entry_LINKOPPDONE
    .thumb_func
link_entry_LINKOPPDONE:
    push {r4, lr}
    ldr r4, =FRL_gActiveBattler
    ldrb r4, [r4]
    ldr r2, =FRL_LinkOpponentBufferRunCommand + 1
    ldr r0, =FRL_RAM
    ldrb r1, [r0, #frl_duel]         @ a duel: the foe is the other player, a link opponent on both games
    cmp r1, #0
    bne 4f
    ldrb r0, [r0, #frl_myid]
    cmp r0, #0
    bne 4f
    ldr r2, =FRL_OpponentBufferRunCommand + 1
4:  ldr r0, =FRL_gBattlerControllerFuncs
    lsls r1, r4, #2
    str r2, [r0, r1]
    ldr r0, =FRL_gBattleTypeFlags
    ldr r0, [r0]
    movs r1, #2                      @ BATTLE_TYPE_LINK
    tst r0, r1
    beq 1f
    sub sp, #4
    ldr r0, =FRL_RAM
    ldrb r0, [r0, #frl_myid]
    mov r2, sp
    str r0, [r2]
    movs r0, #2
    movs r1, #4
    ldr r3, =FRL_PrepareBufferDataTransferLink + 1
    bl 3f
    add sp, #4
    ldr r0, =FRL_gBattleBufferA
    lsls r1, r4, #9
    adds r0, r0, r1
    movs r1, #56                     @ CONTROLLER_TERMINATOR_NOP
    strb r1, [r0]
    b 2f
1:  ldr r0, =FRL_gBattleControllerExecFlags
    ldr r1, [r0]
    movs r2, #1
    lsls r2, r4
    bics r1, r2
    str r1, [r0]
2:  pop {r4}
    pop {r0}
    bx r0
3:  bx r3

@ Cmd_drawlvlupbox's table entry: the level-up box of a Pokemon of the partner's side (the battle party's last three, on the
@ host: the only game that runs the battle script) closes by itself - an A press every 49 frames, the link's text pace - so
@ the host's player isn't asked to answer for the partner's Pokemon; the host's own boxes stay the game's.
    .global link_entry_LVLBOX
    .thumb_func
link_entry_LVLBOX:
    ldr r0, =FRL_gBattleStruct
    ldr r0, [r0]
    ldrb r0, [r0, #0x10]             @ expGetterMonId
    cmp r0, #3
    blt 9f
    ldr r1, =FRL_RAM
    ldrb r0, [r1, #frl_boxframes]
    adds r0, #1
    cmp r0, #49
    blt 8f
    movs r0, #0
    ldr r2, =FRL_gMain + 0x2E        @ newKeys
    ldrh r3, [r2]
    movs r1, #1                      @ A_BUTTON
    orrs r3, r1
    strh r3, [r2]
    ldr r1, =FRL_RAM
8:  strb r0, [r1, #frl_boxframes]
9:  ldr r3, =FRL_Cmd_drawlvlupbox + 1
    bx r3

@ Cmd_handlelearnnewmove's table entry: the game's, but a Pokemon of the partner's side with four moves isn't offered the new one
@ on the host's screen (the host's player would answer for it): the script goes on as if there were nothing more to learn
@ (its nothingToLearnPtr, bytes 5-8). A move learned outright (fewer than four) is the game's.
    .global link_entry_LEARN
    .thumb_func
link_entry_LEARN:
    push {r4, r5, lr}
    ldr r4, =FRL_gBattlescriptCurrInstr
    ldr r5, [r4]
    ldr r3, =FRL_Cmd_handlelearnnewmove + 1
    bl 7f
    ldr r0, =FRL_gBattleStruct
    ldr r0, [r0]
    ldrb r0, [r0, #0x10]             @ expGetterMonId
    cmp r0, #3
    blt 9f
    ldr r0, [r4]
    movs r1, #10                     @ the MON_HAS_MAX_MOVES way: the question
    adds r1, r1, r5
    cmp r0, r1
    bne 9f
    ldrb r0, [r5, #5]
    ldrb r1, [r5, #6]
    lsls r1, r1, #8
    orrs r0, r1
    ldrb r1, [r5, #7]
    lsls r1, r1, #16
    orrs r0, r1
    ldrb r1, [r5, #8]
    lsls r1, r1, #24
    orrs r0, r1
    str r0, [r4]
9:  pop {r4, r5}
    pop {r0}
    bx r0
7:  bx r3

@ --- the BAG and catching (a joined wild battle) ---------------------------------------------------------------------------
@ ItemId_GetBattleFunc (replaced whole while the battle runs; the bag and the berry pouch call it for USE): a Poke Ball's own
@ (BattleUseFunc_PokeBallEtc) is ours below; any other item that has a battle use is "not now". A medicine, an X item, an
@ Ether... used from the bag changes the user's own game's copy of the Pokemon and sends its controller a command from that
@ game - only the host commands a controller, and the command waits behind the action the bag is part of: both games stop.
    .global link_entry_GETBATTLEFUNC
    .thumb_func
link_entry_GETBATTLEFUNC:
    push {r4, lr}
    lsls r0, r0, #16
    lsrs r0, r0, #16
    ldr r3, =FRL_SanitizeItemId + 1
    bl 7f
    lsls r0, r0, #16
    lsrs r0, r0, #16
    movs r1, #0x2C                   @ sizeof(struct Item) (CFRU's table, as the game's own function reads it)
    muls r0, r1
    ldr r1, =FRL_ITEMS + 0x24        @ .battleUseFunc
    adds r0, r0, r1
    ldr r0, [r0]
    cmp r0, #0
    beq 9f                           @ no battle use: the game's NULL
    ldr r1, =FRL_BattleUseFunc_PokeBallEtc + 1
    cmp r0, r1
    bne 1f
    ldr r0, =link_entry_BALL + 1
    b 9f
1:  ldr r0, =link_entry_NOTNOW + 1
9:  pop {r4}
    pop {r1}
    bx r1
7:  bx r3

@ An item the joined battle can't take: the bag's own message, the item stays.
    .global link_entry_NOTNOW
    .thumb_func
link_entry_NOTNOW:                    @ r0 = the bag's task id
    ldr r2, =link_text_notnow
    b link_bag_message

@ DisplayItemMessageInBag(taskId, FONT_NORMAL, text, Task_ReturnToBagFromContextMenu), r0 = task id, r2 = the text.
link_bag_message:
    push {r4, lr}
    movs r1, #2
    ldr r3, =FRL_Task_ReturnToBagFromContextMenu + 1
    ldr r4, =FRL_DisplayItemMessageInBag + 1
    bl 8f
    pop {r4}
    pop {r0}
    bx r0
8:  bx r4

@ A Poke Ball (BattleUseFunc_PokeBallEtc's place): not in a trainer's battle; not while both wild Pokemon stand (their party HP:
@ the one thing both games keep up to date, so each game can say it for its own player before the ball leaves the bag); no
@ room for one more Pokemon (party and boxes); else the game's own steps, the bag closes, but the ball leaves the bag only as
@ it's thrown (BALLTHROW): both players' balls in one turn, the first one's catch ends the battle before the second is
@ thrown, and that one stays in its bag. The host's battle throws it at the one left (CFRU's GetCatchingBattler).
    .global link_entry_BALL
    .thumb_func
link_entry_BALL:
    push {r4, r5, lr}
    movs r4, r0
    ldr r0, =FRL_gBattleTypeFlags
    ldr r0, [r0]
    movs r1, #8                      @ BATTLE_TYPE_TRAINER
    tst r0, r1
    bne 5f
    movs r5, #0                      @ the wild Pokemon standing
    ldr r0, =FRL_gBattlerPartyIndexes + 2
    bl 6f
    ldr r0, =FRL_gBattlerPartyIndexes + 6
    bl 6f
    cmp r5, #1
    bhi 4f
    ldr r3, =FRL_IsPlayerPartyAndPokemonStorageFull + 1
    bl 7f
    cmp r0, #0
    bne 3f
    ldr r0, =FRL_gSpecialVar_ItemId  @ kept until it's thrown (BALLTHROW): the other player's ball may end the battle first
    ldrh r0, [r0]
    ldr r1, =FRL_RAM
    strh r0, [r1, #frl_ball]
    ldr r3, =FRL_Bag_BeginCloseWin0Animation + 1
    bl 7f
    movs r0, r4
    ldr r3, =FRL_ItemMenu_StartFadeToExitCallback + 1
    bl 7f
    b 9f
3:  ldr r2, =link_text_full
    b 2f
4:  ldr r2, =link_text_twofoes
    b 2f
5:  ldr r2, =link_text_notnow
2:  movs r0, r4
    bl link_bag_message
9:  pop {r4, r5}
    pop {r0}
    bx r0
@ r0 = &gBattlerPartyIndexes[the foe]: r5 + 1 when gEnemyParty[that].hp isn't 0.
6:  ldrh r0, [r0]
    movs r1, #100
    muls r0, r1
    ldr r1, =FRL_gEnemyParty + 0x56
    adds r0, r0, r1
    ldrh r0, [r0]
    cmp r0, #0
    beq 1f
    adds r5, #1
1:  bx lr
7:  bx r3

@ The player's own controller's BALLTHROWANIM (sPlayerBufferCommands' entry; each game's own battler: the host's 0, the
@ partner's 2): this game's ball is thrown, it leaves the bag now. Then the game's own PlayerHandleBallThrowAnim.
    .global link_entry_BALLTHROW
    .thumb_func
link_entry_BALLTHROW:
    push {lr}
    ldr r1, =FRL_RAM
    ldrh r0, [r1, #frl_ball]
    cmp r0, #0
    beq 1f
    movs r2, #0
    strh r2, [r1, #frl_ball]
    movs r1, #1
    ldr r3, =FRL_RemoveBagItem + 1
    bl 7f
1:  pop {r0}
    mov lr, r0
    ldr r3, =FRL_PlayerHandleBallThrowAnim + 1
7:  bx r3

@ The partner's DRAWTRAINERPIC for the AI trainers (the link opponent's table entry, a trainer battle): CFRU's opponent
@ one, the trainer's own picture (gTrainerBattleOpponent_A, the host's trainer), not a link player's. Its end then the
@ link opponent's (CompleteOnBattlerSpriteCallbackDummy -> LinkOpponentBufferExecCompleted), not the AI's.
    .global link_entry_TRAINERPIC
    .thumb_func
link_entry_TRAINERPIC:
    push {lr}
    bl link_trainer_swap
    ldr r3, =FRL_OpponentHandleDrawTrainerPic + 1
    bl 7f
    bl link_trainer_swap
    ldr r0, =FRL_gActiveBattler
    ldrb r0, [r0]
    lsls r0, r0, #2
    ldr r1, =FRL_gBattlerControllerFuncs
    ldr r2, =FRL_LINKOPP_COMPLETE_ON_SPRITE + 1
    str r2, [r1, r0]
    bl link_trainer_one
    pop {r0}
    bx r0
7:  bx r3

@ The host's (the AI's own opponent controller): CFRU's, then one picture for one trainer.
    .global link_entry_TRAINERPIC_HOST
    .thumb_func
link_entry_TRAINERPIC_HOST:
    push {lr}
    bl link_trainer_swap
    ldr r3, =FRL_OpponentHandleDrawTrainerPic + 1
    bl 8f
    bl link_trainer_swap
    bl link_trainer_one
    pop {r0}
    bx r0
8:  bx r3

@ Two trainers (RAM+0x0C 2): the right AI player (battler 3) is trainer B's - its picture drawn with A and B swapped
@ for the call (CFRU's LoadCorrectTrainerPicId takes A's without TWO_OPPONENTS in the flags), then back.
link_trainer_swap:
    ldr r0, =FRL_RAM + 0x0C
    ldrb r0, [r0]
    cmp r0, #2
    bne 9f
    ldr r0, =FRL_gActiveBattler
    ldrb r0, [r0]
    cmp r0, #3
    bne 9f
    ldr r0, =FRL_gTrainerBattleOpponent_A
    ldr r1, =FRL_TRAINER_B
    ldrh r2, [r0]
    ldrh r3, [r1]
    strh r3, [r0]
    strh r2, [r1]
9:  bx lr

@ One trainer for both AI players (RAM+0x0C 1): one picture, centred - the left one's (battler 1) at x 176, where a
@ single trainer stands, the right one's (battler 3) hidden.
link_trainer_one:
    ldr r0, =FRL_RAM + 0x0C
    ldrb r0, [r0]
    cmp r0, #1
    bne 9f
    ldr r0, =FRL_gActiveBattler
    ldrb r0, [r0]
    ldr r1, =FRL_gBattlerSpriteIds
    ldrb r1, [r1, r0]
    movs r2, #0x44
    muls r1, r2
    ldr r2, =FRL_gSprites
    adds r1, r1, r2
    cmp r0, #1
    bne 1f
    movs r2, #176
    strh r2, [r1, #0x20]                @ pos1.x
    b 9f
1:  cmp r0, #3
    bne 9f
    adds r1, #0x3E
    ldrb r2, [r1]
    movs r3, #4                         @ invisible
    orrs r2, r3
    strb r2, [r1]
9:  bx lr

@ Who threw the ball: the battler whose action this is (gBattlerByTurnOrder[gCurrentTurnActionNumber]; not gBattlerAttacker,
@ which the catch's EXP and level-ups leave on another battler). r0 = 0 the host's, 2 the partner's.
link_thrower:
    ldr r0, =FRL_gCurrentTurnActionNumber
    ldrb r0, [r0]
    ldr r1, =FRL_gBattlerByTurnOrder
    ldrb r0, [r1, r0]
    bx lr

@ CFRU's trysetcaughtmondexflags' table entry: the partner's catch is its own game's - its Pokedex, its "registered" screen, its
@ nickname - after the battle: here straight on to the catch's end (no question on the host's screen). The host's own is CFRU's.
    .global link_entry_CATCH_DEX
    .thumb_func
link_entry_CATCH_DEX:
    push {lr}
    bl link_thrower
    pop {r1}
    mov lr, r1
    cmp r0, #0
    beq 1f
    ldr r0, =FRL_gBattlescriptCurrInstr
    ldr r1, =link_script_partner_caught
    str r1, [r0]
    bx lr
1:  ldr r3, =FRL_CFRU_TRYSETCAUGHTMONDEXFLAGS
    bx r3

@ CFRU's givecaughtmon's table entry: the caught foe (gEnemyParty[gBattlerPartyIndexes[gBattlerTarget]], the one the ball hit, with
@ the nickname the host gave it) and who threw it (1 the host, 2 the partner) into the bridge's RAM instead of the party or a box
@ of the battle's party, which the battle's end takes back; the thrower's own game gives it to itself after the battle. Then the
@ catch's end for both games (link_script_caught).
    .global link_entry_CATCH_GIVE
    .thumb_func
link_entry_CATCH_GIVE:
    push {r4, r5, lr}
    ldr r0, =FRL_gBattlerTarget
    ldrb r0, [r0]
    lsls r0, r0, #1
    ldr r1, =FRL_gBattlerPartyIndexes
    ldrh r0, [r1, r0]
    movs r1, #100
    muls r0, r1
    ldr r1, =FRL_gEnemyParty
    adds r4, r0, r1
    ldr r5, =FRL_RAM + 0x24
    movs r2, #0
1:  ldrb r3, [r4, r2]
    strb r3, [r5, r2]
    adds r2, #1
    cmp r2, #100
    blt 1b
    bl link_thrower
    movs r1, #1
    cmp r0, #0
    beq 2f
    movs r1, #2
2:  ldr r0, =FRL_RAM + 0x20
    strb r1, [r0]
    ldr r0, =FRL_gBattlescriptCurrInstr
    ldr r1, =link_script_caught
    str r1, [r0]
    pop {r4, r5}
    pop {r0}
    bx r0

@ The test build's count of the AI's action choices (RAM + 8), then CFRU's own AI_TrySwitchOrUseItem.
    .global link_entry_DBGAI
    .thumb_func
link_entry_DBGAI:
    ldr r0, =FRL_RAM
    ldrb r1, [r0, #8]
    adds r1, #1
    strb r1, [r0, #8]
    ldr r0, =0x08A1AB4B
    bx r0

    .global link_entry_DBG18
    .thumb_func
link_entry_DBG18:
    ldr r0, =FRL_RAM
    ldrb r1, [r0, #9]
    adds r1, #1
    strb r1, [r0, #9]
    ldr r0, =0x08038595
    bx r0

    .pool

@ The battle scripts: the partner's catch (givecaughtmon alone), and the end of every catch: setbyte gBattleOutcome,
@ B_OUTCOME_CAUGHT; endlinkbattle (the other game ends with the same outcome); finishturn.
link_script_partner_caught:
    .byte 0xF0
link_script_caught:
    .byte 0x2E
    .byte (FRL_gBattleOutcome & 0xFF), ((FRL_gBattleOutcome >> 8) & 0xFF), ((FRL_gBattleOutcome >> 16) & 0xFF), ((FRL_gBattleOutcome >> 24) & 0xFF)
    .byte 7
    .byte 0x57
    .byte 0xF7

@ The texts (the game's charset: A = BB, a = D5, space 00, e acute 1B, ! AB, : F0; FC 09 = wait for a key, FF the end).
@ "Pas maintenant !"
link_text_notnow:
    .byte 0xCA, 0xD5, 0xE7, 0x00, 0xE1, 0xD5, 0xDD, 0xE2, 0xE8, 0xD9, 0xE2, 0xD5, 0xE2, 0xE8, 0x00, 0xAB, 0xFC, 0x09, 0xFF
@ "Deux Pokémon : impossible de viser !"
link_text_twofoes:
    .byte 0xBE, 0xD9, 0xE9, 0xEC, 0x00, 0xCA, 0xE3, 0xDF, 0x1B, 0xE1, 0xE3, 0xE2, 0x00, 0xF0, 0x00, 0xDD, 0xE1, 0xE4, 0xE3, 0xE7
    .byte 0xE7, 0xDD, 0xD6, 0xE0, 0xD9, 0x00, 0xD8, 0xD9, 0x00, 0xEA, 0xDD, 0xE7, 0xD9, 0xE6, 0x00, 0xAB, 0xFC, 0x09, 0xFF
@ "Plus de place !"
link_text_full:
    .byte 0xCA, 0xE0, 0xE9, 0xE7, 0x00, 0xD8, 0xD9, 0x00, 0xE4, 0xE0, 0xD5, 0xD7, 0xD9, 0x00, 0xAB, 0xFC, 0x09, 0xFF
    .align 2

@ After a joined battle, the partner's own Pokemon that levelled up in the host's battle learn their moves in their own
@ game (pd_coop_fr_link.inc: ub_grow_step): VAR_0x8004 the party slot, VAR_0x8006 the new move, VAR_0x8007 the one
@ forgotten. LEARNED: a free slot, learned. ASK: four moves - forget one (the move deleter's summary screen) or not
@ (VAR_0x8005: the slot, 4 not learned). FORGOT: the one forgotten and the one learned.
    .global link_script_grow_learned
link_script_grow_learned:
    .byte 0x69                          @ lockall
    .byte 0x7F, 0, 0x04, 0x80           @ bufferpartymonnick STR_VAR_1, VAR_0x8004
    .byte 0x82, 1, 0x06, 0x80           @ buffermovename STR_VAR_2, VAR_0x8006
    .byte 0x67                          @ message
    .4byte link_text_learned
    .byte 0x66                          @ waitmessage
    .byte 0x31, 0x01, 0x01, 0x32        @ playfanfare MUS_LEVEL_UP, waitfanfare
    .byte 0x6D, 0x6B, 0x02              @ waitbuttonpress, releaseall, end

    .global link_script_grow_ask
link_script_grow_ask:
    .byte 0x69
    .byte 0x7F, 0, 0x04, 0x80
    .byte 0x82, 1, 0x06, 0x80
    .byte 0x67
    .4byte link_text_ask
    .byte 0x66
    .byte 0x6E, 20, 8                   @ yesnobox
    .byte 0x21, 0x0D, 0x80, 0, 0        @ compare VAR_RESULT, NO
    .byte 0x06, 1                       @ goto_if_eq
    .4byte link_script_grow_not
    .byte 0x97, 1                       @ fadescreen FADE_TO_BLACK
    .byte 0x23                          @ callnative SelectMoveDeleterMove (the summary screen: VAR_0x8005)
    .4byte FRL_SelectMoveDeleterMove + 1
    .byte 0x97, 0                       @ fadescreen FADE_FROM_BLACK
    .byte 0x21, 0x05, 0x80, 4, 0        @ compare VAR_0x8005, MAX_MON_MOVES
    .byte 0x06, 1
    .4byte link_script_grow_not
    .byte 0x6B, 0x02
link_script_grow_not:
    .byte 0x67
    .4byte link_text_not
    .byte 0x66, 0x6D
    .byte 0x16, 0x05, 0x80, 4, 0        @ setvar VAR_0x8005, MAX_MON_MOVES
    .byte 0x6B, 0x02

    .global link_script_grow_forgot
link_script_grow_forgot:
    .byte 0x69
    .byte 0x7F, 0, 0x04, 0x80
    .byte 0x82, 1, 0x06, 0x80
    .byte 0x82, 2, 0x07, 0x80           @ buffermovename STR_VAR_3, VAR_0x8007
    .byte 0x67
    .4byte link_text_forgot
    .byte 0x66, 0x31, 0x01, 0x01, 0x32, 0x6D, 0x6B, 0x02

link_text_learned:
    .frtext "{1} a appris\n{2} !"
link_text_ask:
    .frtext "{1} veut apprendre\n{2}.\pMais {1} connaît déjà\nquatre capacités.\pOublier une capacité pour\napprendre {2} ?"
link_text_not:
    .frtext "{1} n'a pas appris\n{2}."
link_text_forgot:
    .frtext "1, 2 et… Tadaaa !\p{1} a oublié\n{3}.\pEt…\p{1} a appris\n{2} !"

@ An empty message (a joined wild battle's end: no "Joueur a battu AI et AI !").
    .global link_text_empty
link_text_empty:
    .byte 0xFF

@ After a joined trainer battle won, each game's own prize (pd_coop_fr_link.inc: ub_prize): STR_VAR_1 the amount.
    .global link_script_prize
link_script_prize:
    .byte 0x69, 0x68                    @ lockall, closemessage
    .byte 0x67
    .4byte link_text_prize
    .byte 0x66
    .byte 0x31, 0x01, 0x01, 0x32        @ playfanfare, waitfanfare (the level-up jingle)
    .byte 0x6D, 0x6B, 0x02
link_text_prize:
    .frtext "{0} reçoit\n{1}¥ pour sa victoire !"

@ A joined trainer battle lost (the link text named "Joueur" and the AI players).
    .global link_text_lost_one
link_text_lost_one:
    .frtext "Tu as perdu contre\n{$1C} {$1D}…"
    .global link_text_lost_two
link_text_lost_two:
    .frtext "Tu as perdu contre\n{$1C} {$1D} et\l{$2E} {$2F}…"

@ After a joined battle lost: what the white-out took (STR_VAR_1), told as the battle would have told it.
    .global link_script_paid
link_script_paid:
    .byte 0x69, 0x68, 0x67              @ lockall, closemessage (a box left open by the white-out's own), message
    .4byte link_text_paid
    .byte 0x66, 0x6D, 0x6B, 0x02
    .global link_script_panic
link_script_panic:
    .byte 0x69, 0x68, 0x67              @ lockall, closemessage (a box left open by the white-out's own), message
    .4byte link_text_panic
    .byte 0x66, 0x6D, 0x6B, 0x02
link_text_paid:
    .frtext "{0} a donné\n{1}¥ au gagnant…"
link_text_panic:
    .frtext "{0} a perdu\n{1}¥ dans la panique…"

@ A duel's end (the link texts named "Joueur"): won, lost.
    .global link_text_duel_won
link_text_duel_won:
    .frtext "Tu as battu\n{$20} !"
    .global link_text_duel_lost
link_text_duel_lost:
    .frtext "Tu as perdu contre\n{$20}…"

@ The host's catch on the partner's screen: the data goes to the host's Pokedex, not the partner's.
    .global link_text_dex_host
link_text_dex_host:
    .frtext "Données de {$3A} ajoutées\nau Pokédex de {$1F}.\p"
