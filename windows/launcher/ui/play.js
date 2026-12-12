// Capsule for Windows, "En jeu": while a game runs (inside this window, or in its own), its team, its place and the assistant - what the
// phone's assistant shows (IVs, EVs, the next steps, the place's creature and items, the bag) - from the game's own data
// twice a second (app.go's /api/assist). The PC mockup's layout; names from the game only ever go in as text.
"use strict";

const live = { data: null, tab: 0, mon: 0, last: "", was: false, zone: null, mapUrl: "", mapAt: 0 };
const PLAY_TABS = ["Équipe", "Zone", "Objets", "Sac", "Carte"];
const ORDER6 = [0, 1, 2, 4, 5, 3]; // the JSON's HP, Atk, Def, Spe, SpA, SpD shown as the summary has them
const LABELS6 = ["PV", "Attaque", "Défense", "Vitesse", "Atq. Spé.", "Déf. Spé."];
const METHODS = { 0: "Herbes / grotte", 1: "Surf", 2: "Éclate-Roc", 3: "Canne", 4: "Super Canne", 5: "Méga Canne", 6: "Coup d'Boule", 7: "Arbres rares" };
// (Black / White's pixel art to 649; from 650 - the 3DS's - the PokeAPI sprites' own, drawn in the same style)
const playSprite = (n, shiny) => (n > 649 ? "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/"
  : "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-v/black-white/") +
  (shiny ? "shiny/" : "") + n + ".png";

function sprImg(n, shiny, cls) {
  const i = el("img", cls || "sprite");
  i.alt = "";
  if (n > 0 && n <= 807) i.src = playSprite(n, shiny);
  else i.style.visibility = "hidden";
  return i;
}

function hpColor(f) { return f > 0.5 ? "#2f8f5b" : f > 0.2 ? "#c98a1c" : "#d4602e"; }

// The creature shown in the assistant: the team's picked one, or the foe (-1) in a battle.
function shownMon(d) {
  if (live.mon === -1 && d.foe) return d.foe;
  // (the foe chosen, the battle over: the team's first again - team[-1] showed "Pas de monstre.")
  return d.team[Math.max(0, Math.min(live.mon, d.team.length - 1))] || d.foe || null;
}

function drawPlay() {
  const d = live.data;
  const g = state && state.games.find((x) => x.file === state.playing);
  $("playName").textContent = g ? g.title : "En jeu";
  $("playPlace").textContent = d ? d.place || "" : "";
  $("playMoney").hidden = !d || !(d.money >= 0);
  if (d && d.money >= 0) $("playMoney").textContent = d.money.toLocaleString("fr-FR") + " ₽";
  if (g) $("window").style.backgroundImage = g.theme;

  // the team (the foe first in a battle)
  const team = $("playTeam");
  team.textContent = "";
  const rows = d ? (d.foe ? [[-1, d.foe]] : []).concat(d.team.map((m, i) => [i, m])) : [];
  for (const [i, m] of rows) {
    const b = el("button", "tm" + (i === live.mon ? " on" : "") + (i === -1 ? " foe" : ""));
    b.type = "button";
    b.append(sprImg(m.national, m.shiny));
    const t = el("span", "t");
    const n = el("span", "n");
    n.append(el("span", null, (i === -1 ? "En face : " : "") + (m.nickname || m.name)));
    n.append(el("span", null, m.egg ? "Œuf" : "N. " + m.level));
    t.append(n);
    if (!m.egg && m.maxHp > 0) {
      const hp = el("span", "hp");
      const bar = el("i");
      const f = Math.max(0, Math.min(1, m.hp / m.maxHp));
      bar.style.width = Math.round(f * 100) + "%";
      bar.style.background = hpColor(f);
      hp.append(bar);
      t.append(hp);
    }
    if (m.status) t.append(el("span", "st", m.status));
    b.append(t);
    b.title = (i === -1 ? "En face : " : "") + (m.nickname || m.name) + (m.egg ? "" : " · N. " + m.level);
    b.onclick = () => { live.mon = i; live.tab = 0; drawPlay(); };
    team.append(b);
  }
  if (!rows.length) team.append(el("div", "muted", d ? "Pas encore d'équipe." : "En attente du jeu…"));

  // Grand écran's small HUD: the team, an icon and its health each
  const hud = $("bigHud");
  hud.textContent = "";
  for (const m of d ? d.team : []) {
    const s = el("span", "bh");
    s.append(sprImg(m.national, m.shiny));
    if (!m.egg && m.maxHp > 0) {
      const f = Math.max(0, Math.min(1, m.hp / m.maxHp));
      const bar = el("i");
      bar.style.width = Math.round(f * 100) + "%";
      bar.style.background = hpColor(f);
      const hp = el("b");
      hp.append(bar);
      s.append(hp);
    }
    hud.append(s);
  }

  // the middle: the game itself, drawn here (state.inPage: played by Capsule, game.* below)
  const c = $("playCenter");
  const inPage = !!(state && state.inPage);
  c.parentElement.classList.toggle("ingame", inPage);
  $("view-play").classList.toggle("ingame", inPage);
  $("playFloat").textContent = "Quitter le jeu";
  $("playFloat").hidden = !inPage;
  if (inPage) {
    if (!c.contains(game.canvas)) {
      c.textContent = "";
      c.append(game.canvas, game.panel);
    }
    game.connect();
    game.battlePanel();
  } else {
    game.disconnect();
    c.textContent = "";
    if (state && state.playing) c.append(el("div", "small", "Le jeu s'affiche ici…"));
  }
  const keys = $("playKeys");
  // the keys: behind "Touches" (shown or not, kept)
  const keysShown = (() => { try { return localStorage.getItem("capsuleKeys") === "1"; } catch (e) { return false; } })();
  keys.hidden = !keysShown;
  $("playKeysBtn").textContent = keysShown ? "Masquer les touches" : "Touches";
  $("playKeysBtn").setAttribute("aria-expanded", String(keysShown));
  $("playKeysBtn").onclick = (e) => {
    try { localStorage.setItem("capsuleKeys", keysShown ? "0" : "1"); } catch (err) {}
    e.currentTarget.blur();
    drawPlay();
  };
  const K = game.keyLabel;
  const three = inPage && /\.(3ds|cci|cxi|3dsx)$/i.test((state && state.playing) || "");
  const keyRow = three
    ? [[K("UP") + K("LEFT") + K("DOWN") + K("RIGHT"), "Pad circulaire"], ["↑←↓→", "Croix"], [K("A") + " · clic", "A"],
      [K("B") + " · clic droit", "B"], [K("X"), "X"], [K("Y"), "Y"], [K("L") + " / " + K("R"), "L / R"], ["1 / 2", "ZL / ZR"],
      [K("START"), "Start"], [K("SELECT"), "Select"], ["Souris", "Écran tactile"], ["Espace", "Vitesse x1 / rapide"]]
    : inPage
    ? [[K("UP") + K("LEFT") + K("DOWN") + K("RIGHT"), "Déplacer"], [K("A") + " · clic", "A"], [K("B") + " · clic droit", "B"],
      [K("L") + " / " + K("R"), "L / R"], [K("START"), "Start"], [K("SELECT"), "Select"], [K("Y"), "Menu rapide"],
      [K("X"), "Assistant"], ["Espace", "Vitesse x1 / rapide"], ["F2 / F4", "État"], ["Échap", "Options et touches"]]
    : [["Z", "A"], ["X", "B"], ["Entrée", "Start"], ["Retour", "Select"], ["F", "Menu rapide"], ["F1", "Les touches"]];
  if (keys.dataset.row !== JSON.stringify(keyRow)) {
    keys.dataset.row = JSON.stringify(keyRow);
    keys.textContent = "";
    for (const [k, w] of keyRow) {
      const s = el("span");
      s.append(el("kbd", null, k));
      s.append(document.createTextNode(w));
      keys.append(s);
    }
  }

  // the assistant
  const tabs = $("playTabs");
  tabs.textContent = "";
  PLAY_TABS.forEach((label, k) => {
    const b = el("button", k === live.tab ? "on" : "", label);
    b.type = "button";
    b.setAttribute("role", "tab");
    const count = k === 2 && d ? d.itemsLeft : k === 1 && d && d.wild && d.wild.length ? d.missing : 0;
    if (count > 0) b.append(el("i", null, String(count)));
    b.onclick = () => { live.tab = k; drawPlay(); };
    tabs.append(b);
  });
  const pane = $("playPane");
  pane.textContent = "";
  if (!d) {
    pane.append(el("div", "muted", "Les données arrivent dès que le jeu a démarré."));
    return;
  }
  [paneMon, paneZone, paneItems, paneBag, paneMap][live.tab](pane, d);
}

// A foe's types and what hits it how (the core's "types", "weak", "resist", "immune"), as coloured chips.
const TYPE_COLOURS = {
  Normal: "#9a9a7a", Combat: "#b8392f", Fighting: "#b8392f", Vol: "#8f7fe0", Flying: "#8f7fe0", Poison: "#9545a0",
  Sol: "#c9a24e", Ground: "#c9a24e", Roche: "#a8923a", Rock: "#a8923a", Insecte: "#93a51f", Bug: "#93a51f",
  Spectre: "#6a5594", Ghost: "#6a5594", Acier: "#9a9ab8", Steel: "#9a9ab8", Feu: "#e8732a", Fire: "#e8732a",
  Eau: "#5b84e6", Water: "#5b84e6", Plante: "#62b24a", Grass: "#62b24a", "Électrik": "#e3b81c", Electric: "#e3b81c",
  Psy: "#e8507a", Psychic: "#e8507a", Glace: "#7fc9c9", Ice: "#7fc9c9", Dragon: "#6a3ee8", "Ténèbres": "#6a5446",
  Dark: "#6a5446", "Fée": "#e08fb0", Fairy: "#e08fb0",
};
function typeChip(name, x) {
  const c = el("span", "tchip", x === undefined ? name : name + " ×" + (x === 25 ? "¼" : x === 50 ? "½" : x / 100));
  c.style.background = TYPE_COLOURS[name] || "#777";
  return c;
}
function matchups(m) {
  const box = el("div", "matchups");
  const row = (label, list, withX) => {
    if (!list || !list.length) return;
    const r = el("div", "mrow");
    r.append(el("span", "mlabel", label));
    const chips = el("div", "mchips");
    for (const t of list) chips.append(typeof t === "string" ? typeChip(t) : typeChip(t.type, withX ? t.x : undefined));
    r.append(chips);
    box.append(r);
  };
  row("Type", m.types, false);
  row("Faible à", m.weak, true);
  row("Résiste à", m.resist, true);
  row("Immunisé", m.immune, false);
  return box;
}

