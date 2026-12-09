// Capsule for Windows: the dex and the bank, as the PC mockups - from the cloud (app.go's /api/collection: the
// bank's file and the games' dex summary the iPhone sends) and the species data
// (data/dex.js, data/dex-data.json: tools/gen_webdex.c and tools/gen_dex_data.py). Names from the cloud only ever go in as text.
"use strict";

const DEX = window.CAPSULE_DEX || [null];
const TYPES = window.CAPSULE_TYPES || [];
const MAX = Math.min(721, DEX.length - 1);
const TYPE_COLORS = ["#9fa19f", "#ff8000", "#81b9ef", "#9141cb", "#915121", "#afa981", "#91a119", "#704170", "#60a1b8", "#e62829",
  "#2980ef", "#3fa129", "#fac000", "#ef4179", "#3dcef3", "#5060e1", "#624d4e", "#ef70ef"];
const REGIONS = [["Kanto", 1, 151], ["Johto", 152, 251], ["Hoenn", 252, 386], ["Sinnoh", 387, 493], ["Unys", 494, 649], ["Kalos", 650, 721]];
const SPRITES = "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/versions/generation-v/black-white/";
// (from 650, the 3DS's species: the PokeAPI sprites' own pixel art, no animated one)
const spriteURL = (n, shiny, animated) => n > 649
  ? "https://raw.githubusercontent.com/PokeAPI/sprites/master/sprites/pokemon/" + (shiny ? "shiny/" : "") + n + ".png"
  : SPRITES + (animated ? "animated/" : "") + (shiny ? "shiny/" : "") + n + (animated ? ".gif" : ".png");
const pad = (n) => "N° " + String(n).padStart(3, "0");
const norm = (s) => String(s || "").normalize("NFD").replace(/[̀-ͯ]/g, "").toLowerCase();

const coll = { loaded: false, loading: false, error: "", bank: [], byDex: new Map(), games: [], dex: {} };
let INFO = null;
let infoLoading = null;
let view = "games";

function loadInfo() {
  if (!infoLoading) infoLoading = fetch("data/dex-data.json").then((r) => r.json()).then((j) => { INFO = j; }).catch(() => {});
  return infoLoading;
}

function dexOf(e) {
  const d = e.details;
  if (d && d.nationalDex) return d.nationalDex;
  const g = e.generation;
  if (g === 1 || g === 2 || g === 4 || g === 5) return e.species;
  return e.species <= 251 ? e.species : 0; // generation 3 numbers Hoenn its own way
}

async function loadCollection(fresh) {
  if (coll.loading) return;
  coll.loading = true;
  try {
    const j = await (await fetch("/api/collection" + (fresh ? "?fresh=1" : ""))).json();
    coll.error = j.error || "";
    const bank = j.bank ? (Array.isArray(j.bank) ? j.bank : j.bank.entries || []) : [];
    coll.bank = bank.filter((e) => e && typeof e === "object");
    coll.byDex = new Map();
    for (const e of coll.bank) {
      if (e.isEgg) continue;
      const n = dexOf(e);
      if (!n || n > MAX) continue;
      if (!coll.byDex.has(n)) coll.byDex.set(n, []);
      coll.byDex.get(n).push(e);
    }
    coll.games = (j.dex && j.dex.games) || [];
    coll.dex = (j.dex && j.dex.dex) || {};
    coll.loaded = true;
  } catch (e) {
    coll.error = "Capsule ne répond pas.";
  }
  coll.loading = false;
  drawView();
}

// ---- what the player has ----
const rec = (n) => coll.dex[n] || {};
const owned = (n) => coll.byDex.has(n) || !!rec(n).g || !!rec(n).d;
const seenOnly = (n) => !owned(n) && !!rec(n).v;
const shinyOf = (n) => (coll.byDex.get(n) || []).some((e) => e.isShiny) || !!rec(n).s;
const prettyGame = (t) => String(t || "").replace(/\s*[\(\[][^\)\]]*[\)\]]/g, "").replace(/^pok[eé]mon\s*[-:–]?\s*(version\s+)?/i, "").trim() || t;
const gameName = (i) => prettyGame(coll.games[i] || "?");

