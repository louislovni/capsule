// Capsule for Windows, "En jeu": while a game runs (inside this window, or in its own), its team, its place and the assistant - what the
// phone's assistant shows (IVs, EVs, the next steps, the place's Pokémon and items, the bag) - from the game's own data
// twice a second (app.go's /api/assist). The PC mockup's layout; names from the game only ever go in as text.
"use strict";

const live = { data: null, tab: 0, mon: 0, last: "", was: false };
const PLAY_TABS = ["Pokémon", "Zone", "Objets", "Sac"];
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

// The Pokémon shown in the assistant: the team's picked one, or the foe (-1) in a battle.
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

  // the middle: the game itself (its window over the slot, embed_windows.go), else where it is or the foe in a battle
  const c = $("playCenter");
  c.textContent = "";
  const inside = !!(state && state.embedded);
  c.parentElement.classList.toggle("ingame", inside);
  $("view-play").classList.toggle("ingame", inside);
  $("playFloat").textContent = inside ? "Fenêtre séparée" : "Dans Capsule";
  $("playFloat").hidden = !(state && state.playing);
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
  const keys = $("playKeys");
  if (!keys.childElementCount)
    for (const [k, w] of [["Z", "A"], ["X", "B"], ["Entrée", "Start"], ["Retour", "Select"], ["F", "Menu rapide"], ["F1", "Les touches"]]) {
      const s = el("span");
      s.append(el("kbd", null, k));
      s.append(document.createTextNode(w));
      keys.append(s);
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
  if (!m) { pane.append(el("div", "muted", "Pas de Pokémon.")); return; }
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
  if (!d.wild || !d.wild.length) { pane.append(el("div", "muted", "Pas de Pokémon sauvage ici.")); return; }
  const left = d.missing || 0;
  pane.append(el("div", "lead " + (left ? "todo" : "done"), left === 0 ? "Tout est attrapé ici !" : left === 1 ? "1 Pokémon pas encore attrapé ici" : left + " Pokémon pas encore attrapés ici"));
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
  const shown = window.capsuleView === "play" && state && state.playing && state.embedded && !document.hidden;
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
  const float = !!(state && state.embedded);
  await api("/api/gamewin", { mode: float ? "float" : "embed" });
  if (state) state.embedded = !float;
  slotSent = "";
  drawPlay();
  sendSlot();
};