function paneMon(pane, d) {
  const m = shownMon(d);
  if (!m) { pane.append(el("div", "muted", "Pas de monstre.")); return; }
  const who = el("div", "who");
  who.style.display = "flex";
  who.style.alignItems = "center";
  who.style.gap = "12px";
  who.append(sprImg(m.national, m.shiny, "sprite big"));
  const t = el("div");
  t.append(el("div", "lead", (m.nickname || m.name) + (m.shiny ? " ★" : "")));
  const sub = [m.egg ? "Œuf" : "N. " + m.level];
  if (m.nature) sub.push(m.nature);
  if (m.ivs) sub.push("IV " + m.ivs.reduce((a, b) => a + b, 0));
  if (m.item) sub.push(m.item);
  t.append(el("div", "muted", sub.join(" · ")));
  who.append(t);
  pane.append(who);
  if (m.types && m.types.length) pane.append(matchups(m));
  if (m.ivs) {
    const g = el("div", "ivgrid");
    for (const h of ["", "STAT", "IV", "", "EV"]) g.append(el("span", "h", h));
    for (const i of ORDER6) {
      const up = m.natureUp === i, down = m.natureDown === i;
      g.append(el("span", "l" + (up ? " up" : down ? " down" : ""), LABELS6[i] + (up ? " +" : down ? " −" : "")));
      g.append(el("b", null, m.stats && m.stats[i] !== undefined ? String(m.stats[i]) : "–"));
      g.append(el("span", "n", String(m.ivs[i])));
      const meter = el("div", "meter");
      const bar = el("i");
      bar.style.width = Math.round(m.ivs[i] / 31 * 100) + "%";
      bar.style.background = m.ivs[i] >= 25 ? "#2f8f5b" : m.ivs[i] >= 12 ? "#c98a1c" : "#d4602e";
      meter.append(bar);
      g.append(meter);
      g.append(el("span", "n", m.evs && m.evs[i] !== undefined ? String(m.evs[i]) : "–"));
    }
    pane.append(g);
  }
  if (m.hiddenPower) pane.append(el("div", "muted", "Puissance Cachée : " + m.hiddenPower));
  if (m.moves && m.moves.length) {
    pane.append(el("div", "caps", "Attaques"));
    const mv = el("div", "moves");
    for (const x of m.moves) {
      const s = el("span", null, x.name);
      s.append(el("small", null, x.pp + " PP"));
      mv.append(s);
    }
    pane.append(mv);
  }
  const steps = (m.nextMoves || []).map((x, i) => ({ lv: x.level, k: i, when: "N. " + x.level, what: x.name, how: "", dex: 0 }))
    .concat((m.evolutions || []).map((e, i) => ({ lv: e.level > 0 ? e.level : 999, k: 100 + i, when: e.level > 0 ? "N. " + e.level : "Évol.",
      what: "→ " + e.name, how: e.level > 0 && e.how === "N. " + e.level ? "" : e.how, dex: e.national })))
    .sort((a, b) => a.lv - b.lv || a.k - b.k);
  if (steps.length) {
    pane.append(el("div", "caps", "Prochains paliers"));
    const list = el("div", "list");
    for (const s of steps) {
      const row = el("div", "step" + (s.dex ? " evo" : ""));
      row.append(el("em", null, s.when));
      if (s.dex) row.append(sprImg(s.dex, false));
      row.append(el("b", null, s.what));
      if (s.how) row.append(el("small", null, s.how));
      list.append(row);
    }
    pane.append(list);
  }
}

function paneZone(pane, d) {
  if (!d.wild || !d.wild.length) { pane.append(el("div", "muted", "Pas de monstre sauvage ici.")); return; }
  const left = d.missing || 0;
  pane.append(el("div", "lead " + (left ? "todo" : "done"), left === 0 ? "Tout est attrapé ici !" : left === 1 ? "1 monstre pas encore attrapé ici" : left + " monstres pas encore attrapés ici"));
  for (const m of d.wild) {
    pane.append(el("div", "caps", m.methodId >= 100 ? m.method || "Autre" : METHODS[m.methodId] || m.method || "Autre"));
    const list = el("div", "list");
    for (const w of m.mons || []) {
      const row = el("div", "li");
      row.append(sprImg(w.national, false));
      const t = el("span", "grow");
      t.append(el("b", null, w.name));
      t.append(el("small", null, "N. " + w.minLevel + (w.maxLevel !== w.minLevel ? "-" + w.maxLevel : "")));
      row.append(t);
      row.append(el("span", "tag2 " + (w.caught ? "done" : "todo"), w.caught ? "attrapé" : "à attraper"));
      row.append(el("small", null, w.percent + " %"));
      list.append(row);
    }
    pane.append(list);
  }
}

function paneItems(pane, d) {
  const items = d.items || [];
  if (!items.length) { pane.append(el("div", "muted", "Pas d'objet repéré ici.")); return; }
  const left = d.itemsLeft || 0;
  pane.append(el("div", "lead " + (left ? "todo" : "done"), left === 0 ? "Tous les objets d'ici sont pris !" : left === 1 ? "1 objet à récupérer ici" : left + " objets à récupérer ici"));
  const list = el("div", "list");
  for (const it of items) {
    const row = el("div", "li" + (it.got ? " got" : ""));
    const t = el("span", "grow");
    t.append(el("b", null, it.name));
    row.append(t);
    row.append(el("span", "tag2 " + (it.got ? "done" : "todo"), it.got ? "pris" : it.kind));
    list.append(row);
  }
  pane.append(list);
}

// CARTE: the region map with the player (the core's, refreshed every few seconds); a click on a place asks the game
// for its wild monster and items ("z x y" in the picture's pixels), shown under it.
function refreshMap() {
  if (Date.now() - live.mapAt < 3000 && live.mapUrl) return;
  live.mapAt = Date.now();
  fetch("/api/assistmap").then((r) => (r.ok ? r.blob() : null)).then((b) => {
    if (!b) return;
    if (live.mapUrl) URL.revokeObjectURL(live.mapUrl);
    live.mapUrl = URL.createObjectURL(b);
    const img = document.getElementById("assistMapImg");
    if (img) img.src = live.mapUrl;
  }).catch(() => {});
}
function paneMap(pane) {
  refreshMap();
  const img = el("img", "assistmap");
  img.id = "assistMapImg";
  img.alt = "Carte";
  if (live.mapUrl) img.src = live.mapUrl;
  img.title = "Clique sur un endroit : ses Pokémon et ses objets";
  img.onclick = (e) => {
    if (!img.naturalWidth) return;
    const r = img.getBoundingClientRect();
    const x = Math.floor((e.clientX - r.left) * img.naturalWidth / r.width);
    const y = Math.floor((e.clientY - r.top) * img.naturalHeight / r.height);
    live.zoneAsked = Date.now();
    if (window.capsuleSend) window.capsuleSend("z " + x + " " + y);
  };
  pane.append(img);
  const z = live.zone;
  if (!z) { pane.append(el("div", "muted", "Ta tête montre où tu es. Clique sur un endroit pour voir ses Pokémon et ses objets.")); return; }
  if (!z.place) { pane.append(el("div", "muted", "Rien de connu à cet endroit.")); return; }
  pane.append(el("div", "zonehead", z.place + (z.here ? " · tu es ici" : "")));
  const wild = el("div");
  if (z.wild && z.wild.length) paneZone(wild, z);
  else wild.append(el("div", "muted", "Pas de Pokémon sauvage."));
  pane.append(wild);
  const items = el("div");
  if (z.items && z.items.length) paneItems(items, z);
  else items.append(el("div", "muted", "Pas d'objet repéré."));
  pane.append(items);
}
window.capsuleZone = (z) => { live.zone = z; if (live.tab === 4 && window.capsuleView === "play") drawPlay(); };

function paneBag(pane, d) {
  const pockets = (d.bag || []).filter((p) => p.items && p.items.length);
  if (!pockets.length) { pane.append(el("div", "muted", "Le sac est vide.")); return; }
  for (const p of pockets) {
    pane.append(el("div", "caps", p.pocket));
    const list = el("div", "list");
    for (const it of p.items) {
      const row = el("div", "li");
      const t = el("span", "grow");
      t.append(el("b", null, it.name));
      row.append(t);
      row.append(el("small", null, "× " + it.count));
      list.append(row);
    }
    pane.append(list);
  }
}

// While a game runs: this page (the games' one when it closes), the data twice a second, redrawn when it changed.
async function playTick() {
  const playing = !!(state && state.playing);
  if (playing !== live.was) {
    live.was = playing;
    if (playing) { live.mon = 0; live.tab = 0; live.data = null; live.last = ""; live.zone = null; live.mapUrl = ""; live.mapAt = 0; }
    if (typeof show === "function") show(playing ? "play" : window.capsuleView === "play" ? "games" : window.capsuleView);
  }
  if (!playing) return;
  if (live.tab === 4 && window.capsuleView === "play") refreshMap();
  try {
    const text = await (await fetch("/api/assist")).text();
    if (text === live.last) return;
    live.last = text;
    const d = JSON.parse(text);
    live.data = d && Array.isArray(d.team) ? d : null;
    if (live.data && live.data.foe && live.was && live.mon !== -1 && live.tab === 0 && !live.battle) live.mon = -1; // a battle: the foe first
    live.battle = !!(live.data && live.data.foe);
    if (!live.battle && live.mon === -1) live.mon = 0; // the battle over: the team's first highlighted again
    if (window.capsuleView === "play") drawPlay();
  } catch (e) {}
  game.battlePanel();
}
setInterval(playTick, 500);

