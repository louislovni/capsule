"""Two co-op hosts (Core/coop) that only reach each other through the relay: pairing with a code, then the link and
presence both ways. RELAY=http://127.0.0.1:8787 by default."""
import ctypes as C, json, os, queue, threading, time, urllib.request
from websockets.sync.client import connect

RELAY = os.environ.get("RELAY", "http://127.0.0.1:8787")
WS = RELAY.replace("http", "ws", 1)
# Build the library first (from Core/):
#   gcc -shared -fPIC -o /tmp/libcoop.so coop/coop_*.c third_party/monocypher/monocypher.c pkcore/*.c stub.c \
#       -Icoop -Ithird_party/monocypher -Ipkcore   (stub.c: int capsule_xd3_decode(void){return -1;})
lib = C.CDLL(os.environ.get("LIBCOOP", "/tmp/libcoop.so"))

class Addr(C.Structure): _fields_ = [("family", C.c_int), ("addr", C.c_uint8 * 16), ("port", C.c_uint16)]
class Save(C.Structure): _fields_ = [("trainerId", C.c_uint16), ("secretId", C.c_uint16), ("name", C.c_uint8 * 8)]
WRITE = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_int, C.POINTER(C.c_uint8), C.c_size_t)
CLOSE = C.CFUNCTYPE(None, C.c_void_p, C.c_int)
DIAL = C.CFUNCTYPE(C.c_int, C.c_void_p, C.POINTER(Addr))
PRES = C.CFUNCTYPE(None, C.c_void_p, C.POINTER(C.c_uint8), C.c_size_t)
MSG = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.POINTER(C.c_uint8), C.c_size_t)
PFROM = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.POINTER(C.c_uint8), C.c_size_t)
class IO(C.Structure): _fields_ = [("ctx", C.c_void_p), ("write", WRITE), ("close", CLOSE), ("dial", DIAL), ("presence", PRES), ("message", MSG), ("presence_from", PFROM)]
lib.coop_host_new.restype = C.c_void_p
lib.coop_host_new.argtypes = [C.c_char_p, C.c_char_p, C.c_char_p, IO]
for f in ["coop_host_tick","coop_pair_open","coop_link_start"]: getattr(lib,f).argtypes=[C.c_void_p, C.c_int64]
lib.coop_host_accepted.argtypes = lib.coop_host_gone.argtypes = [C.c_void_p, C.c_int, C.c_int64]
lib.coop_host_dialed.argtypes = [C.c_void_p, C.c_int, C.c_bool, C.c_int64]
lib.coop_host_data.argtypes = [C.c_void_p, C.c_int, C.c_char_p, C.c_size_t, C.c_int64]
lib.coop_host_peer_hex.argtypes = [C.c_void_p, C.c_char_p]
lib.coop_pair_join_lan.argtypes = [C.c_void_p, C.c_char_p, C.c_int64]
lib.coop_pair_accept.argtypes = [C.c_void_p, C.c_int64]
lib.coop_pair_step.argtypes = lib.coop_link_state.argtypes = lib.coop_pair_fail.argtypes = [C.c_void_p]
lib.coop_host_set_relay.argtypes = [C.c_void_p, C.c_bool]
lib.coop_host_set_game_id.argtypes = [C.c_void_p, C.c_char_p, C.POINTER(Save), C.c_bool]
lib.coop_link_send_presence.argtypes = [C.c_void_p, C.c_char_p, C.c_size_t]
lib.coop_link_send_presence.restype = C.c_bool
lib.coop_pair_close.argtypes = [C.c_void_p]
FR = bytes([0xca,0x66,0x66,0x51,0x37,0x4d,0x89,0xca,0x43,0x90,0x07,0xbe,0xd5,0x4d,0x83,0x9e,0xb7,0xbd,0x14,0xd0])
now = lambda: int(time.monotonic() * 1000)
events = queue.Queue()  # (host, fn) run on the main thread

