#!/usr/bin/env python3
"""Writes Engine/dsdata/items_gen.h: each map header's items still to find in Platinum and HeartGold / SoulSilver - its
item balls (an object with the item-ball script 7000 + n, its hide flag set once taken) and its hidden items (a bg event
with the script 8000 + n: the n-th entry of the game's hidden-item table, its flag 730 + index in Platinum, 800 + index
in HeartGold / SoulSilver, as pret's pokeplatinum and pokeheartgold have them).
  tools/gen_ds_items.py PLATINUM.nds SOULSILVER.nds BLACK.nds BLACK2.nds > Engine/dsdata/items_gen.h
The data is the same in every language and in HeartGold: one table per game, by map header."""
import struct, sys


class NDS:
    def __init__(s, path):
        s.d = d = open(path, 'rb').read()
        fnt, _, fat, fatsz = struct.unpack_from('<IIII', d, 0x40)
        s.fat = [struct.unpack_from('<II', d, fat + 8 * i) for i in range(fatsz // 8)]
        s.files = {}

        def walk(dirid, path):
            off, first, _ = struct.unpack_from('<IHH', d, fnt + 8 * (dirid & 0xFFF))
            p, fid = fnt + off, first
            while d[p]:
                b = d[p]; p += 1
                name = d[p:p + (b & 0x7F)].decode('latin1'); p += b & 0x7F
                if b & 0x80:
                    sub, = struct.unpack_from('<H', d, p); p += 2
                    walk(sub, path + name + '/')
                else:
                    s.files[path + name] = fid; fid += 1
        walk(0xF000, '')

    def file(s, name):
        a, b = s.fat[s.files[name]]
        return s.d[a:b]

    def arm9(s):
        a, = struct.unpack_from('<I', s.d, 0x20)
        n, = struct.unpack_from('<I', s.d, 0x2C)
        raw = s.d[a:a + n]
        try:
            return blz(raw)
        except Exception:
            return raw


def blz(data):
    """The NDS ARM9's bottom-up LZ (its last 8 bytes say how)."""
    info, extra = struct.unpack_from('<II', data, len(data) - 8)
    if extra == 0:
        return data
    hdr, enc = info >> 24, info & 0xFFFFFF
    out = bytearray(data) + bytearray(extra)
    src, dst, start = len(data) - hdr, len(out), len(data) - enc
    while src > start:
        src -= 1
        flags = data[src]
        for _ in range(8):
            if src <= start:
                break
            if flags & 0x80:
                src -= 2
                v = data[src] | data[src + 1] << 8
                disp, n = (v & 0xFFF) + 3, (v >> 12) + 3
                for _ in range(n):
                    dst -= 1
                    out[dst] = out[dst + disp]
            else:
                src -= 1; dst -= 1
                out[dst] = data[src]
            flags = (flags << 1) & 0xFF
    return bytes(out)


def narc(data):
    p = 0x10
    sz, n = struct.unpack_from('<IH', data, p + 4)
    ents = [struct.unpack_from('<II', data, p + 12 + 8 * i) for i in range(n)]
    p += sz
    p += struct.unpack_from('<I', data, p + 4)[0]
    base = p + 8
    return [data[base + a:base + b] for a, b in ents]


def entries(d):
    out, p = [], 0
    while p + 4 <= len(d):
        v, = struct.unpack_from('<I', d, p)
        if v & 0xFFFF == 0xFD13:
            break
        out.append(p + 4 + v)
        p += 4
    return out


def events(d):
    nb, = struct.unpack_from('<I', d, 0)
    bg = [struct.unpack_from('<HH', d, 4 + 20 * i) for i in range(nb)]
    p = 4 + 20 * nb
    no, = struct.unpack_from('<I', d, p)
    ob = [struct.unpack_from('<16H', d, p + 4 + 32 * i) for i in range(no)]
    return bg, ob


def headers(arm9, nevents, nscripts, events_at, scripts_at):
    """The map header table: 24-byte entries whose scripts (+4 / +6) and events (events_at) are files that exist. Each
    header's events file and scripts file (scripts_at: Platinum's +4, HeartGold / SoulSilver's +6)."""
    def ok(b):
        scr, init = struct.unpack_from('<HH', arm9, b + 4)
        ev, = struct.unpack_from('<H', arm9, b + events_at)
        return scr < nscripts and init < nscripts and ev < nevents
    for o in range(0, len(arm9) - 24 * 300, 4):
        if all(ok(o + 24 * k) for k in range(300)):
            while o >= 24 and ok(o - 24):
                o -= 24
            n = 0
            while o + 24 * (n + 1) <= len(arm9) and ok(o + 24 * n):
                n += 1
            return [struct.unpack_from('<HH', arm9, o + 24 * k + events_at)[0:1] + struct.unpack_from('<H', arm9, o + 24 * k + scripts_at)
                    for k in range(n)]
    raise SystemExit('no map header table')


# Key items: lying about with the item-ball script, one is an event's (Platinum's Lunar Wing, hidden by its flag until
# then), not an item to pick up.
KEY4 = set(range(428, 485)) | set(range(501, 537))
KEY5 = set(range(428, 468)) | set(range(616, 639))


def walk_to_flag(d, at, op, limit, skip):
    """From a gift's call on: through the few commands that end its message (each opcode's size in skip: the message,
    waiting for it, closing it, letting the player go, setting a var) to a SetFlag - stopped by anything else (an End,
    a jump: what follows can be another script's)."""
    for _ in range(8):
        if at + 4 > len(d):
            return 0
        cmd, = struct.unpack_from('<H', d, at)
        if cmd == op:
            f, = struct.unpack_from('<H', d, at + 2)
            return f if 0x40 < f < limit else 0
        if cmd not in skip:
            return 0
        at += skip[cmd]
    return 0


# Gen 4's commands that close a gift's message (opcode: size): Platinum's message (0x2C + its u8), wait for A (0x31),
# close (0x34), release all (0x61), SetVar (0x28); HeartGold / SoulSilver's are 0x2D, 0x32, 0x35, 0x61, 0x29, and 0x2D5
# (+ a u8).
SKIP_PT = {0x2C: 3, 0x31: 2, 0x34: 2, 0x61: 2, 0x28: 6}
SKIP_JOHTO = {0x2D: 3, 0x32: 2, 0x35: 2, 0x61: 2, 0x29: 6, 0x2D5: 3}
# Black / White's (after the Pops of 0x8001 and 0x8000): its messages 0x3C (5 u16) and 0x3D (4 u16), wait (0x32),
# close (0x3E, 0x3F).
SKIP_UNOVA = {0x3C: 12, 0x3D: 10, 0x32: 2, 0x3E: 2, 0x3F: 2}


def set_flag(d, setvar_at, call, op, limit, after=(4,), before=(4,)):
    """The gift's own flag: a SetFlag right after the call that gives it, or right before the call or the item's SetVar
    (some set it first) - not one further on, which can be the next script's (a flag set long before the gift). An
    item kept for good (a TM / HM, a key item) goes by the bag instead (0): a flag set near it wasn't always its own.
    after / before: where the SetFlag starts from the call / the SetVar (Black / White push 0x8000 and 0x8001 around
    the call: 8 bytes each side)."""
    for j in [call + a for a in after] + [call - 4] + [setvar_at - b for b in before]:
        if 0 <= j and j + 4 <= len(d) and d[j] == op and d[j + 1] == 0:
            f, = struct.unpack_from('<H', d, j + 2)
            if 0x40 < f < limit:
                return f
    return 0


def gifts(d, setvar, give, unique, skip):
    """People's gifts in a map's script file: SetVar 0x8004 = item, then (within a few commands) the common script that
    gives it, and the SetFlag that marks it given (set_flag). A gift with no flag counts only for an item kept for good
    (a TM / HM, a key item): the bag then says whether it was given."""
    out, seen = [], set()
    head = bytes([setvar, 0, 4, 0x80])
    i = d.find(head)
    while i >= 0:
        item, = struct.unpack_from('<H', d, i + 4) if i + 6 <= len(d) else (0,)
        call = -1
        for c in give:
            j = d.find(struct.pack('<HH', 0x14, c), i + 6, i + 6 + 40)
            if j >= 0 and (call < 0 or j < call):
                call = j
        if 0 < item < 600 and call >= 0:
            flag = 0 if item in unique else set_flag(d, i, call, 0x1E, 2912) or walk_to_flag(d, call + 4, 0x1E, 2912, skip)
            if (flag or item in unique) and (item, flag) not in seen:
                seen.add((item, flag))
                out.append((item, flag, 2))
        i = d.find(head, i + 1)
    return out


def game(path, ev_file, scr_file, setvar, ball_file, hidden_sig, hidden_flag_base, events_at, scripts_at, give, unique):
    r = NDS(path)
    zones, scripts = narc(r.file(ev_file)), narc(r.file(scr_file))
    arm9 = r.arm9()
    # item balls: entry n of their script file sets 0x8008 = the item
    balls = []
    d = scripts[ball_file]
    for p in entries(d):
        cmd, var, item = struct.unpack_from('<HHH', d, p)
        balls.append(item if cmd == setvar and var == 0x8008 else 0)
    # hidden items: {u16 item, u8 quantity, u8 range, u16 pad, u16 index}, from the table's known start
    at = arm9.find(hidden_sig)
    if at < 0:
        raise SystemExit('no hidden item table')
    hidden = []
    while at + 8 <= len(arm9):
        item, qty, _, _, idx = struct.unpack_from('<HBBHH', arm9, at)
        if not (0 < item < 600 and 0 < qty < 100 and idx < 1000):
            break
        hidden.append((item, hidden_flag_base + idx))
        at += 8
    per_zone = {}
    for z, data in enumerate(zones):
        try:
            bg, ob = events(data)
        except struct.error:
            continue
        out = []
        for o in ob:
            script, flag = o[5], o[4]
            if 7000 <= script < 7000 + len(balls) and balls[script - 7000] and flag and balls[script - 7000] not in KEY4:
                out.append((balls[script - 7000], flag, 0))
        for script, kind in bg:
            if 8000 <= script < 8000 + len(hidden):
                item, flag = hidden[script - 8000]
                out.append((item, flag, 1))
        per_zone[z] = out
    hdr = headers(arm9, len(zones), len(scripts), events_at, scripts_at)
    return [per_zone.get(e, []) + gifts(scripts[s], setvar, give, unique, SKIP_PT if setvar == 0x28 else SKIP_JOHTO) for e, s in hdr]


def unova(path, ev_file, scr_file, ball_file):
    """Black / White (2): the map headers are a/0/1/2's 48-byte entries (scripts file at +6, events at +22). An
    events file: u32 size, u8 counts (bg, objects, warps, triggers), bg events of 0x14 bytes, objects of 0x24. Item
    balls: an object with script 7000 + n, entry n of ball_file (SetVar 0x800C = item), hidden by its flag; hidden
    items: a bg event with script 8000 + n, entry n of the next file (SetVar 0x8000 = item, 0x8002 = its flag).
    Gifts: SetVar 0x8000 = item, 0x8001 = quantity, then the std script that gives it (2805, 2806)."""
    r = NDS(path)
    zones, scripts = narc(r.file(ev_file)), narc(r.file(scr_file))
    hdr = narc(r.file('a/0/1/2'))[0]
    balls, hidden = [], []
    d = scripts[ball_file]
    for p in entries(d):
        if p + 8 > len(d):
            balls.append(0)
            continue
        cmd, var, item = struct.unpack_from('<HHH', d, p + 2)
        balls.append(item if cmd == 0x28 and var == 0x800C else 0)
    d = scripts[ball_file + 1]
    for p in entries(d):
        if p + 20 > len(d):
            hidden.append((0, 0))
            continue
        a = struct.unpack_from('<9H', d, p + 2)
        ok = a[0] == 0x2A and a[1] == 0x8000 and a[6] == 0x2A and a[7] == 0x8002
        hidden.append((a[2], a[8]) if ok else (0, 0))
    unique = set(range(328, 468)) | set(range(616, 639))
    table = []
    for k in range(len(hdr) // 48):
        scr, = struct.unpack_from('<H', hdr, 48 * k + 6)
        ev, = struct.unpack_from('<H', hdr, 48 * k + 22)
        out = []
        data = zones[ev] if ev < len(zones) else b''
        if len(data) >= 8:
            nb, no = data[4], data[5]
            for i in range(no):
                p = 8 + 0x14 * nb + 0x24 * i
                if p + 0x24 > len(data):
                    break
                flag, script = struct.unpack_from('<HH', data, p + 8)
                if 7000 <= script < 7000 + len(balls) and balls[script - 7000] and flag and balls[script - 7000] not in KEY5:
                    out.append((balls[script - 7000], flag, 0))
            for i in range(nb):
                script, kind = struct.unpack_from('<HH', data, 8 + 0x14 * i)
                if 8000 <= script < 8000 + len(hidden) and hidden[script - 8000][0]:
                    item, flag = hidden[script - 8000]
                    out.append((item, flag, 1))
        if scr < len(scripts) and scr not in (ball_file, ball_file + 1):
            out += gifts5(scripts[scr], unique)
        table.append(out)
    return table


def gifts5(d, unique):
    out, seen = [], set()
    head = bytes([0x2A, 0, 0, 0x80])
    i = d.find(head)
    while i >= 0:
        item, = struct.unpack_from('<H', d, i + 4) if i + 6 <= len(d) else (0,)
        call = -1
        for c in (0xAF5, 0xAF6):   # 2805 / 2806; 2807 is a found item's (its flag in 0x8002)
            j = d.find(struct.pack('<HH', 0x1C, c), i + 6, i + 6 + 24)
            if j >= 0 and (call < 0 or j < call):
                call = j
        if 0 < item < 640 and call >= 0:
            flag = 0 if item in unique else (set_flag(d, i, call, 0x23, 0x1000, after=(12, 4), before=(12, 4))
                                             or walk_to_flag(d, call + 12, 0x23, 0x1000, SKIP_UNOVA))
            if (flag or item in unique) and (item, flag) not in seen:
                seen.add((item, flag))
                out.append((item, flag, 2))
        i = d.find(head, i + 1)
    return out


def emit(name, table):
    items, index = [], []
    for row in table:
        row = list(dict.fromkeys(row))   # two events with the same script: one item
        index.append((len(items), len(row)))
        items += row
    print(f'inline constexpr Item {name}Items[] = {{')
    for i in range(0, len(items), 6):
        print('    ' + ', '.join('{%d,%d,%d}' % it for it in items[i:i + 6]) + ',')
    if not items:
        print('    {0,0,0},')
    print('};')
    print(f'inline constexpr Range {name}Maps[] = {{')
    for i in range(0, len(index), 10):
        print('    ' + ', '.join('{%d,%d}' % x for x in index[i:i + 10]) + ',')
    print('};')


def main():
    pt = game(sys.argv[1], 'fielddata/eventdata/zone_event.narc', 'fielddata/script/scr_seq.narc', 0x28, 404,
              struct.pack('<HBBHH', 41, 1, 2, 0, 0), 730, 16, 4,
              (0x7FC, 0x7E0), set(range(328, 468)))   # AddItemQuantity (and without its line feed)    # Max Elixir, Valley Windworks: gHiddenItems[0]
    js = game(sys.argv[2], 'a/0/3/2', 'a/0/1/2', 0x29, 141,
              struct.pack('<HBBHH', 17, 1, 0, 0, 0) + struct.pack('<HBBHH', 92, 1, 0, 0, 1), 800, 16, 6,
              (0x7F1, 0x7D8), set(range(328, 485)) | set(range(501, 537)))   # std scripts 33 / 8: GiveItem
    bw = unova(sys.argv[3], 'a/1/2/5', 'a/0/5/7', 864)
    b2 = unova(sys.argv[4], 'a/1/2/6', 'a/0/5/6', 1240)
    print('// Generated by tools/gen_ds_items.py from the Platinum, SoulSilver, Black and Black 2 carts: each map header\'s item balls and')
    print('// hidden items and people\'s gifts (kind 0 / 1 / 2) and the flag set once each is taken (0: a gift kept for good,\n// taken once it is in the bag).')
    print('#pragma once')
    print('#include <cstdint>')
    print('namespace ds_items_data {')
    print('struct Item { uint16_t item, flag; uint8_t kind; };')
    print('struct Range { uint16_t start, count; };')
    emit('pt', pt)
    emit('johto', js)
    emit('bw', bw)
    emit('b2', b2)
    print('}')


if __name__ == "__main__":
    main()