// The game's slot, told to Capsule.exe whenever it moves or shows / hides: the game's picture is made for its size (in the page's
// pixels, with the page's devicePixelRatio). Hidden (another page, no game): w = 0.
let slotSent = "";
function sendSlot() {
  const slot = $("playCenter");
  const shown = window.capsuleView === "play" && state && state.playing && state.inPage && !document.hidden;
  const r = slot.getBoundingClientRect();
  const v = shown && r.width > 0 ? { x: Math.round(r.left), y: Math.round(r.top), w: Math.round(r.width), h: Math.round(r.height) } : { x: 0, y: 0, w: 0, h: 0 };
  const body = { x: String(v.x), y: String(v.y), w: String(v.w), h: String(v.h), scale: String(Math.round((window.devicePixelRatio || 1) * 1000)) };
  const key = JSON.stringify(body);
  if (key === slotSent) return;
  slotSent = key;
  api("/api/gamerect", body).catch(() => { slotSent = ""; });
}
new ResizeObserver(sendSlot).observe($("playCenter"));
window.addEventListener("resize", sendSlot);
document.addEventListener("visibilitychange", sendSlot);
setInterval(sendSlot, 250); // the page changed, a game started or ended: cheap, only sent when it changed

$("playFloat").onclick = async () => { // "Quitter le jeu": its save written, then sent up
  await api("/api/stop", {});
};


