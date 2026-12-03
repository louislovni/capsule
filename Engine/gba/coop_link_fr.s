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
