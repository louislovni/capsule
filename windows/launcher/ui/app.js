// Capsule for Windows, the home screen: the state from Capsule.exe (app.go's /api/state) every two seconds, drawn
// as the PC mockups. Names from the network (friends) only ever go in as text.
"use strict";

const $ = (id) => document.getElementById(id);
let state = null;
let selected = null; // the chosen game's file
let filter = "";
let lastText = "";
let teamsAsked = false;

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined && text !== null) e.textContent = text;
  return e;
}

async function api(path, body) {
  const r = await fetch(path, body === undefined ? {} : {
    method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body),
  });
  return r.json();
}

let toastTimer = 0;
function toast(text) {
  const t = $("toast");
  t.textContent = text;
  t.classList.add("on");
  clearTimeout(toastTimer);
  toastTimer = setTimeout(() => t.classList.remove("on"), 4000);
}

function ago(unix) {
  if (!unix) return "";
  const s = Math.max(0, Date.now() / 1000 - unix);
  if (s < 60) return "à l'instant";
  if (s < 3600) return "il y a " + Math.floor(s / 60) + " min";
  if (s < 86400) return "il y a " + Math.floor(s / 3600) + " h";
  const d = new Date(unix * 1000);
  if (s < 7 * 86400) return d.toLocaleDateString("fr-FR", { weekday: "long" });
  return "le " + d.toLocaleDateString("fr-FR", { day: "numeric", month: "long" });
}

function games() {
  const all = state ? state.games : [];
  if (!filter) return all;
  const f = filter.toLowerCase();
  return all.filter((g) => (g.title + " " + g.fullTitle + " " + g.file).toLowerCase().includes(f));
}

function current() {
  const list = state ? state.games : [];
  return list.find((g) => g.file === selected) || list[0] || null;
}

async function play(file, join) {
  if (!file) return;
  const r = await api("/api/play", join ? { file, join } : { file });
  if (r.error) toast(r.error);
  else toast("Le jeu se lance…");
  refresh();
}

function drawSync() {
  const dot = $("syncDot");
  const phase = state.phase;
  dot.className = "dot " + (phase === "pret" ? "ok" : phase === "synchro" || phase === "connexion" ? "busy" : phase === "erreur" ? "err" : "");
  $("syncTitle").textContent = {
    connexion: "Connexion…", synchro: "Synchronisation…", pret: "Sauvegardes à jour", horsligne: "Hors ligne", erreur: "Pas synchronisé",
  }[phase] || "";
  const lines = [];
  if (state.account) lines.push(state.account);
  if (phase === "pret") lines.push("Les mêmes que sur ton téléphone · " + ago(state.synced));
  else if (state.message) lines.push(state.message);
  $("syncText").textContent = lines.join(" · ");
  $("syncNow").disabled = !state.signedIn || phase === "synchro" || !!state.playing;
  $("switchAccount").disabled = state.offline || !!state.playing || phase === "connexion";
  $("version").textContent = "Capsule " + state.version;
  const up = $("update");
  up.hidden = !state.update;
  up.textContent = "";
  if (state.update === "telechargement") {
    up.append(el("b", null, "Mise à jour " + state.updateTo));
    up.append(el("span", null, state.playing ? "Elle se télécharge quand tu fermes le jeu." : "Téléchargement…"));
  } else if (state.update === "pret") {
    up.append(el("b", null, "Capsule " + state.updateTo + " est prêt"));
    const b = el("button", null, "Redémarrer");
    b.type = "button";
    b.disabled = !!state.playing;
    b.onclick = async () => { const r = await api("/api/restart", {}); if (r.error) toast(r.error); else toast("Capsule redémarre…"); };
    up.append(b);
  } else if (state.update === "erreur") {
    up.append(el("b", null, "Mise à jour " + state.updateTo));
    up.append(el("span", null, "Elle n'a pas pu se télécharger : nouvel essai au prochain lancement."));
  }
}