// ---- The game played by Capsule itself (state.inPage; player.go): its pictures from /ws/game into a canvas, the keys,
// the pad and the mouse back. Keys: Z Q S D (as the letters read, AZERTY or not) or the arrows to move, R A and T B
// (or, on a GBA game, the mouse's left and right buttons on the picture; on a DS the mouse is its touch screen), A / E
// L / R, Entrée Start, Retour Select, F Y (quick menu), Tab X (the assistant: the core asks for it), 1 / 2 L2 / R2,
// Espace fast-forward (held), F2 / F4 save / load the state.
const game = (() => {
  const KEY = { B: 1, Y: 2, SELECT: 4, START: 8, UP: 16, DOWN: 32, LEFT: 64, RIGHT: 128, A: 256, X: 512, L: 1024, R: 2048, L2: 4096, R2: 8192, L3: 16384, R3: 32768 };
  // always there: the arrows, the pad's Entrée, 1 / 2
  const BY_CODE = {
    ArrowUp: KEY.UP, ArrowDown: KEY.DOWN, ArrowLeft: KEY.LEFT, ArrowRight: KEY.RIGHT,
    NumpadEnter: KEY.START, Digit1: KEY.L2, Digit2: KEY.R2,
  };
  // TOUCHES: each button's key, the player's to change (the options, kept in this PC's page storage). A key is its
  // letter as it reads (an AZERTY's Z is where a QWERTY has W), else its code.
  const BINDS = [["UP", "Haut", "z"], ["DOWN", "Bas", "s"], ["LEFT", "Gauche", "q"], ["RIGHT", "Droite", "d"],
    ["A", "A", "r"], ["B", "B", "t"], ["L", "L", "a"], ["R", "R", "e"], ["START", "Start", "Enter"],
    ["SELECT", "Select", "Backspace"], ["Y", "Menu rapide", "f"], ["X", "Assistant", "Tab"],
    ["R3", "Dézoomer (stick droit)", "c"]];
  const RESERVED = ["Escape", "Space", "F2", "F4", "F11", "-", "+", "=", "1", "2", "&", "é"];
  let binds = {};
  try { binds = JSON.parse(localStorage.getItem("capsuleKeys") || "{}") || {}; } catch (e) { binds = {}; }
  const bindOf = (action) => binds[action] || BINDS.find((b) => b[0] === action)[2];
  const letterOf = (e) => (e.key && e.key.length === 1 ? e.key.toLowerCase() : "");
  const idOf = (e) => letterOf(e) || e.code;
  const keyOf = (e) => {
    if (BY_CODE[e.code]) return BY_CODE[e.code];
    const id = idOf(e);
    const b = BINDS.find((x) => bindOf(x[0]) === id);
    return b ? KEY[b[0]] : 0;
  };
  const keyName = (id) => ({ Enter: "Entrée", Backspace: "Retour", Tab: "Tab", ShiftLeft: "Maj gauche", ShiftRight: "Maj droite",
    ControlLeft: "Ctrl", ArrowUp: "↑", ArrowDown: "↓", ArrowLeft: "←", ArrowRight: "→" })[id] || (id.length === 1 ? id.toUpperCase() : id.replace(/^Key|^Digit|^Numpad/, ""));
  let listening = ""; // the button whose new key is awaited
  function setBind(action, id) {
    for (const b of BINDS) if (b[0] !== action && bindOf(b[0]) === id) binds[b[0]] = bindOf(action); // swapped
    binds[action] = id;
    try { localStorage.setItem("capsuleKeys", JSON.stringify(binds)); } catch (e) {}
  }
  const downByCode = {}; // what each physical key pressed (its letter may read otherwise as it's let go, Maj)
  // a standard pad: bottom A, right B, left Y, top X, the shoulders and triggers, Back / Start, the cross
  // (the right stick's click: R3 - a GBA game's ZOOM OUT in EXPAND, the bridge's)
  const PAD = [KEY.A, KEY.B, KEY.Y, KEY.X, KEY.L, KEY.R, KEY.L2, KEY.R2, KEY.SELECT, KEY.START, 0, KEY.R3, KEY.UP, KEY.DOWN, KEY.LEFT, KEY.RIGHT];
  // WebGL 2 when it can (screenfx.js: the look, the weather and the night's lights), else the frames as they are
  let canvas = document.createElement("canvas");
  const fx = window.makeScreenFx ? makeScreenFx(canvas) : null;
  if (!fx) canvas = document.createElement("canvas");
  canvas.className = "gamecanvas";
  canvas.width = 240;
  canvas.height = 160;
  const g = fx ? null : canvas.getContext("2d", { alpha: false });
  let frameW = 240, frameH = 160;
  let ws = null, image = null, held = 0, padHeld = 0, sent = -1, speed = 1, sentSpeed = 0, lastFast = 2, mouseDown = false;
  // VUE 3D (an essay, this page's own setting): a GBA game's map raised in relief, at an angle, with its shadows
  let relief3D = false, sentRelief = null;
  try { relief3D = localStorage.getItem("capsuleRelief3D") === "1"; } catch (e) {}
  // JOUER ENSEMBLE (GBA games): the game's co-op page, as the player sends it ("c <json>": offered, row, open, title, rows)
  let coop = { offered: false, open: false, rows: [] }, coopSel = 0;
  // OPTIONS: the extras ("o <json>": options.go's gameOptions), changed with "o <key> <value>"
  let opts = null, optSel = 0, evts = null; // evts: ÉVÉNEMENTS ("e <json>": pd_events.inc's list)
  const LOOKS = [[0, "Original"], [2, "Télé CRT"]]; // options.go's LOOK values
  // options.go's ZOOM (-3 to -5: a DS game's farthest; a GBA game stops at -3)
  const ZOOMS = [[-5, "Dézoom maximal"], [-4, "Très, très loin"], [-3, "Très loin"], [-2, "Très dézoomé"], [-1, "Dézoomé"], [0, "Normal"], [1, "Zoomé"]];
  // ZOOM: one step farther (-1) or closer (+1), from the buttons or - / +
  function zoomBy(d) {
    if (!opts) return;
    const z = Math.max(-5, Math.min(1, (opts.zoom || 0) + d));
    if (z !== (opts.zoom || 0)) send("o zoom " + z);
  }
  const DIFFICULTIES = ["Normale", "Difficile", "Extrême"];
  const SEASONS = ["Non", "5e génération (chaque mois)", "Calendrier", "Toujours le printemps", "Toujours l'été",
    "Toujours l'automne", "Toujours l'hiver", "Toutes les 20 minutes", "Selon le lieu"];
  // look, weatherFx, battleSprites, dsWeather, dynWeather, nature, seasons, follower (options.go's same three)
  const PRESETS = [
    ["Performance", [0, false, false, false, false, false, 0, false]],
    ["Équilibré", [0, true, true, true, false, false, 0, true]],
    ["Graphismes et effets", [0, true, true, true, true, true, 1, true]],
  ];
  let resetArmed = false;
  const RES3DS = ["Normale", "HD ×2", "HD ×3"];
  function optItems() {
    if (!opts) return [];
    const bw = opts.haveBW ? "" : "Mets une cartouche DS de 5e génération dans « roms »";
    const hg = opts.haveHGSS ? "" : "Mets une cartouche DS de 4e génération dans « roms »";
    // PRÉRÉGLAGE GRAPHIQUE: the phones' three (options.go's "preset"), Personnalisé when changed by hand
    const now = [opts.look, opts.weatherFx, opts.battleSprites, opts.dsWeather, opts.dynWeather, opts.nature, opts.seasons, opts.follower].join();
    const preset = PRESETS.findIndex((p) => p[1].join() === now);
    return [
      ...(is3DS() ? [{ key: "res3ds", name: "Qualité 3D", value: RES3DS[(opts.res3ds || 1) - 1],
        hint: "La 3D calculée en plus de détails · au prochain lancement du jeu (Quitter le jeu, puis le relancer) · plus lourd pour le PC" }] : []),
      { key: "preset", name: "Préréglage graphique", value: preset < 0 ? "Personnalisé" : PRESETS[preset][0],
        hint: "Le rendu, la météo, les sprites animés et le monstre qui suit d'un coup" },
      { key: "look", name: "Rendu de l'image", value: (LOOKS.find((l) => l[0] === opts.look) || LOOKS[0])[1], hint: fx ? "" : "Demande WebGL 2" },
      { key: "difficulty", name: "Difficulté des dresseurs", value: DIFFICULTIES[opts.difficulty || 0],
        hint: ["Comme le jeu", "IV au maximum, le dresseur ouvre avec son meilleur monstre contre le tien, pas de changement quand le sien tombe, champions d'arène +50 % de l'écart avec ton niveau le plus haut",
          "Pareil, plus des EV sur leurs meilleures stats, champions d'arène +75 % de l'écart"][opts.difficulty || 0] + " · jeux GBA d'origine" },
      { key: "ffSound", name: "Son en accéléré", on: opts.ffSound, hint: "La musique et les bruitages à vitesse normale quand le jeu va vite" },
      { key: "ffSprites", name: "Sprites en accéléré", on: opts.ffSprites, hint: "Les Pokémon animés des combats à vitesse normale quand le jeu va vite" },
      ...(state && /\.nds$/i.test(state.playing || "") ? [{ key: "dsSmall", name: "Écran tactile en petit", on: opts.dsSmall,
        hint: "Le 2e écran toujours visible, en petit en bas à droite (au lieu d'un seul écran) · clique dessus" }] : []),
      { key: "volume", name: "Volume du jeu", value: (opts.volume ?? 100) + " %", hint: "Aussi le curseur « Son » en haut" },
      { key: "zoom", name: "Zoom de l'image", value: (ZOOMS.find((z) => z[0] === (opts.zoom || 0)) || ZOOMS[5])[1], hint: "Sur la carte des jeux GBA et DS · touches - et + · C ou clic du stick droit : dézoomer d'un coup" },
      { key: "weatherFx", name: "Météo et lumières", on: opts.weatherFx, hint: fx ? "Pluie, neige, brume, nuit, fenêtres éclairées" : "Demande WebGL 2" },
      { key: "relief3D", name: "Vue 3D (essai)", on: relief3D, hint: fx ? "Jeux GBA : la carte en relief, vue de biais, avec ses ombres · un essai, à couper si ça gêne" : "Demande WebGL 2" },
      { key: "battleSprites", name: "Sprites animés en combat", on: opts.battleSprites, hint: bw },
      { key: "follower", name: "Monstre qui suit", on: opts.follower, hint: hg },
      { key: "dsWeather", name: "Météo DS", on: opts.dsWeather, hint: hg },
      { key: "dynWeather", name: "Météo dynamique", on: opts.dynWeather, hint: opts.dsWeather ? hg : "Avec la météo DS" },
      { key: "nature", name: "Nature vivante", on: opts.nature, hint: "Lucioles, étoiles filantes, brume, pluie entendue" },
      { key: "seasons", name: "Saisons", value: SEASONS[opts.seasons] || "Non", hint: hg },
    ].concat(BINDS.map((b) => ({
      key: "bind", action: b[0], name: "Touche : " + b[1], value: listening === b[0] ? "Appuie sur une touche…" : keyName(bindOf(b[0])),
      hint: listening === b[0] ? "Échap pour annuler" : "",
    })), [{ key: "bindsReset", name: "Touches par défaut", value: "Remettre", hint: "ZQSD, R / T (A / B), A / E (L / R)" },
      { key: "reset", name: "Redémarrer le jeu", value: resetArmed ? "Confirmer" : "Redémarrer",
        hint: resetArmed ? "Clique encore : ce qui n'est pas sauvegardé dans le jeu sera perdu" : "Ce qui n'est pas sauvegardé dans le jeu sera perdu" }]
    ).concat((evts && evts.events || []).map((e) => ({
      key: "event", id: e.id, have: e.have, name: "Événement : " + e.monster, value: e.have ? "Reçu" : "Recevoir",
      hint: e.item + " · " + e.where + " · " + e.when,
    })));
  }
  function drawOpts() {
    const items = optItems();
    optSel = Math.min(optSel, Math.max(0, items.length - 1));
    $("optRows").replaceChildren(...items.map((it, i) => {
      const b = el("button", i === optSel ? "sel" : "");
      b.type = "button";
      b.append(el("span", "val", it.value ?? (it.on ? "Oui" : "Non")), document.createTextNode(it.name));
      if (it.hint) b.append(el("span", "hint", it.hint));
      b.addEventListener("click", () => { optSel = i; optToggle(it); });
      return b;
    }));
  }
  function optToggle(it) {
    if (it.key === "bind") { listening = it.action; drawOpts(); return; }
    if (it.key === "relief3D") {
      relief3D = !relief3D;
      try { localStorage.setItem("capsuleRelief3D", relief3D ? "1" : "0"); } catch (e) {}
      sendKeys();
      drawOpts();
      return;
    }
    if (it.key === "bindsReset") { binds = {}; try { localStorage.removeItem("capsuleKeys"); } catch (e) {} drawOpts(); return; }
    if (it.key === "event") { if (!it.have) send("o events " + it.id); return; }
    if (it.key === "reset") {
      if (!resetArmed) { resetArmed = true; drawOpts(); setTimeout(() => { resetArmed = false; if (optsShown()) drawOpts(); }, 4000); return; }
      resetArmed = false;
      send("o reset");
      $("optSheet").hidden = true;
      return;
    }
    if (it.key === "preset") {
      const now = [opts.look, opts.weatherFx, opts.battleSprites, opts.dsWeather, opts.dynWeather, opts.nature, opts.seasons, opts.follower].join();
      const at = PRESETS.findIndex((p) => p[1].join() === now);
      send("o preset " + ((at + 1) % PRESETS.length));
      return;
    }
    if (it.key === "seasons") send("o seasons " + ((opts.seasons + 1) % SEASONS.length));
    else if (it.key === "difficulty") send("o difficulty " + (((opts.difficulty || 0) + 1) % 3));
    else if (it.key === "volume") send("o volume " + ((opts.volume ?? 100) <= 0 ? 100 : Math.max(0, Math.round(((opts.volume ?? 100) - 25) / 25) * 25)));
    else if (it.key === "res3ds") { send("o res3ds " + (((opts.res3ds || 1) % 3) + 1)); toast("Au prochain lancement du jeu"); }
    else if (it.key === "zoom") send("o zoom " + ((opts.zoom || 0) >= 1 ? -5 : (opts.zoom || 0) + 1));
    else if (it.key === "look") send("o look " + LOOKS[(LOOKS.findIndex((l) => l[0] === opts.look) + 1) % LOOKS.length][0]);
    else send("o " + it.key + " " + (it.on ? 0 : 1));
  }
  // RÉGLAGES DE CE JEU: the first time a game starts (for this account), its graphics, difficulty (GBA) and 3D quality
  // (3DS) asked for; kept for it ("o keep"), changed later in Options
  let askSettings = false, settingsSheet = null, res3dsAtStart = 0;
  function showSettings() {
    if (!askSettings || !opts) return;
    if (!settingsSheet) {
      settingsSheet = el("div", "coopsheet setsheet");
      settingsSheet.setAttribute("role", "dialog");
      $("playCenter").parentElement.append(settingsSheet);
      res3dsAtStart = opts.res3ds || 1;
    }
    const playing = (state && state.playing) || "";
    const gba = /\.gba$/i.test(playing), three = is3DS();
    const now = [opts.look, opts.weatherFx, opts.battleSprites, opts.dsWeather, opts.dynWeather, opts.nature, opts.seasons, opts.follower].join();
    const preset = PRESETS.findIndex((p) => p[1].join() === now);
    const group = (title, hint, choices, current, onPick) => {
      const g = el("div", "setgroup");
      g.append(el("div", "settitle", title));
      if (hint) g.append(el("div", "hint", hint));
      const row = el("div", "setchoices");
      choices.forEach((c, i) => {
        const b = el("button", "chip btn" + (i === current ? " on" : ""), c);
        b.type = "button";
        b.onclick = () => onPick(i);
        row.append(b);
      });
      g.append(row);
      return g;
    };
    const parts = [el("div", "coopsheet-head"), el("div", "small", "Enregistrés pour ce jeu et ton profil : tu les retrouveras à chaque partie. Modifiables ensuite dans Options.")];
    parts[0].append(el("h2", "", "Réglages de ce jeu"));
    parts.push(group("Graphismes", preset < 0 ? "Personnalisés" : "", PRESETS.map((p) => p[0]), preset, (i) => send("o preset " + i)));
    if (gba) parts.push(group("Difficulté des dresseurs", "Jeux GBA d'origine", DIFFICULTIES, opts.difficulty || 0, (i) => send("o difficulty " + i)));
    if (three) parts.push(group("Qualité 3D", (opts.res3ds || 1) !== res3dsAtStart ? "Au prochain lancement du jeu" : "", RES3DS, (opts.res3ds || 1) - 1, (i) => send("o res3ds " + (i + 1))));
    const go = el("button", "chip btn primary", "Jouer avec ces réglages");
    go.type = "button";
    go.onclick = () => {
      send("o keep");
      askSettings = false;
      settingsSheet.remove();
      settingsSheet = null;
      if ((opts.res3ds || 1) !== res3dsAtStart) toast("Qualité 3D : relance le jeu pour l'appliquer");
    };
    parts.push(go);
    settingsSheet.replaceChildren(...parts);
  }
  // the pad / the keyboard on it: up / down a group, left / right its choice, A plays (none goes to the game)
  let setRow = 0, setPrev = 0;
  function settingsKeys(k) {
    if (!settingsSheet) { setPrev = 0; return k; }
    const v = k & (DIRS | KEY.A), edge = v & ~setPrev;
    setPrev = v;
    const groups = [...settingsSheet.querySelectorAll(".setgroup")];
    const go = settingsSheet.querySelector(".primary");
    const rows = groups.length + 1;
    if (edge & KEY.DOWN) setRow = Math.min(rows - 1, setRow + 1);
    if (edge & KEY.UP) setRow = Math.max(0, setRow - 1);
    if (edge & (KEY.LEFT | KEY.RIGHT) && setRow < groups.length) {
      const chips = [...groups[setRow].querySelectorAll(".chip")];
      const at = Math.max(0, chips.findIndex((c) => c.classList.contains("on")));
      const to = chips[Math.max(0, Math.min(chips.length - 1, at + (edge & KEY.RIGHT ? 1 : -1)))];
      if (to) to.click();
    }
    if ((edge & KEY.A) && go) go.click();
    groups.forEach((g, i) => g.classList.toggle("sel", i === setRow));
    if (go) go.classList.toggle("sel", setRow === groups.length);
    return k & ~(DIRS | KEY.A);
  }
  function optsShown() { return !$("optSheet").hidden; }
  function openOpts() { $("optSheet").hidden = false; optSel = 0; listening = ""; send("o events"); drawOpts(); }
  // VOLUME: the slider over the game (sent as it moves, kept by the player's host.ini)
  $("playVolRange").addEventListener("input", (e) => {
    $("playVolPct").textContent = e.target.value + " %";
    send("o volume " + e.target.value);
  });
  $("playVolRange").addEventListener("change", (e) => e.target.blur()); // the keys back to the game
  // VITESSE: x1..x4, the buttons over the game (Espace: x1, or back to the last faster one)
  function setSpeed(v) {
    speed = v;
    if (v > 1) lastFast = v;
    document.querySelectorAll("#playSpeed button").forEach((b) => b.classList.toggle("on", +b.dataset.v === v));
    sendKeys();
  }
  document.querySelectorAll("#playSpeed button").forEach((b) => b.addEventListener("click", () => { setSpeed(+b.dataset.v); b.blur(); }));
  $("playZoomOut").onclick = () => zoomBy(-1);
  $("playZoomIn").onclick = () => zoomBy(1);
  $("playPC").addEventListener("click", (e) => { send("o pc"); e.currentTarget.blur(); });
  // A 3DS game on one screen (kept between games), the other one on demand (its L3)
  const oneScreen = () => { try { return localStorage.getItem("capsule3dsOne") === "1"; } catch (e) { return false; } };
  function showOne() {
    const three = is3DS();
    $("playOne").hidden = !three;
    $("playSwap").hidden = !three || !oneScreen();
    $("playOne").textContent = oneScreen() ? "Deux écrans" : "Un écran";
    battlePanel();
  }
  $("playOne").addEventListener("click", (e) => {
    try { localStorage.setItem("capsule3dsOne", oneScreen() ? "0" : "1"); } catch (err) {}
    send("one " + (oneScreen() ? 1 : 0));
    showOne();
    e.currentTarget.blur();
  });
  $("playSwap").addEventListener("click", (e) => {
    held |= 1 << 14; // L3: Azahar swaps the screens
    sendKeys();
    setTimeout(() => { held &= ~(1 << 14); sendKeys(); }, 120);
    e.currentTarget.blur();
  });
  $("playOpts").addEventListener("click", () => (optsShown() ? ($("optSheet").hidden = true) : openOpts()));
  $("optClose").addEventListener("click", () => { $("optSheet").hidden = true; });

  function playing() { return window.capsuleView === "play" && state && state.inPage; }
  function send(m) { if (ws && ws.readyState === 1) ws.send(m); }
  window.capsuleSend = send;
  // a 3DS game: the circle pad (ZQSD's directions, or a pad's left stick) and the C-stick (its right stick)
  const is3DS = () => !!(state && /\.(3ds|cci|cxi|3dsx)$/i.test(state.playing || ""));
  const DIRS = KEY.UP | KEY.DOWN | KEY.LEFT | KEY.RIGHT;
  let padStick = [[0, 0], [0, 0]], sentStick = ["", ""];
  function sendSticks() {
    if (panelActive) { // (the battle's panel takes the directions: the game gets none)
      for (let s = 0; s < 2; s++) if (sentStick[s] !== "0 0") { sentStick[s] = "0 0"; send("j " + s + " 0 0"); }
      return;
    }
    const kb = held & DIRS & keyStick;
    for (let s = 0; s < 2; s++) {
      let [x, y] = padStick[s];
      if (s === 0 && kb) {
        x = (kb & KEY.RIGHT ? 1 : 0) - (kb & KEY.LEFT ? 1 : 0);
        y = (kb & KEY.DOWN ? 1 : 0) - (kb & KEY.UP ? 1 : 0);
        if (x && y) { x *= 0.7071; y *= 0.7071; }
      }
      const m = Math.round(x * 32767) + " " + Math.round(y * 32767);
      if (m !== sentStick[s]) { sentStick[s] = m; send("j " + s + " " + m); }
    }
  }
  let keyStick = 0; // the directions held on the letters (ZQSD): the circle pad on a 3DS, the cross elsewhere
  function sendKeys() {
    sendSticks();
    const k = settingsKeys(panelKeys(((held & ~keyStick) | padHeld | (panelActive ? held & keyStick : 0)) & 0xFFFF));
    if (k !== sent) { sent = k; send("k " + k); }
    if (speed !== sentSpeed) { sentSpeed = speed; send("f " + speed); }
    if (relief3D !== sentRelief && fx) { sentRelief = relief3D; send("r " + (relief3D ? 1 : 0)); }
  }
  // a frame: w, h, its RGBA, then the scene after it (a count and lr_scene's int32s, a count and lr_lights' 5 floats each)
  function draw(buf) {
    const v = new DataView(buf);
    const w = v.getUint32(0, true), h = v.getUint32(4, true);
    if (!w || !h || buf.byteLength < 8 + w * h * 4) return;
    if (w !== frameW || h !== frameH) { frameW = w; frameH = h; fit(); }
    if (fx) {
      let at = 8 + w * h * 4;
      const scene = [], lights = [];
      let relief = null;
      if (buf.byteLength >= at + 4) {
        const n = v.getUint32(at, true); at += 4;
        for (let i = 0; i < n && at + 4 <= buf.byteLength; i++, at += 4) scene.push(v.getInt32(at, true));
        if (at + 4 <= buf.byteLength) {
          const k = v.getUint32(at, true); at += 4;
          for (let i = 0; i < k * 5 && at + 4 <= buf.byteLength; i++, at += 4) lights.push(v.getFloat32(at, true));
        }
        // VUE 3D: the relief's size, the frame's 0..1 it covers, its bytes
        if (at + 24 <= buf.byteLength) {
          const rw = v.getUint32(at, true), rh = v.getUint32(at + 4, true);
          const rect = [v.getFloat32(at + 8, true), v.getFloat32(at + 12, true), v.getFloat32(at + 16, true), v.getFloat32(at + 20, true)];
          at += 24;
          if (relief3D && rw > 0 && rh > 0 && at + rw * rh <= buf.byteLength) relief = { w: rw, h: rh, rect, bytes: new Uint8Array(buf, at, rw * rh) };
        }
      }
      fx.sharp = is3DS();
      fx.draw(w, h, new Uint8Array(buf, 8, w * h * 4), scene, lights, opts ? opts.look : 0, opts ? opts.weatherFx : true, relief);
      return;
    }
    if (canvas.width !== w || canvas.height !== h || !image) {
      canvas.width = w;
      canvas.height = h;
      image = g.createImageData(w, h);
    }
    image.data.set(new Uint8Array(buf, 8, w * h * 4));
    g.putImageData(image, 0, 0);
  }
  // the picture as big as the slot holds, its own shape kept, crisp
  function fit() {
    const box = $("playCenter").getBoundingClientRect();
    if (!box.width || !frameW) return;
    // (a 3DS game on one screen: the battle panel's room under the picture)
    const room = panelRoom() ? Math.max(130, Math.min(230, box.height * 0.32)) : 0;
    const s = Math.min(box.width / frameW, (box.height - room) / frameH);
    const cw = Math.floor(frameW * s), ch = Math.floor(frameH * s);
    canvas.style.width = cw + "px";
    canvas.style.height = ch + "px";
    canvas.style.marginBottom = room + "px";
    requestAnimationFrame(placePanel);
    if (fx) { // the shader draws at the screen's own pixels
      const dpr = window.devicePixelRatio || 1;
      canvas.width = Math.max(1, Math.round(cw * dpr));
      canvas.height = Math.max(1, Math.round(ch * dpr));
    }
  }
  new ResizeObserver(fit).observe($("playCenter"));

  let reported = 0, drawnCount = 0, drawnSince = performance.now(), drawnLogs = 0;
  const plog = (m) => { try { fetch("/api/pagelog", { method: "POST", body: m }); } catch (e) {} };
  window.addEventListener("error", (e) => plog("error " + e.message + " " + (e.filename || "") + ":" + (e.lineno || "")));
  window.addEventListener("unhandledrejection", (e) => plog("rejection " + (e.reason && e.reason.stack || e.reason)));
  // FPS: the emulator's (the game's frames a second, "v <fps>") and the page's (the pictures shown), in the game's corner
  const fpsBox = el("div", "fpsbox");
  let emuFps = 0, pageFps = 0, pageCount = 0, pageSince = performance.now();
  function showFps() {
    fpsBox.textContent = "Émulateur " + Math.round(emuFps) + " fps · Affichage " + Math.round(pageFps) + " fps";
    // (slow: under the speed asked for - 240 at x4)
    fpsBox.classList.toggle("slow", emuFps > 0 && emuFps < 55 * speed);
    if (!fpsBox.isConnected) $("playCenter").parentElement.append(fpsBox);
  }
  const frames = [];
  let looping = false, dropped = 0, refreshes = 0, idle = 0;
  function drawLoop() {
    refreshes++;
    const b = frames.shift();
    if (!b) { // (nothing new: the last picture stays; after a while, the loop rests till the next comes)
      if (++idle > 30) { looping = false; idle = 0; return; }
      requestAnimationFrame(drawLoop);
      return;
    }
    idle = 0;
    // (a queue grown by a pause: back to one waiting)
    while (frames.length > 1) { frames.shift(); dropped++; }
    pageCount++;
    const pt = performance.now();
    if (pt - pageSince >= 1000) { pageFps = pageCount * 1000 / (pt - pageSince); pageCount = 0; pageSince = pt; }
    try {
      draw(b);
      // (how many pictures the page shows a second, now and then: capsule/coeur.log-page.txt)
      drawnCount++;
      const t = performance.now();
      if (t - drawnSince > 10000) {
        const sec = (t - drawnSince) / 1000;
        if (drawnLogs++ < 40) plog("page " + (drawnCount / sec).toFixed(1) + " fps, screen " + (refreshes / sec).toFixed(0) + " Hz, dropped " + dropped);
        drawnSince = t;
        drawnCount = 0;
        refreshes = 0;
        dropped = 0;
      }
      if (reported < 3) {
        reported++;
        const r = canvas.getBoundingClientRect();
        plog("drawn " + new DataView(b).getUint32(0, true) + "x" + new DataView(b).getUint32(4, true) + " bytes " + b.byteLength +
          " canvas " + canvas.width + "x" + canvas.height + " shown " + Math.round(r.width) + "x" + Math.round(r.height) +
          " fx " + !!fx + " hidden " + canvas.hidden + " display " + getComputedStyle(canvas).display +
          (fx && fx.gl ? " glLost " + fx.gl.isContextLost() + " glErr " + fx.gl.getError() : ""));
      }
    } catch (err) {
      if (reported < 20) { reported++; plog("draw error " + (err && err.stack || err)); }
    }
    requestAnimationFrame(drawLoop);
  }
  function connect() {
    if (ws) return;
    reported = 0;
    plog("connect " + (state && state.playing));
    ws = new WebSocket("ws://" + location.host + "/ws/game");
    ws.onerror = () => plog("ws error");
    ws.binaryType = "arraybuffer";
    ws.onopen = () => { sent = -1; sentSpeed = 0; sentRelief = null; sentStick = ["", ""]; sendKeys(); if (is3DS()) send("one " + (oneScreen() ? 1 : 0)); showOne(); };
    // the pictures in a short queue, one drawn at each refresh of the screen (none skipped when two come within one
    // refresh, as the game's clock and the screen's never tick together); "a" as each comes (app.go lets two be on
    // their way), the queue kept to 3 (the oldest dropped: a page slower than the game)
    ws.onmessage = (e) => {
      if (typeof e.data === "string") { word(e.data); return; }
      if (!(e.data instanceof ArrayBuffer)) return;
      frames.push(e.data);
      if (frames.length > 3) { frames.shift(); dropped++; }
      send("a");
      if (!looping) { looping = true; requestAnimationFrame(drawLoop); }
    };
    ws.onclose = (e) => { plog("ws closed " + e.code + " " + e.reason); ws = null; };
  }
  // what the game says: "r <tab> <slot>" - X, the HUD or the quick menu asked for the assistant (its tab: 0 the team
  // and that creature, 1 the wild ones, 2 the bag, 3 the map) - or "n <text>", a notice
  function word(m) {
    if (m.startsWith("n ")) { toast(m.slice(2)); return; }
    if (m.startsWith("x ")) { // the pad as Windows reads it (player.go: XInput), "x -" gone
      const f = m.slice(2).split(" ").map(Number);
      nativePad = f.length === 7 ? f : null;
      if (nativePad && !nativeSeen) { nativeSeen = true; plog("pad xinput " + m); }
      return;
    }
    if (m === "g ask") { askSettings = true; showSettings(); return; }
    if (m.startsWith("v ")) { emuFps = +m.slice(2) || 0; showFps(); return; }
    if (m.startsWith("m ")) {
      const was = battleMenu;
      battleMenu = +m.slice(2) || 0;
      if ((battleMenu & 64) && !(was & 64)) toast("Capsule n'a pas reconnu l'écran du bas (étape " + ((battleMenu >> 8) & 15) + ")");
      battlePanel();
      return;
    }
    if (m.startsWith("z ")) { try { window.capsuleZone(JSON.parse(m.slice(2))); } catch (e) { /* a torn word */ } return; }
    if (m.startsWith("c ")) { try { showCoop(JSON.parse(m.slice(2))); } catch (e) { /* a torn word */ } return; }
    if (m.startsWith("e ")) {
      try { evts = JSON.parse(m.slice(2)); } catch (e) { return; }
      if (optsShown()) drawOpts();
      return;
    }
    if (m.startsWith("o ")) {
      try { opts = JSON.parse(m.slice(2)); } catch (e) { return; }
      $("playOpts").hidden = false;
      $("playVol").hidden = false;
      $("playSpeed").hidden = false;
      if (document.activeElement !== $("playVolRange")) {
        $("playVolRange").value = opts.volume ?? 100;
        $("playVolPct").textContent = (opts.volume ?? 100) + " %";
      }
      // the zoom is a GBA game's (its map)
      // (only once the game playing is known: a DS game's first options came before it and showed them a moment)
      $("playZoomOut").hidden = $("playZoomIn").hidden = $("playPC").hidden =
        !(state && state.playing && !/\.(nds|3ds|cci|cxi|3dsx)$/i.test(state.playing));
      showOne();
      if (optsShown()) drawOpts();
      if (askSettings) showSettings();
      return;
    }
    const f = m.split(" ");
    if (f[0] !== "r") return;
    const tab = +f[1], slot = +f[2];
    live.tab = [0, 1, 3, 4][tab] ?? 0;
    if (tab === 0 && slot >= 0) live.mon = slot;
    drawPlay();
    const panel = document.querySelector(".playassist");
    if (panel) { panel.classList.remove("flash"); void panel.offsetWidth; panel.classList.add("flash"); }
  }
  function showCoop(v) {
    coop = v;
    coop.rows = v.rows || [];
    const b = $("playCoop");
    b.hidden = !v.offered;
    b.textContent = /CONNECTE/.test(v.row || "") ? "Jouer ensemble · connecté" : "Jouer ensemble";
    const sheet = $("coopSheet");
    sheet.hidden = !v.open;
    if (!v.open) return;
    $("coopTitle").textContent = v.title || "Jouer ensemble";
    coopSel = Math.min(coopSel, Math.max(0, coop.rows.length - 1));
    const list = $("coopRows");
    list.replaceChildren(...coop.rows.map((r, i) => {
      const row = el("button", i === coopSel ? "sel" : "", r);
      row.type = "button";
      row.addEventListener("click", () => { coopSel = i; coopPick(i); });
      return row;
    }));
  }
  // "Rejoindre avec un code" (coop_pc.c's row for this page): the code typed here, then its room joined.
  // (the rows come in capitals, without accents: compared without case)
  const CODE_ROW = "rejoindre avec un code";
  function coopPick(i) {
    if ((coop.rows[i] || "").trim().toLowerCase() === CODE_ROW) {
      $("coopCode").hidden = false;
      $("coopCodeText").focus();
      return;
    }
    $("coopCode").hidden = true;
    send("c p " + i);
  }
  $("coopCode").addEventListener("submit", (e) => {
    e.preventDefault();
    const code = $("coopCodeText").value.replace(/[^0-9a-z]/gi, "").toUpperCase();
    if (code.length !== 6) { toast("Un code de salle a 6 caractères."); return; }
    send("c k " + code);
    $("coopCodeText").value = "";
    $("coopCode").hidden = true;
    $("coopCodeText").blur();
  });
  function coopOpen() { coopSel = 0; $("coopCode").hidden = true; send("c o"); }
  function coopClose() { send("c x"); $("coopSheet").hidden = true; coop.open = false; }
  $("playCoop").addEventListener("click", () => (coop.open ? coopClose() : coopOpen()));
  $("coopClose").addEventListener("click", coopClose);

  function disconnect() {
    if (ws) { ws.onclose = null; ws.close(); ws = null; }
    coop = { offered: false, open: false, rows: [] };
    $("playCoop").hidden = true;
    opts = null;
    evts = null;
    $("playOpts").hidden = true;
    $("playVol").hidden = true;
    $("playSpeed").hidden = true;
    $("playZoomOut").hidden = $("playZoomIn").hidden = $("playPC").hidden = true;
    $("playOne").hidden = $("playSwap").hidden = true;
    askSettings = false;
    if (settingsSheet) { settingsSheet.remove(); settingsSheet = null; }
    battleMenu = 0;
    panelKey = "";
    fpsBox.remove();
    emuFps = 0;
    panelActive = false;
    panel.hidden = true;
    fit();
    $("optSheet").hidden = true;
    $("coopSheet").hidden = true;
    held = padHeld = keyStick = 0;
    padStick = [[0, 0], [0, 0]];
    sentStick = ["", ""];
    setSpeed(1);
  }

  document.addEventListener("keydown", (e) => {
    if (!playing() || e.ctrlKey || e.altKey || e.metaKey) return;
    if (e.target && e.target.tagName === "INPUT") { // the room's code being typed: not the game's keys
      if (e.code === "Escape") { $("coopCode").hidden = true; e.target.blur(); }
      return;
    }
    if (optsShown() && listening) { // a button's new key
      e.preventDefault();
      const id = idOf(e);
      if (e.code !== "Escape" && !RESERVED.includes(id) && !RESERVED.includes(e.code) && !e.repeat) setBind(listening, id);
      listening = "";
      drawOpts();
      return;
    }
    if (optsShown()) { // the options have the keys: up / down, Entrée (or A), Escape
      const n = optItems().length, k = keyOf(e);
      if (k === KEY.UP) optSel = (optSel + n - 1) % Math.max(n, 1);
      else if (k === KEY.DOWN) optSel = (optSel + 1) % Math.max(n, 1);
      else if (e.code === "Enter" || k === KEY.A) { if (!e.repeat && optItems()[optSel]) optToggle(optItems()[optSel]); }
      else if (e.code === "Escape" || e.code === "Backspace") $("optSheet").hidden = true;
      else return;
      e.preventDefault();
      drawOpts();
      return;
    }
    if (coop.open) { // the co-op page has the keys: up / down, Enter, Escape
      const n = coop.rows.length, k = keyOf(e);
      if (k === KEY.UP) coopSel = (coopSel + n - 1) % Math.max(n, 1);
      else if (k === KEY.DOWN) coopSel = (coopSel + 1) % Math.max(n, 1);
      else if (e.code === "Enter" || k === KEY.A) { if (!e.repeat) coopPick(coopSel); }
      else if (e.code === "Escape" || e.code === "Backspace") coopClose();
      else return;
      e.preventDefault();
      [...$("coopRows").children].forEach((r, i) => r.classList.toggle("sel", i === coopSel));
      return;
    }
    if (e.code === "Escape" && opts) { // Échap: the options over the game (pokedaisy.exe's menu key)
      e.preventDefault();
      openOpts();
      return;
    }
    if (e.key === "-" || e.code === "NumpadSubtract") { e.preventDefault(); if (!e.repeat) zoomBy(-1); return; }
    if (e.key === "+" || e.key === "=" || e.code === "NumpadAdd") { e.preventDefault(); if (!e.repeat) zoomBy(1); return; }
    if (e.code === "Space") { e.preventDefault(); if (!e.repeat) setSpeed(speed > 1 ? 1 : lastFast); return; } // x1 <-> the last faster
    if (e.code === "F9" && is3DS()) { e.preventDefault(); if (!e.repeat) send("d"); return; } // (diagnostics: memory + screens)
    if (e.code === "F2" || e.code === "F4") { e.preventDefault(); if (!e.repeat) send(e.code === "F2" ? "s" : "l"); return; }
    const k = keyOf(e);
    if (!k) return;
    e.preventDefault();
    downByCode[e.code] = k;
    held |= k;
    if (is3DS() && (k & DIRS) && !BY_CODE[e.code]) keyStick |= k; // the arrows stay the cross
    sendKeys();
  });
  document.addEventListener("keyup", (e) => {
    const k = downByCode[e.code] || keyOf(e);
    delete downByCode[e.code];
    if (!k) return;
    held &= ~k;
    keyStick &= ~k;
    sendKeys();
  });
  window.addEventListener("blur", () => { held = 0; keyStick = 0; sendKeys(); });

  // the pad, read each frame while the game shows
  const padSeen = new Set();
  // the pad as Windows reads it ("x ...": XInput's buttons, triggers and sticks), with the page's own
  let nativePad = null, nativeSeen = false;
  const XBTN = [[0x1, KEY.UP], [0x2, KEY.DOWN], [0x4, KEY.LEFT], [0x8, KEY.RIGHT], [0x10, KEY.START], [0x20, KEY.SELECT],
    [0x80, KEY.R3], [0x100, KEY.L], [0x200, KEY.R], [0x1000, KEY.A], [0x2000, KEY.B], [0x4000, KEY.Y], [0x8000, KEY.X]];
  let padLogs = 0;
  function pads() {
    let k = 0;
    const sticks = [[0, 0], [0, 0]];
    const dead = (v) => (Math.abs(v) < 0.15 ? 0 : v);
    if (playing() && navigator.getGamepads) {
      for (const p of navigator.getGamepads()) {
        if (!p) continue;
        p.buttons.forEach((b, i) => { if (b && b.pressed && PAD[i]) k |= PAD[i]; });
        const [x, y] = [p.axes[0] || 0, p.axes[1] || 0];
        if (!padSeen.has(p.id)) { // (what each controller reports, once: capsule/coeur.log-page.txt)
          padSeen.add(p.id);
          plog("gamepad " + p.id + " mapping " + (p.mapping || "none") + " axes " + p.axes.length + " buttons " + p.buttons.length);
        }
        // (several controllers, or one seen twice - a Scuf, a Corsair: an XInput and a HID one - the most pushed wins)
        const stronger = (s, v) => (Math.hypot(v[0], v[1]) > Math.hypot(s[0], s[1]) ? v : s);
        if (is3DS() && p.mapping === "standard") { // the sticks as they are: the circle pad and the C-stick
          sticks[0] = stronger(sticks[0], [dead(x), dead(y)]);
          sticks[1] = stronger(sticks[1], [dead(p.axes[2] || 0), dead(p.axes[3] || 0)]);
          continue;
        }
        if (is3DS()) { // another controller: its first axes (often its cross) the circle pad, and the cross too
          sticks[0] = stronger(sticks[0], [dead(x), dead(y)]);
        } else if (p.mapping === "standard") // the right stick: LOOK AROUND (a GBA game in EXPAND)
          sticks[1] = stronger(sticks[1], [dead(p.axes[2] || 0), dead(p.axes[3] || 0)]);
        if (x < -0.5) k |= KEY.LEFT;
        if (x > 0.5) k |= KEY.RIGHT;
        if (y < -0.5) k |= KEY.UP;
        if (y > 0.5) k |= KEY.DOWN;
      }
    }
    if (playing() && nativePad) {
      const [btn, lt, rt, lx, ly, rx, ry] = nativePad;
      for (const [bit, key] of XBTN) if (btn & bit) k |= key;
      if (lt > 30) k |= KEY.L2;
      if (rt > 30) k |= KEY.R2;
      const stronger = (s, v) => (Math.hypot(v[0], v[1]) > Math.hypot(s[0], s[1]) ? v : s);
      const x = dead(lx / 32767), y = dead(-ly / 32767);
      if (is3DS()) {
        sticks[0] = stronger(sticks[0], [x, y]);
        sticks[1] = stronger(sticks[1], [dead(rx / 32767), dead(-ry / 32767)]);
      } else {
        if (x < -0.5) k |= KEY.LEFT;
        if (x > 0.5) k |= KEY.RIGHT;
        if (y < -0.5) k |= KEY.UP;
        if (y > 0.5) k |= KEY.DOWN;
        sticks[1] = stronger(sticks[1], [dead(rx / 32767), dead(-ry / 32767)]); // LOOK AROUND
      }
    }
    padStick = sticks;
    if (k !== padHeld && padLogs < 30) { padLogs++; plog("pad keys " + k + " sticks " + JSON.stringify(sticks)); }
    padHeld = k;
    sendKeys();
    requestAnimationFrame(pads);
  }
  requestAnimationFrame(pads);

  // the mouse on the picture: a DS's touch screen (libretro's -32767..32767 over the frame)
  function touch(e, down) {
    const r = canvas.getBoundingClientRect();
    if (!r.width) return;
    const x = Math.round(((e.clientX - r.left) / r.width) * 65534 - 32767);
    const y = Math.round(((e.clientY - r.top) / r.height) * 65534 - 32767);
    send("p " + (down ? 1 : 0) + " " + Math.max(-32767, Math.min(32767, x)) + " " + Math.max(-32767, Math.min(32767, y)));
  }
  // a GBA game: the left button A, the right one B (a DS: the touch screen, the left button)
  // (a 3DS game too: its lower screen is touched the same way)
  const isDS = () => !!(state && /\.(nds|3ds|cci|cxi|3dsx)$/i.test(state.playing || ""));
  let mouseKeys = 0;
  canvas.addEventListener("contextmenu", (e) => e.preventDefault());
  canvas.addEventListener("mousedown", (e) => {
    e.preventDefault();
    if (!isDS()) {
      const k = e.button === 0 ? KEY.A : e.button === 2 ? KEY.B : 0;
      if (k) { mouseKeys |= k; held |= k; sendKeys(); }
      return;
    }
    if (e.button !== 0) return;
    mouseDown = true;
    touch(e, true);
  });
  window.addEventListener("mousemove", (e) => { if (mouseDown) touch(e, true); });
  window.addEventListener("mouseup", (e) => {
    if (mouseKeys) {
      const k = e.button === 0 ? KEY.A : e.button === 2 ? KEY.B : 0;
      if (k & mouseKeys) { mouseKeys &= ~k; held &= ~k; sendKeys(); }
    }
    if (mouseDown && e.button === 0) { mouseDown = false; touch(e, false); }
  });

  // the keys row under the game: each button's key as it is now
  const keyLabel = (action) => keyName(bindOf(action));
  // UN ÉCRAN, a Pokémon battle: its menus (the bottom screen's, "m <menu>" from the bridge) drawn under the top screen -
  // the active creature's moves (the assistant's: type, PP, effect on the foe), the bag's pockets and items (the
  // assistant's "bag"), the team; the bridge taps the bottom screen for them ("b <action>": lr_3ds_screen.h's LR3DS_ACT_*)
  const panel = el("div", "battlepanel");
  panel.hidden = true;
  let battleMenu = 0, panelKey = "", panelActive = false;
  let view = "main", pocket = 1, pendingItem = null; // the panel's own pages: main, bag, target (an item's), team
  // its room under the picture: kept while a 3DS game is on one screen (the picture doesn't jump at each battle)
  function panelRoom() { return is3DS() && oneScreen() && playing() ? 1 : 0; }
  const EFFECT = { 0: ["Aucun effet", "none"], 25: ["Pas très efficace", "low"], 50: ["Pas très efficace", "low"],
    200: ["Super efficace", "high"], 400: ["Super efficace ×4", "high"] };
  const POCKETS = [[1, "Soins PV/PP"], [2, "Balls"], [3, "Soins statut"], [4, "Objets combat"]];
  const ACT_BACK = 7, ACT_SWITCH = 0x100, ACT_ITEM = 0x10000;
  function battleAct(a) { send("b " + a); view = "main"; pendingItem = null; panelKey = ""; battlePanel(); }
  function goView(v) { view = v; panelKey = ""; selRow = 0; selCol = 0; battlePanel(); }
  // the pad / the keyboard on the panel: the directions move the choice, A takes it, B goes back a page (none of them
  // goes to the game); the rest go on. rows: the panel's buttons, row by row.
  let rows = [], selRow = 0, selCol = 0, panelPrev = 0, suppress = 0, fresh = false;
  function showSel() {
    rows.flat().forEach((b) => b.classList.remove("sel"));
    const b = rows[selRow] && rows[selRow][selCol];
    if (b) { b.classList.add("sel"); b.scrollIntoView({ block: "nearest" }); }
  }
  function panelKeys(k) {
    if (!panelActive) { // (what was held on the panel stays the panel's until let go)
      suppress &= k;
      panelPrev = 0;
      return k & ~suppress;
    }
    const OWN = DIRS | KEY.A | (view !== "main" ? KEY.B : 0);
    let v = k & OWN;
    const [sx, sy] = padStick[0];
    if (sx < -0.5) v |= KEY.LEFT;
    if (sx > 0.5) v |= KEY.RIGHT;
    if (sy < -0.5) v |= KEY.UP;
    if (sy > 0.5) v |= KEY.DOWN;
    if (fresh) v |= panelPrev = k & OWN, fresh = false; // (what was held as it came: not a choice)
    const edge = v & ~panelPrev;
    panelPrev = v;
    suppress = v;
    if ((edge & (KEY.UP | KEY.DOWN)) && rows.length) {
      const r = Math.max(0, Math.min(rows.length - 1, selRow + (edge & KEY.DOWN ? 1 : -1)));
      if (r !== selRow) { // (the nearest in the other row)
        const from = rows[selRow].length - 1, to = rows[r].length - 1;
        selCol = from ? Math.round((selCol / from) * to) : Math.min(selCol, to);
        selRow = r;
      }
    }
    if (edge & KEY.LEFT) selCol = Math.max(0, selCol - 1);
    if ((edge & KEY.RIGHT) && rows[selRow]) selCol = Math.min(rows[selRow].length - 1, selCol + 1);
    if (edge & DIRS) showSel();
    if (edge & KEY.A) {
      const b = rows[selRow] && rows[selRow][selCol];
      if (b && !b.disabled) { b.classList.add("press"); b.click(); }
    }
    if ((edge & KEY.B) && view !== "main") goView(view === "target" ? "bag" : "main");
    return k & ~OWN;
  }
  function button(cls, label, onClick, disabled) {
    const b = el("button", cls);
    b.type = "button";
    if (typeof label === "string") b.textContent = label; else b.append(...label);
    b.disabled = !!disabled;
    b.onclick = (e) => { if (!b.disabled) onClick(); e.currentTarget.blur(); };
    return b;
  }
  function monButton(m, i, onClick, disabled, note) {
    const hp = m.maxHp ? m.hp / m.maxHp : 0;
    const bar = el("span", "bp-hp");
    const fill = el("span");
    fill.style.width = Math.round(hp * 100) + "%";
    fill.style.background = hpColor(hp);
    bar.append(fill);
    return button("bp-mon", [sprImg(m.national, m.shiny, "bp-sprite"), el("span", "bp-name", m.nickname || m.name),
      el("span", "bp-meta", "N. " + m.level + " · " + m.hp + "/" + m.maxHp + " PV" + (note ? " · " + note : "")), bar], () => onClick(i), disabled);
  }
  function battlePanel() {
    const room = panelRoom();
    const menu = battleMenu & 15, bottom = !!(battleMenu & 16), busy = !!(battleMenu & 32);
    const show = !!room && !bottom && (busy || menu >= 1) && playing();
    const team = (live.data && live.data.team) || [];
    const active = Math.max(0, team.findIndex((m) => !m.egg && m.hp > 0));
    const mon = team[active];
    const moves = (mon && mon.moves) || [];
    const bag = (live.data && live.data.battleBag) || [];
    const page = busy ? "busy" : menu >= 3 ? "open" : view;
    const key = room + "" + show + page + pocket + menu + JSON.stringify([moves, bag, team.map((m) => [m.name, m.hp, m.level])]);
    if (key === panelKey) return;
    const roomChanged = panelKey === "" || panelKey[0] !== String(room);
    panelKey = key;
    const was = panelActive;
    panelActive = show;
    panel.hidden = !room;
    panel.classList.toggle("idle", !show);
    if (roomChanged) fit();
    if (!show) {
      view = "main";
      pendingItem = null;
      rows = [];
      panel.replaceChildren(el("div", "bp-idle", room ? "Les attaques s'afficheront ici pendant les combats" : ""));
      placePanel();
      return;
    }
    if (!was) { selRow = 0; selCol = 0; fresh = true; } // (a new turn: the first move)
    const parts = [];
    rows = [];
    if (page === "busy" || page === "open") {
      // the bridge at work on the bottom screen, or a menu of it opened otherwise: the way back
      parts.push(el("div", "bp-idle", page === "busy" ? "Capsule s'en occupe…" : "Un menu est ouvert sur l'écran du bas"));
      if (page === "open") {
        const r = [button("bp-small", "Retour au combat", () => battleAct(ACT_BACK)),
          button("bp-small", "Voir l'écran du bas", () => { held |= 1 << 14; sendKeys(); setTimeout(() => { held &= ~(1 << 14); sendKeys(); }, 120); })];
        rows.push(r);
        const row = el("div", "bp-row");
        row.append(...r);
        parts.push(row);
      }
    } else if (view === "main") {
      const grid = el("div", "bp-moves");
      const r1 = [], r2 = [];
      for (let i = 0; i < 4; i++) {
        const mv = moves[i];
        if (!mv) { const b = button("bp-move", [el("span", "bp-name", "—")], () => {}, true); (i < 2 ? r1 : r2).push(b); grid.append(b); continue; }
        const meta = el("span", "bp-meta");
        if (mv.type) meta.append(el("span", "bp-type", mv.type));
        meta.append(el("span", "bp-pp" + (mv.pp === 0 ? " out" : ""), "PP " + mv.pp + (mv.maxPp ? "/" + mv.maxPp : "")));
        const label = [el("span", "bp-name", mv.name), meta];
        const eff = mv.x !== undefined && EFFECT[mv.x];
        if (eff) label.push(el("span", "bp-fx " + eff[1], eff[0]));
        const b = button("bp-move", label, () => battleAct(i), mv.pp === 0);
        b.style.setProperty("--t", TYPE_COLOURS[mv.type] || "#777");
        (i < 2 ? r1 : r2).push(b);
        grid.append(b);
      }
      const r3 = [button("bp-small", "Sac", () => goView("bag")), button("bp-small", "Pokémon", () => goView("team")),
        button("bp-small", "Fuite", () => battleAct(5))];
      const row = el("div", "bp-row");
      row.append(...r3);
      rows.push(r1, r2, r3);
      parts.push(grid, row);
    } else if (view === "bag") {
      const tabs = POCKETS.map(([p, t]) => {
        const b = button("bp-tab" + (p === pocket ? " on" : ""), t, () => { pocket = p; panelKey = ""; battlePanel(); });
        return b;
      });
      const tabRow = el("div", "bp-row");
      tabRow.append(...tabs);
      const list = el("div", "bp-list");
      const items = bag.filter((it) => it.pocket === pocket);
      const itemRows = [];
      items.forEach((it, n) => {
        const b = button("bp-item", [el("span", "bp-name", it.name), el("span", "bp-count", "×" + it.count)], () => {
          const act = ACT_ITEM + ((pocket - 1) << 12) + (it.index << 3);
          if (pocket === 1 || pocket === 3) { pendingItem = { act, name: it.name }; goView("target"); }
          else battleAct(act + 7);
        });
        if (n % 2 === 0) itemRows.push([]);
        itemRows[itemRows.length - 1].push(b);
        list.append(b);
      });
      if (!items.length) list.append(el("div", "bp-idle", live.data && live.data.battleBag ? "Rien dans cette poche" : "Le Sac se charge…"));
      const back = button("bp-small", "Retour", () => goView("main"));
      const backRow = el("div", "bp-row");
      backRow.append(back);
      rows.push(tabs, ...itemRows, [back]);
      parts.push(tabRow, list, backRow);
    } else { // target (an item's creature) or team (another one in)
      const target = view === "target";
      parts.push(el("div", "bp-title", target ? (pendingItem ? pendingItem.name : "") + " : sur quel Pokémon ?" : "Quel Pokémon envoyer ?"));
      const list = el("div", "bp-list");
      const monRows = [];
      team.forEach((m, i) => {
        if (m.egg) return;
        const b = target
          ? monButton(m, i, (j) => battleAct(pendingItem.act + j), false)
          : monButton(m, i, (j) => battleAct(ACT_SWITCH + j), i === active || m.hp === 0, i === active ? "au combat" : m.hp === 0 ? "K.O." : "");
        if (monRows.length === 0 || monRows[monRows.length - 1].length === 2) monRows.push([]);
        monRows[monRows.length - 1].push(b);
        list.append(b);
      });
      const back = button("bp-small", "Retour", () => goView(target ? "bag" : "main"));
      const backRow = el("div", "bp-row");
      backRow.append(back);
      rows.push(...monRows, [back]);
      parts.push(list, backRow);
    }
    panel.replaceChildren(...parts);
    selRow = Math.min(selRow, Math.max(0, rows.length - 1));
    selCol = rows[selRow] ? Math.min(selCol, rows[selRow].length - 1) : 0;
    showSel();
    placePanel();
  }
  // under the picture (its room kept by fit), as wide as the top screen
  function placePanel() {
    if (panel.hidden) return;
    const box = $("playCenter").getBoundingClientRect(), r = canvas.getBoundingClientRect();
    if (!r.width) return;
    const w = Math.max(r.width, Math.min(box.width - 16, r.height * 400 / 240));
    panel.style.left = (box.width - w) / 2 + "px";
    panel.style.width = w + "px";
    panel.style.top = r.bottom - box.top + 8 + "px";
    const h = Math.max(0, box.bottom - r.bottom - 16);
    panel.style.height = h + "px";
    // (the text as big as the panel's room lets it be: two rows of moves and the buttons in about 10 lines)
    panel.style.fontSize = Math.max(9, Math.min(16, w / 34, h / 10)) + "px";
  }
  new ResizeObserver(placePanel).observe($("playCenter"));

  return { canvas, panel, connect, disconnect, keyLabel, battlePanel };
})();

