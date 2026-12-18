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
 * Text "p" from a device is a keep-alive and is dropped.
 *
 * It also keeps the players' save files (Cloudflare R2, bound as SAVES), each under its owner's account:
 *   PUT    /s/<file>   the bytes (at most 64 MiB)
 *   GET    /s/<file>   them back (404 when none)
 *   DELETE /s/<file>
 * <file> is <32 hex>_<1-64 hex> (the save's id and its version). Every call carries the player's Firebase ID token
 * ("Authorization: Bearer ..."), checked here against Google's keys: a player reaches only their own files. Without
 * the bucket bound these answer 503, and the apps keep the files in Firestore as before.
 *
 * R2 bills past its free tier and Cloudflare has no switch that stops it there, so the relay keeps its own ledger
 * (the Ledger object: every file's size, the month's writes and reads) and says no well before the free tier ends:
 * see LIMITS. A refused write answers 503 and the apps keep that file in Firestore (free, hard-capped); a refused
 * read answers 503 too and the apps try again later. Licensed under the GNU GPL v3. */

import { DurableObject } from "cloudflare:workers";

const BOX = /^[0-9a-f]{32}$/;
const KEY = /^[0-9a-f]{64}$/;
const CODE_CHARS = "ABCDEFGHJKMNPQRSTUVWXYZ23456789";
const CODE_TTL = 15 * 60 * 1000;
const ACCEPT_WAIT = 10 * 1000;

function json(body, status = 200) {
  return new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json" } });
}

const SAVE_NAME = /^[0-9a-f]{32}_[0-9a-f]{1,64}$/;
const SAVE_MAX = 64 * 1024 * 1024;

/* R2's free tier, a month: 10 GB stored (averaged over the days' peaks), 1 million writes, 10 million reads. Cloudflare's
 * billing month needn't be the calendar month, so one billing month can take two calendar months' counts: each
 * calendar month gets under half of the free writes and reads, and storage never goes past 8 GB at any moment. */
const LIMITS = {
  storedBytes: 8_000_000_000,
  writesPerMonth: 450_000,
  readsPerMonth: 4_500_000,
  // One account can't take everyone's share.
  playerBytes: 256 * 1024 * 1024,
  playerWritesPerMonth: 10_000,
  playerReadsPerMonth: 50_000,
};
const GOOGLE_KEYS = "https://www.googleapis.com/service_accounts/v1/jwk/securetoken@system.gserviceaccount.com";
let googleKeys = null; // { keys: Map(kid -> CryptoKey), until: ms }

function b64url(text) {
  const plain = text.replace(/-/g, "+").replace(/_/g, "/");
  const bytes = atob(plain + "=".repeat((4 - (plain.length % 4)) % 4));
  return Uint8Array.from(bytes, (c) => c.charCodeAt(0));
}

async function keysFor(env, url) {
  // A local run (wrangler dev) may bring its own key to test with; the deployed relay never takes one.
  const local = url.hostname === "localhost" || url.hostname === "127.0.0.1";
  if (local && env.TEST_JWK) {
    const jwk = JSON.parse(env.TEST_JWK);
    const key = await crypto.subtle.importKey("jwk", jwk, { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" }, false, ["verify"]);
    return new Map([[jwk.kid, key]]);
  }
  if (googleKeys && googleKeys.until > Date.now()) return googleKeys.keys;
  const response = await fetch(GOOGLE_KEYS);
  if (!response.ok) throw new Error("keys");
  const body = await response.json();
  const keys = new Map();
  for (const jwk of body.keys || []) {
    if (jwk.kty !== "RSA" || !jwk.kid) continue;
    keys.set(jwk.kid, await crypto.subtle.importKey("jwk", { kty: "RSA", n: jwk.n, e: jwk.e, alg: "RS256", ext: true },
      { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" }, false, ["verify"]));
  }
  const age = /max-age=(\d+)/.exec(response.headers.get("cache-control") || "");
  googleKeys = { keys, until: Date.now() + Math.min(age ? Number(age[1]) : 3600, 6 * 3600) * 1000 };
  return keys;
}

/* The account a Firebase ID token is for, or null when it isn't a valid one of this project's. */
async function playerOf(request, env, url) {
  const header = request.headers.get("authorization") || "";
  const token = header.startsWith("Bearer ") ? header.slice(7) : "";
  const parts = token.split(".");
  if (parts.length !== 3) return null;
  let head, claims;
  try {
    head = JSON.parse(new TextDecoder().decode(b64url(parts[0])));
    claims = JSON.parse(new TextDecoder().decode(b64url(parts[1])));
  } catch {
    return null;
  }
  if (head.alg !== "RS256" || typeof head.kid !== "string") return null;
  const project = env.FIREBASE_PROJECT || "capsule-bbb39";
  const now = Math.floor(Date.now() / 1000);
  if (claims.aud !== project || claims.iss !== "https://securetoken.google.com/" + project) return null;
  if (typeof claims.exp !== "number" || claims.exp <= now || typeof claims.iat !== "number" || claims.iat > now + 300) return null;
  if (typeof claims.sub !== "string" || !claims.sub || claims.sub.length > 128 || claims.sub.includes("/")) return null;
  let keys;
  try {
    keys = await keysFor(env, url);
  } catch {
    return undefined; // Google's keys out of reach: try again later
  }
  const key = keys.get(head.kid);
  if (!key) return null;
  const signed = new TextEncoder().encode(parts[0] + "." + parts[1]);
  const ok = await crypto.subtle.verify("RSASSA-PKCS1-v1_5", key, b64url(parts[2]), signed);
  return ok ? claims.sub : null;
}

async function saves(request, env, url, name) {
  if (!env.SAVES) return new Response("no storage", { status: 503 });
  if (!SAVE_NAME.test(name || "")) return new Response("bad name", { status: 400 });
  const player = await playerOf(request, env, url);
  if (player === undefined) return new Response("try later", { status: 503 });
  if (!player) return new Response("who are you", { status: 401 });
  const key = player + "/" + name;
  const ledger = env.LEDGER.get(env.LEDGER.idFromName("ledger"));
  if (request.method === "GET") {
    if (!(await ledger.read(player))) return new Response("over the month's reads", { status: 503 });
    const object = await env.SAVES.get(key);
    if (!object) return new Response("none", { status: 404 });
    return new Response(object.body, { headers: { "content-type": "application/octet-stream", "content-length": String(object.size) } });
  }
  if (request.method === "PUT") {
    const length = Number(request.headers.get("content-length") || "0");
    if (length > SAVE_MAX) return new Response("too big", { status: 413 });
    const body = await request.arrayBuffer();
    if (body.byteLength > SAVE_MAX) return new Response("too big", { status: 413 });
    const ticket = await ledger.write(player, key, body.byteLength);
    if (!ticket) return new Response("storage full", { status: 503 });
    try {
      await env.SAVES.put(key, body);
    } catch (error) {
      await ledger.undo(ticket);
      throw error;
    }
    return new Response(null, { status: 204 });
  }
  if (request.method === "DELETE") {
    await env.SAVES.delete(key);
    await ledger.forget(key);
    return new Response(null, { status: 204 });
  }
  return new Response("method", { status: 405 });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const parts = url.pathname.split("/").filter(Boolean);
    if (parts[0] === "s" && parts.length === 2) return saves(request, env, url, parts[1]);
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

/* What the save files take in R2: each file's size, and the month's writes and reads, all and per account. Every write
 * and read asks it first; a call that would pass LIMITS is refused before R2 sees it. One object for everyone, so
 * the counts can't race. */
export class Ledger extends DurableObject {
  constructor(state, env) {
    super(state, env);
    // Tests (wrangler dev) may lower them; the deployed relay sets nothing, and nothing can raise them.
    this.limits = { ...LIMITS };
    if (env.TEST_LIMITS) {
      for (const [k, v] of Object.entries(JSON.parse(env.TEST_LIMITS))) if (k in LIMITS) this.limits[k] = Math.min(v, LIMITS[k]);
    }
    this.sql = state.storage.sql;
    this.sql.exec(`CREATE TABLE IF NOT EXISTS files (key TEXT PRIMARY KEY, player TEXT NOT NULL, size INTEGER NOT NULL)`);
    this.sql.exec(`CREATE INDEX IF NOT EXISTS files_player ON files (player)`);
    this.sql.exec(`CREATE TABLE IF NOT EXISTS counts (month TEXT, who TEXT, writes INTEGER NOT NULL DEFAULT 0,
      reads INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (month, who))`);
  }

  month() {
    return new Date().toISOString().slice(0, 7);
  }

  counts(month, who) {
    const row = this.sql.exec(`SELECT writes, reads FROM counts WHERE month = ? AND who = ?`, month, who).toArray()[0];
    return row || { writes: 0, reads: 0 };
  }

  bump(month, who, column) {
    this.sql.exec(`INSERT INTO counts (month, who, ${column}) VALUES (?, ?, 1)
      ON CONFLICT (month, who) DO UPDATE SET ${column} = ${column} + 1`, month, who);
  }

  /* A read may go ahead (and is counted), or not. */
  read(player) {
    const month = this.month();
    if (this.counts(month, "*").reads >= this.limits.readsPerMonth) return false;
    if (this.counts(month, player).reads >= this.limits.playerReadsPerMonth) return false;
    this.bump(month, "*", "reads");
    this.bump(month, player, "reads");
    return true;
  }

  /* A write of `size` bytes to `key` may go ahead: it's counted and its size recorded, and a ticket comes back to undo
   * the size if R2 refuses it. null: refused. */
  write(player, key, size) {
    const month = this.month();
    if (this.counts(month, "*").writes >= this.limits.writesPerMonth) return null;
    if (this.counts(month, player).writes >= this.limits.playerWritesPerMonth) return null;
    const old = this.sql.exec(`SELECT size FROM files WHERE key = ?`, key).toArray()[0];
    const before = old ? old.size : 0;
    const total = this.sql.exec(`SELECT COALESCE(SUM(size), 0) AS n FROM files`).one().n;
    const mine = this.sql.exec(`SELECT COALESCE(SUM(size), 0) AS n FROM files WHERE player = ?`, player).one().n;
    if (total - before + size > this.limits.storedBytes) return null;
    if (mine - before + size > this.limits.playerBytes) return null;
    // Counted even if R2 then fails: a refused write may still be billed.
    this.bump(month, "*", "writes");
    this.bump(month, player, "writes");
    this.sql.exec(`INSERT INTO files (key, player, size) VALUES (?, ?, ?)
      ON CONFLICT (key) DO UPDATE SET size = excluded.size`, key, player, size);
    return { key, player, before: old ? old.size : null };
  }

  /* R2 didn't take the write: the file is back to what it was. Its write stays counted. */
  undo(ticket) {
    if (ticket.before === null) this.sql.exec(`DELETE FROM files WHERE key = ?`, ticket.key);
    else this.sql.exec(`UPDATE files SET size = ? WHERE key = ?`, ticket.before, ticket.key);
  }

  forget(key) {
    this.sql.exec(`DELETE FROM files WHERE key = ?`, key);
  }

}