function drawHero() {
  const hero = $("hero");
  hero.textContent = "";
  const g = current();
  if (!g) {
    const e = el("div", "empty rise");
    e.append(el("h2", null, "Bienvenue dans Capsule"));
    e.append(el("p", null, "Mets tes jeux (.gba, .gb, .gbc, .nds) dans le dossier « roms » : ils apparaissent ici tout seuls. " +
      "Garde les mêmes noms de fichiers que sur ton téléphone, c'est ce qui relie les sauvegardes."));
    const b = el("button", "play tap", "Ouvrir le dossier roms");
    b.type = "button";
    b.onclick = () => api("/api/open", { what: "roms" });
    e.append(b);
    hero.append(e);
    $("window").style.backgroundImage = "linear-gradient(135deg, #f0e6d8 0%, #d8bf99 35%, #c2b6d8 70%, #efe2cf 100%)";
    return;
  }
  $("window").style.backgroundImage = g.theme;
  const info = el("div", "hero-info rise");
  const meta = el("div", "hero-meta");
  const first = state.games[0] && state.games[0].file === g.file && (g.played || g.saved);
  meta.append(el("div", null, (first ? "Reprendre · " : "") + g.kind));
  meta.append(el("div", null, g.saved ? "Sauvegardé " + ago(g.saved) : "Pas encore de sauvegarde"));
  info.append(meta);
  const name = el("div", "hero-name", g.title);
  // The name on one line where it can: Bricolage's letters are about 0.58 em wide.
  const heroW = $("hero").clientWidth || 900;
  const room = Math.max(260, Math.min(620, heroW > 760 ? heroW - Math.min(460, heroW * 0.45) - 28 : heroW));
  name.style.fontSize = Math.max(36, Math.min(innerHeight < 700 ? 72 : 104, Math.floor(room / (Math.max(4, g.title.length) * 0.68)))) + "px";
  info.append(name);
  requestAnimationFrame(() => fitName(name));
  const badges = el("div", "badges");
  if (g.fullTitle && g.fullTitle !== g.title) badges.append(el("span", "badge", g.fullTitle));
  if (g.companion) badges.append(el("span", "badge", "Assistant et compagnon"));
  if (g.bank) badges.append(el("span", "badge", "Banque"));
  if (!g.sha1 || g.kind.startsWith("Jeu inconnu")) badges.append(el("span", "badge", g.file));
  info.append(badges);
  const team = teamOf(g.file);
  if (team.length) {
    const row = el("div", "team");
    for (const [n, shiny] of team) {
      const i = el("img", "sprite");
      i.alt = "";
      i.src = (n > 649 ? "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/"
        : "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-v/black-white/") +
        (shiny ? "shiny/" : "") + n + ".png";
      row.append(i);
    }
    row.append(el("small", null, "ton équipe, à la dernière synchro du téléphone"));
    info.append(row);
  }
  const actions = el("div", "actions");
  const playing = state.playing === g.file;
  const p = el("button", "play tap");
  p.type = "button";
  p.disabled = !!state.playing;
  p.innerHTML = '<svg width="18" height="18" viewBox="0 0 24 24" fill="#e8571c" aria-hidden="true"><path d="M7 4.5v15l12.5-7.5z"></path></svg>';
  p.append(document.createTextNode(playing ? "En cours…" : state.playing ? "Un jeu est lancé" : "Jouer"));
  if (!state.playing) p.append(el("span", "key", "Entrée"));
  p.onclick = () => play(g.file);
  actions.append(p);
  if (g.saved && !playing) { // Supprimer la sauvegarde, as on the phones: a new game from the start
    const d = el("button", "erase tap", "Supprimer la sauvegarde");
    d.type = "button";
    d.onclick = async () => {
      if (!confirm("Supprimer la sauvegarde de « " + g.title + " » ?\n\nLa partie repart de zéro, ici et sur ton compte (tes autres appareils aussi). " +
        "Une copie reste dans saves/pokedaisy-backups.")) return;
      const r = await api("/api/deletesave", { file: g.file });
      if (r.error) toast(r.error);
      else toast("Sauvegarde supprimée : lance le jeu pour une nouvelle partie.");
      refresh();
    };
    actions.append(d);
  }
  info.append(actions);
  hero.append(info);

  const screen = el("div", "screen");
  const inner = el("div", "screen-in");
  inner.append(el("div", "screen-big", g.console));
  inner.append(el("div", "screen-small", playing ? "en cours de jeu" : g.played ? "joué " + ago(g.played) : "jamais lancé ici"));
  screen.append(inner);
  if (g.saved) screen.append(el("div", "saved", "Sauvegarde · " + ago(g.saved)));
  hero.append(screen);
}