function hexHsl(hex) {
  const v = parseInt(hex.slice(1), 16), r = (v >> 16 & 255) / 255, g = (v >> 8 & 255) / 255, b = (v & 255) / 255;
  const max = Math.max(r, g, b), min = Math.min(r, g, b), l = (max + min) / 2;
  if (max === min) return [0, 0, l];
  const d = max - min, s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
  const h = max === r ? (g - b) / d + (g < b ? 6 : 0) : max === g ? (b - r) / d + 2 : (r - g) / d + 4;
  return [h * 60, s, l];
}
// Pastel stops from the types (a shiny leans another way), as the phone's dex.
function typeGradient(t1, t2, shiny) {
  const p = (t, light, shift = 0) => {
    const [h, sat] = hexHsl(TYPE_COLORS[t] || "#9fa19f");
    return `hsl(${(h + shift + (shiny ? 45 : 0) + 360) % 360} ${Math.round(Math.min(sat, 0.6) * 100)}% ${light}%)`;
  };
  return `linear-gradient(135deg, ${p(t1, 80)} 0%, ${p(t1, 86, 10)} 35%, ${p(t2, 81)} 68%, ${p(t1, 84, -10)} 100%)`;
}

function img(src, cls, fallback) {
  const i = el("img", cls);
  i.alt = "";
  i.loading = "lazy";
  i.decoding = "async";
  i.src = src;
  if (fallback) i.onerror = () => { i.onerror = null; i.src = fallback; };
  return i;
}

// ---- the dex ----
const dex = { n: 1, filter: 0, q: "", shiny: false };
const FILTERS = ["Tous", "Obtenus", "Vus", "À trouver"];