class Host:
    nextId = 1
    def __init__(s, name, save):
        s.name, s.conns, s.got = name, {}, []
        s.io = IO(None, WRITE(s.write), CLOSE(s.close), DIAL(s.dial), PRES(s.presence), MSG(0))
        s.h = lib.coop_host_new(os.urandom(32), f"/tmp/relay_e2e_pairs_{name}.txt".encode(), b"test-1.0", s.io)
        lib.coop_host_set_relay(s.h, True)
        assert lib.coop_host_set_game_id(s.h, FR, C.byref(save), False)
        buf = C.create_string_buffer(65); lib.coop_host_peer_hex(s.h, buf); s.key = buf.value.decode()
        threading.Thread(target=s.listen, daemon=True).start()
    def newid(s):
        i = Host.nextId; Host.nextId += 1; return i
    def listen(s):
        ws = connect(f"{WS}/l/{s.key[:32]}")
        for m in ws:
            if isinstance(m, str) and m.startswith("c "):
                i = s.newid()
                threading.Thread(target=s.run_ws, args=(i, f"{WS}/a/{s.key[:32]}/{m[2:]}", False), daemon=True).start()
    def run_ws(s, i, url, outgoing):
        try:
            ws = connect(url)
        except Exception as e:
            events.put(lambda: lib.coop_host_dialed(s.h, i, False, now())); return
        s.conns[i] = ws
        events.put((lambda: lib.coop_host_dialed(s.h, i, True, now())) if outgoing else (lambda: lib.coop_host_accepted(s.h, i, now())))
        try:
            for m in ws:
                if isinstance(m, bytes): events.put(lambda m=m: lib.coop_host_data(s.h, i, m, len(m), now()))
        except Exception: pass
        if s.conns.pop(i, None): events.put(lambda: lib.coop_host_gone(s.h, i, now()))
    def write(s, ctx, conn, b, n):
        ws = s.conns.get(conn)
        if not ws: return False
        try: ws.send(C.string_at(b, n)); return True
        except Exception: return False
    def close(s, ctx, conn):
        ws = s.conns.pop(conn, None)
        if ws: threading.Thread(target=ws.close, daemon=True).start()
    def dial(s, ctx, a):
        a = a.contents
        if a.family != 9: return -1
        i = s.newid()
        threading.Thread(target=s.run_ws, args=(i, f"{WS}/d/{bytes(a.addr).hex()}", True), daemon=True).start()
        return i
    def presence(s, ctx, b, n): s.got.append(C.string_at(b, n))

def pump(sec, until=None):
    end = time.time() + sec
    while time.time() < end:
        try:
            while True: events.get_nowait()()
        except queue.Empty: pass
        for h in (A, B): lib.coop_host_tick(h.h, now())
        if until and until(): return True
        time.sleep(0.02)
    return False

for f in ["a", "b"]:
    try: os.remove(f"/tmp/relay_e2e_pairs_{f}.txt")
    except FileNotFoundError: pass
A = Host("a", Save(1234, 4321, (C.c_uint8*8)(0xBB,0xCC,0xDD,0xFF,0xFF,0xFF,0xFF,0xFF)))
B = Host("b", Save(777, 888, (C.c_uint8*8)(0xC5,0xC6,0xC7,0xC8,0xFF,0xFF,0xFF,0xFF)))
time.sleep(1)
lib.coop_pair_open(A.h, now()); lib.coop_pair_open(B.h, now())
UA = {"User-Agent": "capsule-test/1.0", "Content-Type": "application/json"}  # Cloudflare turns away Python-urllib's
code = json.load(urllib.request.urlopen(urllib.request.Request(RELAY + "/code", json.dumps({"key": A.key}).encode(), UA, method="POST")))["code"]
key = json.load(urllib.request.urlopen(urllib.request.Request(f"{RELAY}/code/{code}", headers=UA)))["key"]
print("code", code, "->", key == A.key)
lib.coop_pair_join_lan(B.h, key.encode(), now())
print("confirm", pump(15, lambda: lib.coop_pair_step(A.h) == 3 and lib.coop_pair_step(B.h) == 3), lib.coop_pair_step(A.h), lib.coop_pair_step(B.h), lib.coop_pair_fail(B.h))
lib.coop_pair_accept(A.h, now()); lib.coop_pair_accept(B.h, now())
print("paired", pump(10, lambda: lib.coop_pair_step(A.h) == 5 and lib.coop_pair_step(B.h) == 5))
lib.coop_pair_close(A.h); lib.coop_pair_close(B.h); pump(1)
lib.coop_link_start(A.h, now()); lib.coop_link_start(B.h, now())
print("linked", pump(20, lambda: lib.coop_link_state(A.h) == 2 and lib.coop_link_state(B.h) == 2))
upd = bytes([1,1,0,9,0x10,1,0x20,2,1,0,3,0] + [0]*8)
t0 = time.time(); lib.coop_link_send_presence(A.h, upd, 20)
print("presence A->B", pump(5, lambda: B.got), B.got[:1] == [upd], f"{(time.time()-t0)*1000:.0f} ms")
lib.coop_link_send_presence(B.h, upd, 20)
print("presence B->A", pump(5, lambda: A.got))