// Two things apart:
// - Plein écran (F11, anywhere, or the menu's "Plein écran"): the window over the whole screen, without Windows's title
//   bar, the interface as it is (the team, the assistant beside the game). Kept for the next start.
// - Grand écran (its button, in a game): the game alone in the window, its picture widened to the screen's shape (the
//   core lays its view out for the slot), the window in full screen while it lasts. F11 (or the game's end) comes back
//   to the interface, the window as it was before.
let full = false;
let big = false, fullBeforeBig = false;
let bigHintTimer = 0;
function bigAllowed() {
  return window.capsuleView === "play" && !!state && !!state.playing && !!state.inPage;
}
function hint(text) {
  const h = $("bigHint");
  clearTimeout(bigHintTimer);
  h.textContent = text;
  h.classList.add("on");
  bigHintTimer = setTimeout(() => h.classList.remove("on"), 2500);
}
function drawBig() {
  const on = big && bigAllowed();
  if (document.body.classList.contains("biggame") === on) return;
  document.body.classList.toggle("biggame", on);
  sendSlot();
}
function setFull(on, quiet) {
  on = !!on;
  if (on === full) return;
  full = on;
  api("/api/fullscreen", { on: on ? "1" : "0" }).catch(() => {});
  const fb = $("fullBtn");
  fb.classList.toggle("on", on);
  fb.setAttribute("aria-pressed", on ? "true" : "false");
  fb.textContent = on ? "Quitter le plein écran" : "Plein écran";
  if (on && !quiet) hint("F11 pour quitter le plein écran · Alt F4 pour fermer");
}
function keepFull(on) {
  setFull(on);
  try { localStorage.setItem("capsuleFull", on ? "1" : "0"); } catch (e) {}
}
function setBig(on) {
  on = !!on && bigAllowed();
  if (on === big) return;
  big = on;
  if (on) {
    fullBeforeBig = full;
    setFull(true, true);
    hint("F11 pour revenir à l'interface");
  } else {
    setFull(fullBeforeBig, true);
  }
  drawBig();
}
$("playBig").onclick = () => setBig(true);
$("fullBtn").onclick = () => keepFull(!full);
try { if (localStorage.getItem("capsuleFull") === "1") setFull(true, true); } catch (e) {}
document.addEventListener("keydown", (e) => {
  if (e.code !== "F11") return;
  e.preventDefault();
  if (e.repeat) return;
  if (big) setBig(false);
  else keepFull(!full);
});
setInterval(() => {
  if (big && !bigAllowed()) setBig(false); // the game ended, or another view
  $("playBig").hidden = !bigAllowed() || big;
  drawBig();
}, 300);