// The name as big as its column lets it be on one line.
function fitName(name) {
  let size = parseFloat(name.style.fontSize) || 80;
  while (size > 32 && name.scrollWidth > name.clientWidth + 1) {
    size -= 4;
    name.style.fontSize = size + "px";
  }
}

function drawGrid() {
  const grid = $("grid");
  const list = games();
  $("count").textContent = state.games.length ? state.games.length + (state.games.length > 1 ? " jeux" : " jeu") + " · flèches pour choisir" : "";
  grid.textContent = "";
  for (const g of list) {
    const b = el("button", "game" + (g.file === (current() || {}).file ? " on" : ""));
    b.type = "button";
    b.dataset.file = g.file;
    b.setAttribute("aria-pressed", g.file === selected ? "true" : "false");
    const sw = el("span", "swatch");
    sw.style.backgroundImage = g.theme;
    sw.append(el("span", "con", g.console));
    b.append(sw);
    b.append(el("span", "game-name", g.title));
    const sub = [g.kind];
    if (state.playing === g.file) sub.push("en cours");
    else if (g.played) sub.push(ago(g.played));
    else if (g.saved) sub.push("sauvegarde " + ago(g.saved));
    b.append(el("span", "game-sub", sub.join(" · ")));
    b.onclick = () => { selected = g.file; draw(); };
    b.ondblclick = () => play(g.file);
    grid.append(b);
  }
  if (!list.length && state.games.length) grid.append(el("div", "muted", "Aucun jeu ne correspond."));
}

const avatars = ["#d9f2e1, #8fd0b0", "#e7ecf8, #aebfe6", "#f6e2cf, #eca176", "#f1ece6, #cfc6bc", "#efe0f3, #c8b4e0"];
function drawFriends() {
  const box = $("friendList");
  box.textContent = "";
  const list = state.friends || [];
  $("online").textContent = state.signedIn ? list.filter((f) => f.online).length + " en ligne" : "";
  if (!state.signedIn) {
    box.append(el("div", "muted", state.offline ? "Hors ligne : les amis s'affichent quand Capsule est connecté." : "Connecte-toi à ton compte pour voir tes amis."));
    return;
  }
  if (!list.length) {
    box.append(el("div", "muted", "Pas encore d'amis : donne ton code ami, ou entre celui d'un ami ci-dessous."));
    return;
  }
  list.forEach((f, i) => {
    const row = el("div", "friend");
    const av = el("span", "avatar", (f.name || "?").slice(0, 1).toUpperCase());
    av.style.background = "radial-gradient(circle at 40% 30%, " + avatars[i % avatars.length] + ")";
    const dot = el("i", f.online ? "on" : "");
    av.append(dot);
    row.append(av);
    const text = el("span", "friend-text");
    text.append(el("span", "friend-name", f.name || "Ami"));
    text.append(el("span", "friend-status", f.playing ? f.game || "En jeu" : f.online ? "En ligne" : "Hors ligne"));
    row.append(text);
    if (f.playing) {
      const j = el("button", "join tap", "Rejoindre");
      j.type = "button";
      j.disabled = !f.mine || !!state.playing;
      j.title = f.mine ? "Lance " + f.game + " et demande à " + (f.name || "ton ami") + " de te rejoindre" : "Tu n'as pas ce jeu dans ton dossier roms";
      j.onclick = () => { play(f.mine, f.uid); toast("Le jeu se lance et demande à " + (f.name || "ton ami") + " de te rejoindre : il doit accepter."); };
      row.append(j);
    }
    const x = el("button", "unfriend tap", "✕");
    x.type = "button";
    x.title = "Retirer " + (f.name || "cet ami");
    x.onclick = () => {
      if (x.classList.contains("sure")) socialDo({ op: "remove", pair: f.pair }, (f.name || "Ton ami") + " ne fait plus partie de tes amis.");
      else { x.classList.add("sure"); x.textContent = "Retirer ?"; setTimeout(() => { x.classList.remove("sure"); x.textContent = "✕"; }, 3000); }
    };
    row.append(x);
    box.append(row);
  });
}

