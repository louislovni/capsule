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
    ldr r0, =FRL_gBattlerControllerFuncs
    lsls r1, r4, #2
    ldr r2, =FRL_OpponentBufferRunCommand + 1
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

    .pool
