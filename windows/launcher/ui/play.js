// Capsule for Windows, "En jeu": while a game runs (inside this window, or in its own), its team, its place and the assistant - what the
// phone's assistant shows (IVs, EVs, the next steps, the place's creature and items, the bag) - from the game's own data
// twice a second (app.go's /api/assist). The PC mockup's layout; names from the game only ever go in as text.
"use strict";

const live = { data: null, tab: 0, mon: 0, last: "", was: false };
const PLAY_TABS = ["Équipe", "Zone", "Objets", "Sac"];
const ORDER6 = [0, 1, 2, 4, 5, 3]; // the JSON's HP, Atk, Def, Spe, SpA, SpD shown as the summary has them
const LABELS6 = ["PV", "Attaque", "Défense", "Vitesse", "Atq. Spé.", "Déf. Spé."];
const METHODS = { 0: "Herbes / grotte", 1: "Surf", 2: "Éclate-Roc", 3: "Canne", 4: "Super Canne", 5: "Méga Canne", 6: "Coup d'Boule", 7: "Arbres rares" };
const playSprite = (n, shiny) => "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-v/black-white/" +
  (shiny ? "shiny/" : "") + n + ".png";

function sprImg(n, shiny, cls) {
  const i = el("img", cls || "sprite");
  i.alt = "";
  if (n > 0 && n <= 649) i.src = playSprite(n, shiny);
  else i.style.visibility = "hidden";
  return i;
}

function hpColor(f) { return f > 0.5 ? "#2f8f5b" : f > 0.2 ? "#c98a1c" : "#d4602e"; }

// The creature shown in the assistant: the team's picked one, or the foe (-1) in a battle.
function shownMon(d) {
  if (live.mon === -1 && d.foe) return d.foe;
  return d.team[Math.min(live.mon, d.team.length - 1)] || d.foe || null;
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

  // the middle: the game itself - drawn here (state.inPage: played by Capsule, game.* below), or pokedaisy.exe's window
  // over the slot (embed_windows.go) - else where it is or the foe in a battle
  const c = $("playCenter");
  const inPage = !!(state && state.inPage);
  const inside = inPage || !!(state && state.embedded);
  c.parentElement.classList.toggle("ingame", inside);
  $("view-play").classList.toggle("ingame", inside);
  $("playFloat").textContent = inPage ? "Quitter le jeu" : inside ? "Fenêtre séparée" : "Dans Capsule";
  $("playFloat").hidden = !(state && state.playing);
  if (inPage) {
    if (!c.contains(game.canvas)) {
      c.textContent = "";
      c.append(game.canvas);
    }
    game.connect();
  } else {
    game.disconnect();
    c.textContent = "";
    if (inside) {
      c.append(el("div", "small", "Le jeu s'affiche ici…"));
    } else if (d && d.foe) {
      c.append(sprImg(d.foe.national, d.foe.shiny));
      c.append(el("div", "big", (d.wildBattle ? "Sauvage : " : "En face : ") + (d.foe.nickname || d.foe.name) + " N. " + d.foe.level));
      if (d.foe.ivs) c.append(el("div", "small", "IV " + d.foe.ivs.reduce((a, b) => a + b, 0) + (d.foe.nature ? " · " + d.foe.nature : "") + " — détails à droite"));
    } else {
      c.append(el("div", "big", "Le jeu est dans sa fenêtre"));
      c.append(el("div", "small", "Joue dans la fenêtre du jeu : ici, l'équipe et l'assistant suivent en direct. « Dans Capsule » le ramène ici. Ferme le jeu pour revenir à tes jeux (tes sauvegardes partent dans le cloud)."));
    }
  }
  const keys = $("playKeys");
  const keyRow = inPage
    ? [["Z", "A"], ["X", "B"], ["Entrée", "Start"], ["Retour", "Select"], ["Q / E", "L / R"], ["F", "Menu rapide"], ["Tab", "Assistant"], ["Espace", "Accélérer"], ["F2 / F4", "État"]]
    : [["Z", "A"], ["X", "B"], ["Entrée", "Start"], ["Retour", "Select"], ["F", "Menu rapide"], ["F1", "Les touches"]];
  if (keys.dataset.row !== String(inPage)) {
    keys.dataset.row = String(inPage);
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
  [paneMon, paneZone, paneItems, paneBag][live.tab](pane, d);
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
    if (playing) { live.mon = 0; live.tab = 0; live.data = null; live.last = ""; }
    if (typeof show === "function") show(playing ? "play" : window.capsuleView === "play" ? "games" : window.capsuleView);
  }
  if (!playing) return;
  try {
    const text = await (await fetch("/api/assist")).text();
    if (text === live.last) return;
    live.last = text;
    const d = JSON.parse(text);
    live.data = d && Array.isArray(d.team) ? d : null;
    if (live.data && live.data.foe && live.was && live.mon !== -1 && live.tab === 0 && !live.battle) live.mon = -1; // a battle: the foe first
    live.battle = !!(live.data && live.data.foe);
    if (window.capsuleView === "play") drawPlay();
  } catch (e) {}
}
setInterval(playTick, 500);