function dexPasses(n) {
  if (dex.filter === 1 && !owned(n)) return false;
  if (dex.filter === 2 && !(owned(n) || seenOnly(n))) return false;
  if (dex.filter === 3 && owned(n)) return false;
  if (dex.q) {
    const q = norm(dex.q.trim()).replace(/^n°\s*/, "").replace(/^#/, "");
    if (!norm(DEX[n][0]).includes(q) && String(n) !== q.replace(/^0+/, "")) return false;
  }
  return true;
}

function dexList() {
  const out = [];
  for (let n = 1; n <= MAX; n++) if (dexPasses(n)) out.push(n);
  return out;
}

function drawDexList() {
  let have = 0;
  for (let n = 1; n <= MAX; n++) if (owned(n)) have++;
  $("dexCount").textContent = coll.loaded ? have + " / " + MAX : "";
  const f = $("dexFilters");
  f.textContent = "";
  FILTERS.forEach((label, k) => {
    const b = el("button", k === dex.filter ? "on" : "", label);
    b.type = "button";
    b.onclick = () => { dex.filter = k; drawDexList(); };
    f.append(b);
  });
  const rows = $("dexRows");
  rows.textContent = "";
  const list = dexList();
  for (const n of list) {
    const have = owned(n), seen = seenOnly(n);
    const r = el("button", "row" + (n === dex.n ? " on" : ""));
    r.type = "button";
    r.dataset.n = n;
    r.append(el("span", "num", String(n).padStart(3, "0")));
    r.append(img(spriteURL(n, have && shinyOf(n)), "sprite " + (have ? "" : seen ? "seen" : "unknown")));
    r.append(el("span", "nm", have || seen || dex.q || dex.filter === 3 ? DEX[n][0] : "???"));
    r.append(el("span", "mark " + (have ? (shinyOf(n) ? "shiny" : "own") : seen ? "seen" : "")));
    r.onclick = () => { dex.n = n; dex.shiny = owned(n) && shinyOf(n); drawDexPage(); markRow(); };
    rows.append(r);
  }
  if (!list.length) rows.append(el("div", "dexlist-foot", "Aucun monstre ne correspond."));
  markRow();
}

function markRow() {
  for (const r of $("dexRows").children) r.classList.toggle("on", +r.dataset.n === dex.n);
  const on = $("dexRows").querySelector(".row.on");
  if (on) on.scrollIntoView({ block: "nearest" });
}

function family(n) {
  const all = INFO && INFO.species;
  if (!all || !all[n - 1]) return [];
  const chain = all[n - 1].chain;
  const members = all.map((x, i) => ({ ...x, dex: i + 1 })).filter((x) => x.chain === chain && x.dex <= MAX);
  if (members.length < 2) return [];
  const stages = [members.filter((x) => !x.pre || all[x.pre - 1].chain !== chain)];
  for (let k = 0; k < 4; k++) {
    const ids = new Set(stages[stages.length - 1].map((x) => x.dex));
    const next = members.filter((x) => ids.has(x.pre));
    if (!next.length) break;
    stages.push(next);
  }
  return stages.flat();
}

const wordsOf = (t) => norm(t).split(/[^a-z0-9]+/).filter((w) => w && w !== "pokemon" && w !== "version");
function versionsOfGame(name) { // "Version Noire 2 (France)" -> the Noir 2 version's id
  if (!INFO) return [];
  const words = wordsOf(name), numbered = words.some((w) => /^\d+$/.test(w));
  return Object.entries(INFO.versions).filter(([, v]) => {
    const want = wordsOf(v);
    if (want.some((w) => /^\d+$/.test(w)) !== numbered) return false;
    return want.every((w) => words.some((x) => x.startsWith(w)));
  }).map(([id]) => +id);
}

function pane(title, right) {
  const p = el("section", "pane");
  const h = el("h3");
  h.append(el("span", null, title));
  if (right) h.append(el("span", null, right));
  p.append(h);
  return p;
}

function drawDexPage() {
  const page = $("dexPage");
  page.textContent = "";
  const n = dex.n;
  const [name, t1, t2, base] = DEX[n];
  const have = owned(n), seen = seenOnly(n), known = have || seen;
  const info = INFO && INFO.species ? INFO.species[n - 1] : null;
  page.style.backgroundImage = known ? typeGradient(t1, t2, dex.shiny) : "linear-gradient(135deg, #e4e0db 0%, #cdc6bf 50%, #dcd6cf 100%)";
  page.classList.add("drift");

  const top = el("div", "dex-top");
  const meta = el("div", "dex-meta");
  meta.append(el("div", null, pad(n) + (info && info.c && known ? " · " + info.c : "")));
  meta.append(el("div", null, "Type : " + (t1 === t2 ? TYPES[t1] : TYPES[t1] + " · " + TYPES[t2]) +
    (info ? " · Taille : " + (info.h / 10).toFixed(1).replace(".", ",") + " m · Poids : " + (info.w / 10).toFixed(1).replace(".", ",") + " kg" : "")));
  const r = rec(n), copies = coll.byDex.get(n) || [];
  meta.append(el("div", null, "Statut : " + (have ? "obtenu" + (copies.length ? " · banque ×" + copies.length : "") : seen ? "vu · pas encore attrapé" : "pas encore rencontré")));
  top.append(meta);
  top.append(el("div", "grow"));
  if (have) {
    const sh = el("button", "pill tap" + (dex.shiny ? " gold" : ""), dex.shiny ? "★ Chromatique" : "☆ Normal");
    sh.type = "button";
    sh.onclick = () => { dex.shiny = !dex.shiny; drawDexPage(); };
    top.append(sh);
  }
  const region = REGIONS.find(([, a, b]) => n >= a && n <= b);
  top.append(el("span", "pill", region ? region[0] : ""));
  page.append(top);

  const hero = el("div", "dex-hero");
  const sp = el("div", "dex-sprite float");
  const s = img(spriteURL(n, dex.shiny, have), "sprite", spriteURL(n, dex.shiny));
  if (!known) s.style.filter = "brightness(0)", s.style.opacity = ".45";
  else if (seen) s.style.opacity = ".6";
  sp.append(s);
  hero.append(sp);
  const nm = el("div", "dex-name", known ? name : "???");
  hero.append(nm);
  page.append(hero);
  requestAnimationFrame(() => {
    let size = 130;
    nm.style.fontSize = size + "px";
    while (size > 40 && nm.scrollWidth > nm.clientWidth + 1) { size -= 6; nm.style.fontSize = size + "px"; }
  });

  const cards = el("div", "cards");
  // FICHE: the talents, where the player has it, the family
  const fiche = pane("Talents");
  if (info) {
    const tags = el("div", "tags");
    for (const a of info.a) {
      const t = el("span", "tag", Array.isArray(a) ? a[0] + " " : a);
      if (Array.isArray(a)) t.append(el("small", null, "caché"));
      tags.append(t);
    }
    fiche.append(tags);
  } else fiche.append(el("div", "text", "…"));
  const where = [];
  if (copies.length) where.push("Banque × " + copies.length);
  for (const [i, c] of r.g || []) where.push(gameName(i) + (c > 1 ? " × " + c : "") + ((r.t || []).includes(i) ? " (équipe)" : ""));
  for (const i of r.d || []) if (!(r.g || []).some(([g]) => g === i)) where.push("attrapé dans " + gameName(i));
  if (!have && r.v) where.push("vu dans " + r.v.map(gameName).join(", "));
  const h2 = el("h3", "gap", "Où tu l'as");
  fiche.append(h2);
  fiche.append(el("div", "text", where.join(" · ") || (coll.loaded ? "Pas encore rencontré." : "…")));
  const fam = family(n);
  if (fam.length) {
    fiche.append(el("h3", "gap", "Évolutions"));
    const evo = el("div", "evo");
    for (const m of fam) {
      const b = el("button", m.dex === n ? "on" : "");
      b.type = "button";
      const k = owned(m.dex) || seenOnly(m.dex);
      const i2 = img(spriteURL(m.dex), "sprite");
      if (!k) i2.style.filter = "brightness(0)", i2.style.opacity = ".5";
      b.append(i2);
      b.append(el("b", null, k ? DEX[m.dex][0] : "???"));
      if (m.how && m.dex !== fam[0].dex) b.append(el("small", null, m.how));
      b.onclick = () => { dex.n = m.dex; dex.shiny = owned(m.dex) && shinyOf(m.dex); drawDexPage(); markRow(); };
      evo.append(b);
    }
    fiche.append(evo);
  }
  cards.append(fiche);

  // STATS
  const order = [0, 1, 2, 4, 5, 3], labels = ["PV", "Attaque", "Défense", "Vitesse", "Atq. Spé.", "Déf. Spé."];
  const stats = pane("Statistiques de base", "Total " + base.reduce((a, b) => a + b, 0));
  for (const i of order) {
    const row = el("div", "statrow");
    row.append(el("span", null, labels[i]));
    row.append(el("b", null, String(base[i])));
    const m = el("div", "meter");
    const bar = el("i");
    bar.style.width = Math.min(100, base[i] / 1.6) + "%";
    bar.style.background = base[i] >= 100 ? "#2f8f5b" : base[i] >= 70 ? "#c98a1c" : "#d4602e";
    m.append(bar);
    row.append(m);
    stats.append(row);
  }
  cards.append(stats);

  // OÙ L'ATTRAPER: the player's own games first
  const places = pane("Où l'attraper");
  if (info && info.where) {
    const mine = [...new Set(coll.games.flatMap(versionsOfGame))];
    const versions = Object.keys(INFO.versions).map(Number).filter((v) => info.where[v]);
    const sorted = [...versions.filter((v) => mine.includes(v)), ...versions.filter((v) => !mine.includes(v))].slice(0, 6);
    for (const v of sorted) {
      for (const [loc, how, lo, hi] of info.where[v].slice(0, 2)) {
        const p = el("div", "place");
        const left = el("div");
        const g = el("b", null, INFO.versions[v]);
        left.append(g);
        if (mine.includes(v)) left.append(el("span", "mine", "TON JEU"));
        left.append(document.createTextNode(" · " + loc));
        left.append(el("small", null, how));
        p.append(left);
        p.append(el("em", null, "N. " + lo + (hi !== lo ? "-" + hi : "")));
        places.append(p);
      }
    }
    if (!sorted.length) places.append(el("div", "text", "Pas dans la nature : évolution, œuf, échange ou événement."));
  } else places.append(el("div", "text", INFO ? "Pas dans la nature : évolution, œuf, échange ou événement." : "…"));
  cards.append(places);
  page.append(cards);
  if (coll.error && !coll.loaded) page.append(el("div", "text", coll.error));
}

// ---- the bank ----
const bank = { sel: null, q: "", game: "" };
const STAT6 = ["PV", "Attaque", "Défense", "Vitesse", "Atq. Spé.", "Déf. Spé."];

function bankName(e) {
  if (e.isEgg) return "Œuf";
  const sp = e.speciesName || (DEX[dexOf(e)] || ["?"])[0];
  return e.nickname && norm(e.nickname) !== norm(sp) ? e.nickname : sp;
}

function bankList() {
  const q = norm(bank.q.trim());
  return coll.bank.filter((e) => (!bank.game || e.sourceGame === bank.game) &&
    (!q || norm(bankName(e) + " " + (e.speciesName || "") + " " + (e.trainerName || "")).includes(q)))
    .sort((a, b) => String(b.depositedAt || "").localeCompare(String(a.depositedAt || "")));
}

function drawBank() {
  const games = [...new Set(coll.bank.map((e) => e.sourceGame).filter(Boolean))].sort();
  const sel = $("bankGame");
  const keep = bank.game;
  sel.textContent = "";
  const all = el("option", null, "Tous les jeux");
  all.value = "";
  sel.append(all);
  for (const g of games) {
    const o = el("option", null, prettyGame(g));
    o.value = g;
    sel.append(o);
  }
  sel.value = games.includes(keep) ? keep : "";
  const list = bankList();
  $("bankCount").textContent = coll.loaded ? coll.bank.length + (coll.bank.length === 1 ? " monstre" : " monstres") : "";
  const grid = $("bankGrid");
  grid.textContent = "";
  if (!coll.loaded) {
    grid.append(el("div", "loading", coll.error || "Chargement de la banque…"));
  } else if (!coll.bank.length) {
    grid.append(el("div", "loading", coll.error || "La banque est vide. Sur ton téléphone : un jeu, puis « Banque » pour y déposer des monstres."));
  }
  if (!list.some((e) => e.id === bank.sel)) bank.sel = list[0] ? list[0].id : null;
  for (const e of list) {
    const n = dexOf(e);
    const b = el("button", "mon" + (e.id === bank.sel ? " on" : ""));
    b.type = "button";
    if (n && !e.isEgg) b.append(img(spriteURL(n, e.isShiny), "sprite"));
    else b.append(el("span", "sprite"));
    b.append(el("b", null, bankName(e)));
    const lv = e.details && e.details.level ? "N. " + e.details.level + " · " : "";
    b.append(el("small", null, lv + prettyGame(e.sourceGame)));
    if (e.isShiny) b.append(el("span", "star", "★"));
    b.onclick = () => { bank.sel = e.id; drawBank(); };
    grid.append(b);
  }
  drawBankSide(list.find((e) => e.id === bank.sel));
}

function drawBankSide(e) {
  const side = $("bankSide");
  side.textContent = "";
  if (!e) {
    side.append(el("div", "text", coll.loaded ? "Choisis un monstre." : ""));
    return;
  }
  const d = e.details || {};
  const n = dexOf(e);
  const who = el("div", "who");
  if (n) who.append(img(spriteURL(n, e.isShiny, true), "sprite", spriteURL(n, e.isShiny)));
  const t = el("div");
  t.append(el("div", "big", bankName(e) + (e.isShiny ? " ★" : "")));
  const sub = [];
  if (d.speciesName && norm(d.speciesName) !== norm(bankName(e))) sub.push(d.speciesName);
  if (d.level) sub.push("N. " + d.level);
  if (d.gender) sub.push(d.gender);
  if (d.types && d.types.length) sub.push(d.types.join(" · "));
  t.append(el("div", "sub", sub.join(" · ")));
  who.append(t);
  side.append(who);

  const facts = el("div", "facts");
  const fact = (k, v) => { if (v !== undefined && v !== null && v !== "") { facts.append(el("span", null, k)); facts.append(el("b", null, String(v))); } };
  fact("Nature", d.nature);
  fact("Talent", d.ability);
  fact("Objet", d.heldItem);
  fact("Dresseur", (d.trainerName || e.trainerName || "") + (d.trainerID !== undefined ? " · " + String(d.trainerID).padStart(5, "0") : ""));
  fact("Rencontre", [d.metLocation, d.metLevel === 0 ? "éclos" : d.metLevel ? "N. " + d.metLevel : ""].filter(Boolean).join(" · "));
  fact("Ball", d.ball);
  fact("Jeu", prettyGame(e.sourceGame));
  fact("Puiss. Cachée", d.hiddenPower);
  side.append(facts);

  if (d.ivs && d.ivs.length) {
    const g = el("div", "ivgrid");
    for (const h of ["", "STAT", "IV", "", "EV"]) g.append(el("span", "h", h));
    const labels = d.statLabels || STAT6;
    d.ivs.forEach((iv, i) => {
      const cls = d.natureRaised === i ? "l up" : d.natureLowered === i ? "l down" : "l";
      g.append(el("span", cls, labels[i] + (d.natureRaised === i ? " +" : d.natureLowered === i ? " −" : "")));
      g.append(el("b", null, d.stats && d.stats[i] !== undefined ? String(d.stats[i]) : "–"));
      g.append(el("span", "n", String(iv)));
      const m = el("div", "meter");
      const bar = el("i");
      const max = labels.length === 6 ? 31 : 15;
      bar.style.width = Math.round(iv / max * 100) + "%";
      bar.style.background = iv >= max * 0.8 ? "#2f8f5b" : iv >= max * 0.4 ? "#c98a1c" : "#d4602e";
      m.append(bar);
      g.append(m);
      g.append(el("span", "n", d.evs && d.evs[i] !== undefined ? String(d.evs[i]) : "–"));
    });
    const p = pane("IV et EV", "IV " + d.ivs.reduce((a, b) => a + b, 0));
    p.append(g);
    side.append(p);
  }
  if (d.moves && d.moves.length) {
    const p = pane("Attaques");
    const m = el("div", "moves");
    for (const mv of d.moves) {
      const s = el("span", null, mv.name);
      s.append(el("small", null, mv.pp + " PP"));
      m.append(s);
    }
    p.append(m);
    side.append(p);
  }
  side.append(el("div", "sub", "Déposé " + (e.depositedAt ? new Date(e.depositedAt).toLocaleDateString("fr-FR", { day: "numeric", month: "long", year: "numeric" }) : "") +
    " · Pour le sortir dans un jeu : sur ton téléphone, pour l'instant."));
}

// ---- switching ----
function drawView() {
  if (view === "dex") { drawDexList(); drawDexPage(); }
  if (view === "bank") drawBank();
}

function show(v) {
  if (v === "games" && state && state.playing) v = "play"; // a game runs: "Jeux" is its page
  view = v;
  window.capsuleView = v;
  for (const b of document.querySelectorAll(".nav[data-view]")) {
    const on = b.dataset.view === v || (v === "play" && b.dataset.view === "games");
    b.classList.toggle("on", on);
    b.setAttribute("aria-current", on ? "page" : "false");
  }
  $("view-games").hidden = v !== "games";
  $("view-games-rail").hidden = v !== "games";
  $("view-dex").hidden = v !== "dex";
  $("view-bank").hidden = v !== "bank";
  $("view-play").hidden = v !== "play";
  if (v === "play") {
    if (typeof drawPlay === "function") drawPlay();
  } else if (v !== "games") {
    $("window").style.backgroundImage = "linear-gradient(135deg, #ece4da 0%, #d9cbbd 35%, #cfc4dc 70%, #ebe2d6 100%)";
    if (!coll.loaded) loadCollection(false);
    if (v === "dex") loadInfo().then(() => { if (view === "dex") drawDexPage(); });
  } else if (typeof draw === "function") {
    lastText = "";
    refresh();
  }
  drawView();
}

for (const b of document.querySelectorAll(".nav[data-view]")) b.onclick = () => show(b.dataset.view);
$("dexSearch").addEventListener("input", (e) => {
  dex.q = e.target.value;
  drawDexList();
  const first = dexList()[0];
  if (first && !dexPasses(dex.n)) { dex.n = first; dex.shiny = owned(first) && shinyOf(first); drawDexPage(); markRow(); }
});
$("bankSearch").addEventListener("input", (e) => { bank.q = e.target.value; drawBank(); });
$("bankGame").addEventListener("change", (e) => { bank.game = e.target.value; drawBank(); });
$("bankRefresh").onclick = () => { coll.loaded = false; drawBank(); loadCollection(true); };

document.addEventListener("keydown", (e) => {
  const typing = e.target && (e.target.tagName === "INPUT" || e.target.tagName === "SELECT");
  if (e.ctrlKey && (e.key === "f" || e.key === "F") && view !== "games") {
    e.preventDefault();
    $(view === "dex" ? "dexSearch" : "bankSearch").focus();
    return;
  }
  // (not while the game played here has the keys: P and B are no game's, but a slip shouldn't leave it)
  if (!typing && !e.ctrlKey && !e.altKey && !(view === "play" && state && state.inPage)) {
    const to = { j: "games", p: "dex", b: "bank" }[e.key.toLowerCase()];
    if (to && to !== view && !(to === "games" && view === "play")) { e.preventDefault(); show(to); return; }
  }
  if (view === "dex" && (e.key === "ArrowDown" || e.key === "ArrowUp")) {
    e.preventDefault();
    const list = dexList();
    let i = list.indexOf(dex.n);
    i = Math.max(0, Math.min(list.length - 1, i + (e.key === "ArrowDown" ? 1 : -1)));
    if (list[i]) { dex.n = list[i]; dex.shiny = owned(dex.n) && shinyOf(dex.n); drawDexPage(); markRow(); }
  }
  if (e.key === "Escape" && typing && view !== "games") e.target.blur();
});
window.capsuleView = "games";