// TON PROFIL (friends.go): the friend code to give, a friend's to enter, the requests both ways.
let social = null, socialAt = 0;
async function loadSocial(force) {
  if (!state || !state.signedIn) { $("social").hidden = true; return; }
  if (!force && Date.now() - socialAt < 20000) return;
  socialAt = Date.now();
  try {
    const v = await (await fetch("/api/social")).json();
    if (v.error) return;
    social = v;
    drawSocial();
  } catch (e) { /* the next try */ }
}
function drawSocial() {
  const box = $("social");
  box.hidden = !social;
  if (!social) return;
  $("myName").textContent = social.name || "Dresseur";
  $("myCode").textContent = social.code || "…";
  const req = $("requests");
  req.textContent = "";
  for (const r of social.requests || []) {
    const row = el("div", "request");
    row.append(el("span", "friend-text", r.state === "in" ? r.name + " veut être ton ami" : "Demande envoyée à " + r.name));
    if (r.state === "in") {
      const ok = el("button", "chip", "Accepter");
      ok.type = "button";
      ok.onclick = () => socialDo({ op: "accept", pair: r.pair }, r.name + " est ton ami !");
      row.append(ok);
    }
    const no = el("button", "chip", r.state === "in" ? "Refuser" : "Annuler");
    no.type = "button";
    no.onclick = () => socialDo({ op: "remove", pair: r.pair });
    row.append(no);
    req.append(row);
  }
}
async function socialDo(body, said) {
  const v = await api("/api/social", body);
  if (v.error) { toast(v.error.charAt(0).toUpperCase() + v.error.slice(1) + "."); return false; }
  if (said) toast(said);
  lastText = ""; // the friends again
  await loadSocial(true);
  refresh();
  return true;
}
$("addFriend").addEventListener("submit", async (e) => {
  e.preventDefault();
  const code = $("friendCode").value;
  if (await socialDo({ op: "add", code }, "Demande envoyée : ton ami doit accepter (ou vous êtes amis s'il t'avait demandé).")) $("friendCode").value = "";
});
$("copyCode").addEventListener("click", () => {
  if (!social || !social.code) return;
  navigator.clipboard.writeText(social.code).then(() => toast("Code copié : " + social.code), () => toast("Ton code : " + social.code));
});
$("renameMe").addEventListener("click", () => {
  const box = $("social");
  if (box.querySelector(".renaming")) return;
  const f = el("form", "addfriend renaming");
  const i = el("input");
  i.maxLength = 40;
  i.value = social ? social.name : "";
  i.setAttribute("aria-label", "Le nom que tes amis voient");
  const b = el("button", "chip", "Enregistrer");
  b.type = "submit";
  f.append(i, b);
  f.onsubmit = async (e) => { e.preventDefault(); if (await socialDo({ op: "rename", name: i.value }, "C'est noté.")) f.remove(); };
  $("addFriend").before(f);
  i.focus();
  i.select();
});

