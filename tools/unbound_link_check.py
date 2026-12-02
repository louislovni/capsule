#!/usr/bin/env python3
"""Co-op joined battles on Unbound (Engine/gba/COOP_UNBOUND.md), step 0: which FireRed functions the link bridge would
hook or call are still FireRed's own in an Unbound ROM (their first 32 bytes the same as English FireRed 1.0's), and
the free ROM tail the bridge's Thumb code can go in.

  python3 tools/unbound_link_check.py pokefirered.elf pokefirered.gba unbound.gba

pokefirered.elf / .gba: pret/pokefirered built byte for byte (`make firered`, SHA-1 41cb23d8...). Reads the ROMs only."""
import subprocess, sys

FUNCS = """SendBlock IsLinkTaskFinished GetMultiplayerId HandleLinkConnection HasLinkErrorOccurred OpenLink CloseLink
SetCloseLinkCallback GetBlockReceivedStatus ResetBlockReceivedFlags SaveLinkPlayers GetLinkPlayerCount
InitLinkBtlControllers SetControllerToLinkOpponent SetControllerToLinkPartner SetControllerToOpponent SetControllerToPlayer
LinkOpponentBufferRunCommand LinkPartnerBufferRunCommand PrepareBufferDataTransferLink Task_HandleSendLinkBuffersData
Task_HandleCopyReceivedLinkBuffersData MarkBattlerReceivedLinkData MarkBattlerForControllerExec
CB2_InitBattle CB2_InitBattleInternal CB2_HandleStartBattle CB2_HandleStartMultiBattle LinkBattleComputeBattleTypeFlags
BattleMainCB1 BattleMainCB2 BeginBattleIntro HandleEndTurn_FinishBattle CB2_EndLinkBattle EndLinkBattleInSteps
FreeResetData_ReturnToOvOrDoEvolutions CB2_EndWildBattle CB2_EndTrainerBattle CreateNPCTrainerParty StartWildBattle
DoStandardWildBattle TryRunFromBattle Cmd_getexp Cmd_givecaughtmon SetMainCallback2 CleanupOverworldWindowsAndTilemaps
PlayBattleBGM ArePlayerFieldControlsLocked""".split()


def main(elf, fr_path, ub_path):
    syms = {}
    for line in subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = line.split()
        if len(p) == 3:
            syms.setdefault(p[2], int(p[0], 16))
    fr, ub = open(fr_path, "rb").read(), open(ub_path, "rb").read()
    for name in FUNCS:
        a = syms.get(name)
        if a is None:
            print("%-40s (not in the ELF)" % name)
            continue
        o = (a & ~1) - 0x08000000
        same = fr[o:o + 32] == ub[o:o + 32]
        hook = ub[o:o + 4] in (bytes.fromhex("004b1847"), bytes.fromhex("00490847"), bytes.fromhex("00480047"))
        print("%-40s %08X %s" % (name, a & ~1, "FireRed's" if same else "CFRU hook" if hook else "CHANGED"))
    run, best = 0, (0, 0)
    for j in range(len(ub) - 1, max(0, len(ub) - 0x400000), -1):
        if ub[j] == 0xFF:
            run += 1
        else:
            best = max(best, (run, j + 1))
            run = 0
    print("free ROM: 0x%X bytes at 0x%08X" % (best[0], best[1] + 0x08000000))


if __name__ == "__main__":
    main(*sys.argv[1:4])