// The game's slot, told to Capsule.exe whenever it moves or shows / hides: its window follows it (in the page's
// pixels, with the page's devicePixelRatio for the window's). Hidden (another page, no game, the game apart): w = 0.
let slotSent = "";
function sendSlot() {
  const slot = $("playCenter");
  const shown = window.capsuleView === "play" && state && state.playing && (state.embedded || state.inPage) && !document.hidden;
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

$("playFloat").onclick = async () => {
  if (state && state.inPage) { // "Quitter le jeu": its save written, then sent up
    await api("/api/stop", {});
    return;
  }
  const float = !!(state && state.embedded);
  await api("/api/gamewin", { mode: float ? "float" : "embed" });
  if (state) state.embedded = !float;
  slotSent = "";
  drawPlay();
  sendSlot();
};


// ---- The game played by Capsule itself (state.inPage; player.go): its pictures from /ws/game into a canvas, the keys,
// the pad and the mouse (a DS's touch screen) back. Keys as pokedaisy.exe's: arrows, Z / X A / B, Entrée Start, Retour
// Select, Q / E L / R, F Y (quick menu), Tab X (the assistant: the core asks for it), 1 / 2 L2 / R2, Espace
// fast-forward (held), F2 / F4 save / load the state.
const game = (() => {
  const KEY = { B: 1, Y: 2, SELECT: 4, START: 8, UP: 16, DOWN: 32, LEFT: 64, RIGHT: 128, A: 256, X: 512, L: 1024, R: 2048, L2: 4096, R2: 8192 };
  const BY_CODE = {
    ArrowUp: KEY.UP, ArrowDown: KEY.DOWN, ArrowLeft: KEY.LEFT, ArrowRight: KEY.RIGHT,
    KeyZ: KEY.A, KeyX: KEY.B, Enter: KEY.START, NumpadEnter: KEY.START, Backspace: KEY.SELECT,
    KeyQ: KEY.L, KeyE: KEY.R, KeyF: KEY.Y, Tab: KEY.X, Digit1: KEY.L2, Digit2: KEY.R2,
  };
  // a standard pad: bottom A, right B, left Y, top X, the shoulders and triggers, Back / Start, the cross
  const PAD = [KEY.A, KEY.B, KEY.Y, KEY.X, KEY.L, KEY.R, KEY.L2, KEY.R2, KEY.SELECT, KEY.START, 0, 0, KEY.UP, KEY.DOWN, KEY.LEFT, KEY.RIGHT];
  // WebGL 2 when it can (screenfx.js: the look, the weather and the night's lights), else the frames as they are
  let canvas = document.createElement("canvas");
  const fx = window.makeScreenFx ? makeScreenFx(canvas) : null;
  if (!fx) canvas = document.createElement("canvas");
  canvas.className = "gamecanvas";
  canvas.width = 240;
  canvas.height = 160;
  const g = fx ? null : canvas.getContext("2d", { alpha: false });
  let frameW = 240, frameH = 160;
  let ws = null, image = null, held = 0, padHeld = 0, sent = -1, ff = false, sentFF = false, mouseDown = false, pending = null, waiting = 0;
  // JOUER ENSEMBLE (GBA games): the game's co-op page, as the player sends it ("c <json>": offered, row, open, title, rows)
  let coop = { offered: false, open: false, rows: [] }, coopSel = 0;
  // OPTIONS: the extras ("o <json>": options.go's gameOptions), changed with "o <key> <value>"
  let opts = null, optSel = 0, evts = null; // evts: ÉVÉNEMENTS ("e <json>": pd_events.inc's list)
  const LOOKS = [[0, "Original"], [2, "Télé CRT"]]; // options.go's LOOK values
  const ZOOMS = [[-2, "Très dézoomé"], [-1, "Dézoomé"], [0, "Normal"], [1, "Zoomé"]]; // options.go's ZOOM
  // ZOOM: one step farther (-1) or closer (+1), from the buttons or - / +
  function zoomBy(d) {
    if (!opts) return;
    const z = Math.max(-2, Math.min(1, (opts.zoom || 0) + d));
    if (z !== (opts.zoom || 0)) send("o zoom " + z);
  }
  const DIFFICULTIES = ["Normale", "Difficile", "Extrême"];
  const SEASONS = ["Non", "5e génération (chaque mois)", "Calendrier", "Toujours le printemps", "Toujours l'été",
    "Toujours l'automne", "Toujours l'hiver", "Toutes les 20 minutes", "Selon le lieu"];
  function optItems() {
    if (!opts) return [];
    const bw = opts.haveBW ? "" : "Mets une cartouche DS de 5e génération dans « roms »";
    const hg = opts.haveHGSS ? "" : "Mets une cartouche DS de 4e génération dans « roms »";
    return [
      { key: "look", name: "Rendu de l'image", value: (LOOKS.find((l) => l[0] === opts.look) || LOOKS[0])[1], hint: fx ? "" : "Demande WebGL 2" },
      { key: "difficulty", name: "Difficulté des dresseurs", value: DIFFICULTIES[opts.difficulty || 0],
        hint: ["Comme le jeu", "IV au maximum, le dresseur ouvre avec son meilleur monstre contre le tien, pas de changement quand le sien tombe, champions d'arène +50 % de l'écart avec ton niveau le plus haut",
          "Pareil, plus des EV sur leurs meilleures stats, champions d'arène +75 % de l'écart"][opts.difficulty || 0] + " · jeux GBA d'origine" },
      { key: "zoom", name: "Zoom de l'image", value: (ZOOMS.find((z) => z[0] === (opts.zoom || 0)) || ZOOMS[2])[1], hint: "Sur la carte des jeux GBA · touches - et +" },
      { key: "weatherFx", name: "Météo et lumières", on: opts.weatherFx, hint: fx ? "Pluie, neige, brume, nuit, fenêtres éclairées" : "Demande WebGL 2" },
      { key: "battleSprites", name: "Sprites animés en combat", on: opts.battleSprites, hint: bw },
      { key: "follower", name: "Monstre qui suit", on: opts.follower, hint: hg },
      { key: "dsWeather", name: "Météo DS", on: opts.dsWeather, hint: hg },
      { key: "dynWeather", name: "Météo dynamique", on: opts.dynWeather, hint: opts.dsWeather ? hg : "Avec la météo DS" },
      { key: "nature", name: "Nature vivante", on: opts.nature, hint: "Lucioles, étoiles filantes, brume, pluie entendue" },
      { key: "seasons", name: "Saisons", value: SEASONS[opts.seasons] || "Non", hint: hg },
    ].concat((evts && evts.events || []).map((e) => ({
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
    if (it.key === "event") { if (!it.have) send("o events " + it.id); return; }
    if (it.key === "seasons") send("o seasons " + ((opts.seasons + 1) % SEASONS.length));
    else if (it.key === "difficulty") send("o difficulty " + (((opts.difficulty || 0) + 1) % 3));
    else if (it.key === "zoom") send("o zoom " + ((opts.zoom || 0) >= 1 ? -2 : (opts.zoom || 0) + 1));
    else if (it.key === "look") send("o look " + LOOKS[(LOOKS.findIndex((l) => l[0] === opts.look) + 1) % LOOKS.length][0]);
    else send("o " + it.key + " " + (it.on ? 0 : 1));
  }
  function optsShown() { return !$("optSheet").hidden; }
  function openOpts() { $("optSheet").hidden = false; optSel = 0; send("o events"); drawOpts(); }
  $("playZoomOut").onclick = () => zoomBy(-1);
  $("playZoomIn").onclick = () => zoomBy(1);
  $("playOpts").addEventListener("click", () => (optsShown() ? ($("optSheet").hidden = true) : openOpts()));
  $("optClose").addEventListener("click", () => { $("optSheet").hidden = true; });

  function playing() { return window.capsuleView === "play" && state && state.inPage; }
  function send(m) { if (ws && ws.readyState === 1) ws.send(m); }
  function sendKeys() {
    const k = (held | padHeld) & 0xFFFF;
    if (k !== sent) { sent = k; send("k " + k); }
    if (ff !== sentFF) { sentFF = ff; send("f " + (ff ? 1 : 0)); }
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
      if (buf.byteLength >= at + 4) {
        const n = v.getUint32(at, true); at += 4;
        for (let i = 0; i < n && at + 4 <= buf.byteLength; i++, at += 4) scene.push(v.getInt32(at, true));
        if (at + 4 <= buf.byteLength) {
          const k = v.getUint32(at, true); at += 4;
          for (let i = 0; i < k * 5 && at + 4 <= buf.byteLength; i++, at += 4) lights.push(v.getFloat32(at, true));
        }
      }
      fx.draw(w, h, new Uint8Array(buf, 8, w * h * 4), scene, lights, opts ? opts.look : 0, opts ? opts.weatherFx : true);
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
    const s = Math.min(box.width / frameW, box.height / frameH);
    const cw = Math.floor(frameW * s), ch = Math.floor(frameH * s);
    canvas.style.width = cw + "px";
    canvas.style.height = ch + "px";
    if (fx) { // the shader draws at the screen's own pixels
      const dpr = window.devicePixelRatio || 1;
      canvas.width = Math.max(1, Math.round(cw * dpr));
      canvas.height = Math.max(1, Math.round(ch * dpr));
    }
  }
  new ResizeObserver(fit).observe($("playCenter"));

  function connect() {
    if (ws) return;
    ws = new WebSocket("ws://" + location.host + "/ws/game");
    ws.binaryType = "arraybuffer";
    ws.onopen = () => { sent = -1; sentFF = !ff; sendKeys(); };
    // the newest picture drawn at the screen's next refresh, then one "a" for each that came: as many more come (app.go
    // lets two be on their way) - the pictures never come faster than they're drawn
    ws.onmessage = (e) => {
      if (typeof e.data === "string") { word(e.data); return; }
      if (!(e.data instanceof ArrayBuffer)) return;
      const first = !pending;
      pending = e.data;
      waiting++;
      if (first) requestAnimationFrame(() => {
        const b = pending, n = waiting;
        pending = null;
        waiting = 0;
        draw(b);
        for (let i = 0; i < n; i++) send("a");
      });
    };
    ws.onclose = () => { ws = null; };
  }
  // what the game says: "r <tab> <slot>" - X, the HUD or the quick menu asked for the assistant (its tab: 0 the team
  // and that creature, 1 the wild ones, 2 the bag, 3 the map) - or "n <text>", a notice
  function word(m) {
    if (m.startsWith("n ")) { toast(m.slice(2)); return; }
    if (m.startsWith("c ")) { try { showCoop(JSON.parse(m.slice(2))); } catch (e) { /* a torn word */ } return; }
    if (m.startsWith("e ")) {
      try { evts = JSON.parse(m.slice(2)); } catch (e) { return; }
      if (optsShown()) drawOpts();
      return;
    }
    if (m.startsWith("o ")) {
      try { opts = JSON.parse(m.slice(2)); } catch (e) { return; }
      $("playOpts").hidden = false;
      // the zoom is a GBA game's (its map)
      $("playZoomOut").hidden = $("playZoomIn").hidden = !!(state && /\.nds$/i.test(state.playing || ""));
      if (optsShown()) drawOpts();
      return;
    }
    const f = m.split(" ");
    if (f[0] !== "r") return;
    const tab = +f[1], slot = +f[2];
    live.tab = [0, 1, 3, 1][tab] ?? 0;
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
      row.addEventListener("click", () => { coopSel = i; send("c p " + i); });
      return row;
    }));
  }
  function coopOpen() { coopSel = 0; send("c o"); }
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
    $("playZoomOut").hidden = $("playZoomIn").hidden = true;
    $("optSheet").hidden = true;
    $("coopSheet").hidden = true;
    held = padHeld = 0;
    ff = false;
  }

  document.addEventListener("keydown", (e) => {
    if (!playing() || e.ctrlKey || e.altKey || e.metaKey) return;
    if (optsShown()) { // the options have the keys: up / down, Enter, Escape
      const n = optItems().length;
      if (e.code === "ArrowUp" || e.code === "KeyW") optSel = (optSel + n - 1) % Math.max(n, 1);
      else if (e.code === "ArrowDown" || e.code === "KeyS") optSel = (optSel + 1) % Math.max(n, 1);
      else if (e.code === "Enter" || e.code === "KeyX") { if (!e.repeat && optItems()[optSel]) optToggle(optItems()[optSel]); }
      else if (e.code === "Escape" || e.code === "Backspace") $("optSheet").hidden = true;
      else return;
      e.preventDefault();
      drawOpts();
      return;
    }
    if (coop.open) { // the co-op page has the keys: up / down, Enter, Escape
      const n = coop.rows.length;
      if (e.code === "ArrowUp" || e.code === "KeyW") coopSel = (coopSel + n - 1) % Math.max(n, 1);
      else if (e.code === "ArrowDown" || e.code === "KeyS") coopSel = (coopSel + 1) % Math.max(n, 1);
      else if (e.code === "Enter" || e.code === "KeyX") { if (!e.repeat) send("c p " + coopSel); }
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
    if (e.code === "Space") { ff = true; e.preventDefault(); sendKeys(); return; }
    if (e.code === "F2" || e.code === "F4") { e.preventDefault(); if (!e.repeat) send(e.code === "F2" ? "s" : "l"); return; }
    const k = BY_CODE[e.code];
    if (!k) return;
    e.preventDefault();
    held |= k;
    sendKeys();
  });
  document.addEventListener("keyup", (e) => {
    if (e.code === "Space") { ff = false; sendKeys(); return; }
    const k = BY_CODE[e.code];
    if (!k) return;
    held &= ~k;
    sendKeys();
  });
  window.addEventListener("blur", () => { held = 0; ff = false; sendKeys(); });

  // the pad, read each frame while the game shows
  function pads() {
    let k = 0;
    if (playing() && navigator.getGamepads) {
      for (const p of navigator.getGamepads()) {
        if (!p) continue;
        p.buttons.forEach((b, i) => { if (b && b.pressed && PAD[i]) k |= PAD[i]; });
        const [x, y] = [p.axes[0] || 0, p.axes[1] || 0];
        if (x < -0.5) k |= KEY.LEFT;
        if (x > 0.5) k |= KEY.RIGHT;
        if (y < -0.5) k |= KEY.UP;
        if (y > 0.5) k |= KEY.DOWN;
      }
    }
    if (k !== padHeld) { padHeld = k; sendKeys(); }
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
  canvas.addEventListener("mousedown", (e) => { mouseDown = true; touch(e, true); e.preventDefault(); });
  window.addEventListener("mousemove", (e) => { if (mouseDown) touch(e, true); });
  window.addEventListener("mouseup", (e) => { if (mouseDown) { mouseDown = false; touch(e, false); } });

  return { canvas, connect, disconnect };
})();

// Plein écran (F11, anywhere): the window over the whole screen; in a game, the game alone in it ("Grand écran", a
// double click on the game), its picture widened to the screen's shape (the core lays its view out for the slot).
// The same again to come back.
let full = false;
let bigHintTimer = 0;
function bigAllowed() {
  return window.capsuleView === "play" && !!state && !!state.playing && !!(state.embedded || state.inPage);
}
function drawBig() {
  const on = full && bigAllowed();
  if (document.body.classList.contains("biggame") === on) return;
  document.body.classList.toggle("biggame", on);
  sendSlot();
}
function setFull(on) {
  on = !!on;
  if (on === full) return;
  full = on;
  api("/api/fullscreen", { on: on ? "1" : "0" }).catch(() => {});
  const hint = $("bigHint");
  clearTimeout(bigHintTimer);
  hint.classList.toggle("on", on);
  if (on) bigHintTimer = setTimeout(() => hint.classList.remove("on"), 2500);
  drawBig();
}
$("playBig").onclick = () => setFull(true);
$("playCenter").addEventListener("dblclick", () => { if (full || bigAllowed()) setFull(!full); });
document.addEventListener("keydown", (e) => {
  if (e.code !== "F11") return;
  e.preventDefault();
  if (!e.repeat) setFull(!full);
});
setInterval(() => {
  $("playBig").hidden = !bigAllowed() || full;
  drawBig(); // a game started or ended while in full screen
}, 300);