function draw() {
  if (!state) return;
  drawSync();
  // the GBA game's own buttons (zoom, PC): shown once the game playing is known to be one
  for (const id of ["playZoomOut", "playZoomIn", "playPC"]) {
    const b = $(id);
    if (b && !state.playing) b.hidden = true;
    else if (b && /\.(nds|3ds|cci|cxi|3dsx)$/i.test(state.playing)) b.hidden = true;
    else if (b && !$("playOpts").hidden) b.hidden = false; // a GBA game whose options came first
  }
  if (window.capsuleView && window.capsuleView !== "games") return; // the dex or the bank is up (views.js)
  drawHero();
  drawGrid();
  drawFriends();
  loadSocial(false);
}

async function refresh() {
  try {
    const r = await fetch("/api/state");
    const text = await r.text();
    if (text === lastText) return; // nothing new: no redraw (the cards' animations stay put)
    lastText = text;
    state = JSON.parse(text);
    if (state.signedIn && !teamsAsked) { teamsAsked = true; setTimeout(loadTeams, 0); }
    if (selected && !state.games.some((g) => g.file === selected)) selected = null;
    // keep the focus on the grid across redraws
    const focused = document.activeElement && document.activeElement.dataset ? document.activeElement.dataset.file : null;
    draw();
    if (focused) {
      const b = document.querySelector('.game[data-file="' + CSS.escape(focused) + '"]');
      if (b) b.focus();
    }
  } catch (e) {
    $("syncTitle").textContent = "Capsule ne répond plus";
  }
}

$("search").addEventListener("input", (e) => { filter = e.target.value; drawGrid(); });
$("addGames").onclick = () => { api("/api/open", { what: "roms" }); toast("Mets tes jeux dans ce dossier : ils apparaissent ici tout seuls."); };
$("help").onclick = () => api("/api/open", { what: "lisezmoi" });
$("syncNow").onclick = () => { api("/api/sync", {}); setTimeout(refresh, 300); };
$("switchAccount").onclick = () => { api("/api/account", {}); toast("Une page Google s'ouvre dans ton navigateur pour choisir le compte."); setTimeout(refresh, 300); };

document.addEventListener("keydown", (e) => {
  if (window.capsuleView && window.capsuleView !== "games") return; // views.js has the keys
  if (e.ctrlKey && (e.key === "f" || e.key === "F")) { e.preventDefault(); $("search").focus(); return; }
  if (e.target === $("search")) {
    if (e.key === "Escape") { $("search").value = ""; filter = ""; $("search").blur(); drawGrid(); }
    if (e.key === "Enter") { const l = games(); if (l[0]) play(l[0].file); }
    return;
  }
  if (e.target && e.target.tagName === "INPUT") return; // the friend card's fields
  const list = games();
  if (!list.length) return;
  let i = Math.max(0, list.findIndex((g) => g.file === (current() || {}).file));
  const grid = $("grid");
  const cols = Math.max(1, getComputedStyle(grid).gridTemplateColumns.split(" ").length);
  const moves = { ArrowRight: 1, ArrowLeft: -1, ArrowDown: cols, ArrowUp: -cols };
  if (e.key in moves) {
    e.preventDefault();
    i = Math.max(0, Math.min(list.length - 1, i + moves[e.key]));
    selected = list[i].file;
    draw();
    const b = document.querySelector('.game[data-file="' + CSS.escape(selected) + '"]');
    if (b) { b.focus(); b.scrollIntoView({ block: "nearest" }); }
  } else if (e.key === "Enter" && !state.playing) {
    e.preventDefault();
    play((current() || {}).file);
  }
});

