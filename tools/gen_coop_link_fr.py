#!/usr/bin/env python3
"""Generates Engine/gba/pd_coop_fr_link_gen.h: the Unbound co-op link bridge (Engine/gba/coop_link_fr.s) assembled at
FRL_CODE, its hooks and the game's addresses, from pret/pokefirered built byte for byte (English FireRed 1.0) and an
Unbound ROM (the hooked functions' first 8 bytes, checked when the bridge goes in).

  python3 tools/gen_coop_link_fr.py pokefirered.elf unbound.gba

Needs arm-none-eabi-as / ld / objcopy / nm."""
import os
import re, subprocess, sys, tempfile, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ASM = os.path.join(HERE, "..", "Engine", "gba", "coop_link_fr.s")
OUT = os.path.join(HERE, "..", "Engine", "gba", "pd_coop_fr_link_gen.h")
CODE = 0x09FF7000          # the ROM's free tail (0x09FF60AC..0x0A000000 is 0xFF in Unbound 2.1)
RAM = 0x0203F800           # newlib malloc's arena header (the game never calls it): zero in all of Unbound's play we sampled

DATA = ["gBlockRecvBuffer", "gBlockReceivedStatus", "gReceivedRemoteLinkPlayers", "gBattleTypeFlags", "gLinkPlayers",
        "gLocalLinkPlayer", "gLinkStatus", "gLinkType", "gBattleCommunication", "gMain", "gBattlerControllerFuncs",
        "gPlayerParty", "gPlayerPartyCount", "gEnemyParty", "gTrainerBattleOpponent_A", "gSaveBlock2Ptr", "gBattleOutcome",
        "gLinkCallback", "gWirelessCommType", "gSavedLinkPlayerCount", "gBattleStruct", "gBattleControllerExecFlags",
        "gBattleMainFunc", "gBattlerPositions", "gBattlerPartyIndexes", "gActiveBattler", "gBattleBufferA", "gBattlescriptCurrInstr", "gLeveledUpInBattle", "gSpecialVar_ItemId",
        "gBattlerTarget", "gBattlerByTurnOrder", "gCurrentTurnActionNumber", "gTasks", "gPlayerAvatar", "gSpecialVar_0x8004",
        "gSpecialVar_0x8005", "gMoveToLearn", "gCB2_AfterEvolution", "gBattlerSpriteIds", "gSprites", "gStringVar1",
        "gSaveBlock1Ptr"]
FUNCS = ["CB2_PreInitMultiBattle", "CB2_HandleStartMultiBattle", "CB2_InitBattle", "SetControllerToOpponent",
         "SetMainCallback2", "CleanupOverworldWindowsAndTilemaps", "SaveLinkPlayers", "PlayBattleBGM", "CB2_EndWildBattle",
         "CB2_EndTrainerBattle", "CB2_Overworld", "BattleMainCB2", "ArePlayerFieldControlsLocked", "OpponentBufferRunCommand", "PrepareBufferDataTransferLink", "LinkOpponentBufferRunCommand", "Cmd_drawlvlupbox", "Cmd_handlelearnnewmove", "SanitizeItemId", "BattleUseFunc_PokeBallEtc",
         "Task_ReturnToBagFromContextMenu", "DisplayItemMessageInBag", "IsPlayerPartyAndPokemonStorageFull", "RemoveBagItem", "PlayerHandleBallThrowAnim",
         "Bag_BeginCloseWin0Animation", "ItemMenu_StartFadeToExitCallback", "GiveMonToPlayer",
         "CreateTasksForSendRecvLinkBuffers", "Task_HandleSendLinkBuffersData", "Random",
         "ChooseWildMonIndex_Land", "ChooseWildMonIndex_WaterRock", "ChooseWildMonIndex_Fishing",
         "OpponentHandleDrawTrainerPic", "FlagClear", "DoStandardWildBattle",
         "SelectMoveDeleterMove", "MonTryLearningNewMove", "GetEvolutionTargetSpecies", "BeginEvolutionScene",
         "SetMonMoveSlot", "ScriptContext_SetupScript", "CB2_ReturnToField", "VarGet", "VarSet", "AddMoney", "GetMoney",
         "ConvertIntToDecimalStringN"]
