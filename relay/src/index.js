/* Capsule's co-op relay (a Cloudflare Worker): two players far apart reach each other through it. It only moves bytes;
 * the co-op link inside is end-to-end encrypted and authenticated (Noise, Core/coop/coop_noise.c), so the relay can
 * neither read nor fake what passes.
 *
 * A device is reached at its box: the first 16 bytes of its co-op key, as 32 hex characters.
 *   GET  /l/<box>        WebSocket: the device listens. The relay sends it text "c <id>" when someone dials.
 *   GET  /d/<box>        WebSocket: dial the box's device (404 when it isn't listening).
 *   GET  /a/<box>/<id>   WebSocket: the listening device takes dial <id>; then the two sockets are joined.
 *   POST /code           {"key": <64 hex>}: a 6-character code for pairing, kept 15 minutes -> {"code": ...}
 *   GET  /code/<code>    -> {"key": <64 hex>} (404 when unknown or expired)
 * Text "p" from a device is a keep-alive and is dropped. Licensed under the GNU GPL v3. */

const BOX = /^[0-9a-f]{32}$/;
const KEY = /^[0-9a-f]{64}$/;
const CODE_CHARS = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
const CODE_TTL = 15 * 60 * 1000;
const ACCEPT_WAIT = 10 * 1000;

function json(body, status = 200) {
  return new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json" } });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const parts = url.pathname.split("/").filter(Boolean);
    if (parts[0] === "code") {
      const codes = env.CODES.get(env.CODES.idFromName("codes"));
      return codes.fetch(request);
    }
    if ((parts[0] === "l" || parts[0] === "d" || parts[0] === "a") && BOX.test(parts[1] || "")) {
      if (request.headers.get("Upgrade") !== "websocket") return new Response("websocket only", { status: 426 });
      return env.BOX.get(env.BOX.idFromName(parts[1])).fetch(request);
    }
    if (url.pathname === "/") return new Response("capsule-relay\n");
    return new Response("not found", { status: 404 });
  },
};

/* One device's box: its listening socket, the dials waiting for it to take them, and the joined pairs. */
export class Box {
  constructor(state) {
    this.state = state;
    this.listener = null;
    this.waiting = new Map(); // id -> { socket, timer }
    this.next = 1;
  }

  async fetch(request) {
    const parts = new URL(request.url).pathname.split("/").filter(Boolean);
    const kind = parts[0];
    if (kind === "d" && !this.listener) return new Response("not listening", { status: 404 });
    if (kind === "a" && !this.waiting.has(parts[2])) return new Response("no such dial", { status: 404 });
    const [client, server] = Object.values(new WebSocketPair());
    server.accept();
    if (kind === "l") this.listen(server);
    else if (kind === "d") this.dial(server);
    else this.take(server, parts[2]);
    return new Response(null, { status: 101, webSocket: client });
  }

  listen(socket) {
    const old = this.listener;
    this.listener = socket;
    if (old) safeClose(old, 1000, "replaced");
    socket.addEventListener("message", () => {}); // keep-alives
    const gone = () => {
      if (this.listener === socket) this.listener = null;
    };
    socket.addEventListener("close", gone);
    socket.addEventListener("error", gone);
  }

  dial(socket) {
    const id = String(this.next++);
    const pending = [];
    const onMessage = (event) => {
      if (event.data !== "p") pending.push(event.data);
    };
    socket.addEventListener("message", onMessage);
    const drop = () => {
      const w = this.waiting.get(id);
      if (w && w.socket === socket) {
        clearTimeout(w.timer);
        this.waiting.delete(id);
      }
    };
    socket.addEventListener("close", drop);
    socket.addEventListener("error", drop);
    const timer = setTimeout(() => {
      drop();
      safeClose(socket, 4408, "not taken");
    }, ACCEPT_WAIT);
    this.waiting.set(id, { socket, timer, pending, onMessage });
    try {
      this.listener.send("c " + id);
    } catch {
      drop();
      safeClose(socket, 4404, "not listening");
    }
  }

  take(socket, id) {
    const w = this.waiting.get(id);
    this.waiting.delete(id);
    clearTimeout(w.timer);
    const dialer = w.socket;
    dialer.removeEventListener("message", w.onMessage);
    for (const data of w.pending) socket.send(data);
    join(dialer, socket);
    join(socket, dialer);
  }
}

function join(from, to) {
  from.addEventListener("message", (event) => {
    if (event.data === "p") return;
    try {
      to.send(event.data);
    } catch {
      safeClose(from, 1011, "peer gone");
    }
  });
  const end = (event) => safeClose(to, 1000, "peer closed");
  from.addEventListener("close", end);
  from.addEventListener("error", end);
}

function safeClose(socket, code, reason) {
  try {
    socket.close(code, reason);
  } catch {}
}

/* The pairing codes: code -> key, for 15 minutes. */
export class Codes {
  constructor(state) {
    this.storage = state.storage;
  }

  async fetch(request) {
    const parts = new URL(request.url).pathname.split("/").filter(Boolean);
    if (request.method === "POST" && parts.length === 1) {
      let body;
      try {
        body = await request.json();
      } catch {
        return json({ error: "bad json" }, 400);
      }
      const key = String(body.key || "").toLowerCase();
      if (!KEY.test(key)) return json({ error: "bad key" }, 400);
      await this.sweep();
      for (let tries = 0; tries < 20; tries++) {
        const bytes = crypto.getRandomValues(new Uint8Array(6));
        const code = Array.from(bytes, (b) => CODE_CHARS[b % CODE_CHARS.length]).join("");
        if (await this.storage.get(code)) continue;
        await this.storage.put(code, { key, until: Date.now() + CODE_TTL });
        return json({ code });
      }
      return json({ error: "busy" }, 503);
    }
    if (request.method === "GET" && parts.length === 2) {
      const code = parts[1].toUpperCase().replace(/[^A-Z0-9]/g, "");
      const entry = await this.storage.get(code);
      if (!entry || entry.until < Date.now()) return json({ error: "unknown code" }, 404);
      return json({ key: entry.key });
    }
    return json({ error: "not found" }, 404);
  }

  async sweep() {
    const now = Date.now();
    const all = await this.storage.list({ limit: 1000 });
    const old = [];
    for (const [code, entry] of all) if (entry.until < now) old.push(code);
    if (old.length) await this.storage.delete(old);
  }
}