// The team of each game, from the dex summary the phone sends (the games by their save's name).
let teams = {};
async function loadTeams() {
  try {
    const j = await (await fetch("/api/collection")).json();
    const games = (j.dex && j.dex.games) || [], dex = (j.dex && j.dex.dex) || {};
    const t = {};
    for (const [n, r] of Object.entries(dex))
      for (const i of r.t || []) (t[games[i]] = t[games[i]] || []).push([+n, !!r.s]);
    teams = t;
    lastText = "";
    refresh();
  } catch (e) {}
}
function teamOf(file) {
  const stem = file.replace(/\.[^.]+$/, "");
  return (teams[stem] || []).slice(0, 6);
}

refresh();
setInterval(refresh, 2000);
setInterval(loadTeams, 120000);
window.addEventListener("resize", () => { const n = document.querySelector(".hero-name"); if (n) { n.style.fontSize = "104px"; fitName(n); } });

// THÈMES: Auto, the game's colours under a dark veil (the default), five dark gradients of their own (Minuit, Braise, Forêt,
// Améthyste, Ardoise: the window's background in place of the game's, a dark glass of their tint, their accent on the
// pills), or the light look - all but the light one with a grain. Kept in this PC's page storage.
(() => {
  const grad = (c) => "linear-gradient(135deg, " + c[0] + " 0%, " + c[1] + " 35%, " + c[2] + " 70%, " + c[3] + " 100%)";
  const THEMES = [
    { id: "jeu", name: "Auto", swatch: "linear-gradient(135deg, #3a2414 0%, #1b2f45 50%, #3a1b40 100%)" },
    { id: "minuit", name: "Minuit", g: ["#0b0f24", "#1c2552", "#2c1c4f", "#0d1430"], acc: "#9db2ff", glass: "14,18,40" },
    { id: "braise", name: "Braise", g: ["#1a0a09", "#4d1a12", "#33102a", "#1d0d08"], acc: "#ff9a62", glass: "36,14,12" },
    { id: "foret", name: "Forêt", g: ["#06130e", "#0f3d2d", "#11313d", "#07160f"], acc: "#74dcaa", glass: "10,30,24" },
    { id: "amethyste", name: "Améthyste", g: ["#130a1e", "#3b1758", "#1c1543", "#150a21"], acc: "#cf9bff", glass: "30,14,44" },
    { id: "ardoise", name: "Ardoise", g: ["#0d0f12", "#262c35", "#1a1f27", "#0f1114"], acc: "#c3cede", glass: "22,25,30" },
    { id: "clair", name: "Clair", swatch: grad(["#f0e6d8", "#d8bf99", "#c2b6d8", "#efe2cf"]) },
  ];
  let theme = "jeu";
  try { theme = { light: "clair", dark: "jeu", auto: "jeu" }[localStorage.getItem("capsuleTheme")] || localStorage.getItem("capsuleTheme") || "jeu"; } catch (e) {}
  const box = $("themes");
  function apply() {
    const t = THEMES.find((x) => x.id === theme) || THEMES[0];
    const b = document.body;
    b.classList.toggle("dark", t.id !== "clair");
    b.classList.toggle("fixed", !!t.g);
    if (t.g) {
      b.style.setProperty("--theme-bg", grad(t.g));
      b.style.setProperty("--theme-acc", t.acc);
      b.style.setProperty("--glass", t.glass);
    } else {
      for (const v of ["--theme-bg", "--theme-acc", "--glass"]) b.style.removeProperty(v);
    }
    $("themeName").textContent = t.name;
    box.textContent = "";
    for (const x of THEMES) {
      const s = el("button", "swatch-btn tap" + (x.id === t.id ? " on" : ""));
      s.type = "button";
      s.title = x.name;
      s.setAttribute("aria-label", x.name);
      s.setAttribute("aria-pressed", x.id === t.id ? "true" : "false");
      s.style.backgroundImage = x.swatch || grad(x.g);
      if (x.acc) s.style.setProperty("--ring", x.acc);
      s.onclick = () => {
        theme = x.id;
        try { localStorage.setItem("capsuleTheme", theme); } catch (e) {}
        apply();
      };
      box.append(s);
    }
  }
  apply();
})();