HOOKS = [("SENDBLOCK", "SendBlock"), ("ISLINKTASKFINISHED", "IsLinkTaskFinished"), ("GETMULTIPLAYERID", "GetMultiplayerId"),
         ("HANDLELINKCONNECTION", "HandleLinkConnection"), ("OPENLINK", "OpenLink"), ("CLOSELINK", "CloseLink"),
         ("CLOSELINK", "SetCloseLinkCallback"), ("OPPDONE", "OpponentBufferExecCompleted"), ("LINKOPPDONE", "LinkOpponentBufferExecCompleted"),
         ("GETBATTLEFUNC", "ItemId_GetBattleFunc")]


def nm(elf):
    syms = {}
    for line in subprocess.run(["arm-none-eabi-nm", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = line.split()
        if len(p) == 3:
            syms.setdefault(p[2], int(p[0], 16))
    return syms


# FireRed's French charset for the bridge's own texts (`.frtext "..."` in coop_link_fr.s): \n \l \p line, scroll and page
# breaks, {0} the player's name, {1} {2} {3} the script's STR_VAR_1-3, {$1C} a battle text's placeholder; 0xFF ends it.
FR_CHARS = {" ": 0x00, "à": 0x16, "ç": 0x19, "è": 0x1A, "é": 0x1B, "ê": 0x1C, "î": 0x20, "ô": 0x24, "!": 0xAB, "?": 0xAC,
            ".": 0xAD, "-": 0xAE, "…": 0xB0, "'": 0xB4, ",": 0xB8, ":": 0xF0, "¥": 0xB7}
FR_CHARS.update({chr(48 + i): 0xA1 + i for i in range(10)})
FR_CHARS.update({chr(65 + i): 0xBB + i for i in range(26)})
FR_CHARS.update({chr(97 + i): 0xD5 + i for i in range(26)})


def frtext(t):
    out, i = [], 0
    while i < len(t):
        if t[i] == "\\":
            out.append({"n": 0xFE, "l": 0xFA, "p": 0xFB}[t[i + 1]])
            i += 2
        elif t[i] == "{" and t[i + 1] == "$":  # {$1C}: a battle text's placeholder (FD 1C)
            out += [0xFD, int(t[i + 2:i + 4], 16)]
            i += 5
        elif t[i] == "{":  # {0} the player's name, {1}-{3} STR_VAR_1-3
            out += [0xFD, 1 + int(t[i + 1])]
            i += 3
        else:
            out.append(FR_CHARS[t[i]])
            i += 1
    return out + [0xFF]


def main(elf, rom_path):
    syms, rom = nm(elf), open(rom_path, "rb").read()
    addr = {n: syms[n] & ~1 for n in DATA + FUNCS + [f for _, f in HOOKS]}
    # Unbound's own (CFRU) addresses the code needs, read where the game keeps them: gItems (ItemId_GetBattleFunc's literal)
    # and CFRU's trysetcaughtmondexflags (the battle script command table's entry 0xF1)
    rom32 = lambda a: int.from_bytes(rom[a - 0x08000000:a - 0x08000000 + 4], "little")
    cfru = {"ITEMS": rom32(0x0809AA88), "CFRU_TRYSETCAUGHTMONDEXFLAGS": rom32(0x0899FFFC + 0xF1 * 4),
            # the link opponent's command table (sLinkOpponentBufferCommands) and its DRAWTRAINERPIC entry, and that
            # controller's CompleteOnBattlerSpriteCallbackDummy (a static name FireRed has seven of)
            "LINKOPP_COMMANDS": 0x08250B20, "LINKOPP_DRAWTRAINERPIC": rom32(0x08250B20 + 7 * 4),
            "LINKOPP_COMPLETE_ON_SPRITE": 0x0803A6D4,
            # the opponent controller's (sOpponentBufferCommands) DRAWTRAINERPIC entry
            "TRAINER_B": 0x03000F5C,  # gTrainerBattleOpponent_B (ExtensionState + 0x34)
            "OPP_COMMANDS": 0x08250A34, "OPP_DRAWTRAINERPIC": rom32(0x08250A34 + 7 * 4),
            # the player's own controller's (sPlayerBufferCommands) BALLTHROWANIM entry
            "PLAYER_COMMANDS": 0x0825089C, "PLAYER_BALLTHROWANIM": rom32(0x0825089C + 13 * 4)}
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "a.s")
        with open(src, "w") as f:
            f.write(".set FRL_RAM, 0x%08X\n" % RAM)
            for n, v in cfru.items():
                f.write(".set FRL_%s, 0x%08X\n" % (n, v))
            for n in DATA + FUNCS:
                f.write(".set FRL_%s, 0x%08X\n" % (n, addr[n]))
            f.write(re.sub(r'\.frtext\s+"(.*)"', lambda m: ".byte " + ", ".join("0x%02X" % b for b in frtext(m.group(1))),
                           open(ASM).read()))
        subprocess.run(["arm-none-eabi-as", "-mthumb", "-o", d + "/a.o", src], check=True)
        subprocess.run(["arm-none-eabi-ld", "-Ttext=0x%08X" % CODE, "-o", d + "/a.elf", d + "/a.o"], check=True)
        subprocess.run(["arm-none-eabi-objcopy", "-O", "binary", d + "/a.elf", d + "/a.bin"], check=True)
        code, entries = open(d + "/a.bin", "rb").read(), nm(d + "/a.elf")
    free = rom[CODE - 0x08000000:CODE - 0x08000000 + len(code)]
    if free != b"\xff" * len(code):
        sys.exit("the code area isn't free in this ROM")
    L = ["// Generated by tools/gen_coop_link_fr.py from pret/pokefirered (English FireRed 1.0) and Unbound 2.1 - don't edit.",
         "// The Unbound co-op link bridge (coop_link_fr.s), its hooks and the game's addresses (Engine/gba/COOP_UNBOUND.md).",
         "#pragma once", "#include <stdint.h>", "",
         "#define FRL_CODE 0x%08Xu" % CODE, "#define FRL_RAM 0x%08Xu" % RAM,
         "#define FRL_CODE_FREE_CRC 0x%08Xu   // the area's CRC-32 before the code goes in (0xFF bytes)" % zlib.crc32(free)]
    for n in DATA + FUNCS:
        L.append("#define FRL_%s 0x%08Xu" % (n, addr[n]))
    L.append("static const uint8_t FRL_CODE_BYTES[%d] = {" % len(code))
    for i in range(0, len(code), 16):
        L.append("  " + ", ".join("0x%02X" % b for b in code[i:i + 16]) + ",")
    L.append("};")
    L.append("// The hooks: the function, its first 8 bytes in Unbound, our entry (Thumb bit set).")
    L.append("static const struct { const char *name; uint32_t fn, orig0, orig1, entry; } FRL_HOOKS[] = {")
    for entry, fn in HOOKS:
        o = addr[fn] - 0x08000000
        if addr[fn] & 3:
            sys.exit(fn + " isn't 4-aligned")
        L.append('  {"%s", 0x%08Xu, 0x%08Xu, 0x%08Xu, 0x%08Xu},' % (fn, addr[fn], int.from_bytes(rom[o:o + 4], "little"),
                 int.from_bytes(rom[o + 4:o + 8], "little"), entries["link_entry_" + entry] | 1))
    L.append("};")
    for n, v in cfru.items():
        L.append("#define FRL_%s 0x%08Xu  /* Unbound's own */" % (n, v))
    for e in ("LVLBOX", "LEARN", "CATCH_DEX", "CATCH_GIVE", "TRAINERPIC", "TRAINERPIC_HOST", "BALLTHROW"):
        L.append("#define FRL_ENTRY_%s 0x%08Xu" % (e, entries["link_entry_" + e] | 1))
    for sc in ("GROW_LEARNED", "GROW_ASK", "GROW_FORGOT", "PRIZE", "PAID", "PANIC"):
        L.append("#define FRL_SCRIPT_%s 0x%08Xu" % (sc, entries["link_script_" + sc.lower()]))
    for t in ("EMPTY", "LOST_ONE", "LOST_TWO", "DUEL_WON", "DUEL_LOST", "DEX_HOST"):
        L.append("#define FRL_TEXT_%s 0x%08Xu" % (t, entries["link_text_" + t.lower()]))
    L.append("#define FRL_ENTRY_DBG18 0x%08Xu" % (entries["link_entry_DBG18"] | 1))
    L.append("#define FRL_ENTRY_DBGAI 0x%08Xu" % (entries["link_entry_DBGAI"] | 1))
    open(OUT, "w").write("\n".join(L) + "\n")
    print("wrote", OUT, len(code), "bytes of code")


if __name__ == "__main__":
    main(*sys.argv[1:3])
