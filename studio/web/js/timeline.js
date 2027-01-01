import { $, S, audible, clamp, inIdea, list, mmssd, mod, num, openTake, readyIdea, setText, songEnd, takeBase, takeStamp, takes } from "./state.js";
import { analysisOf, cadenceOn, docTick, peaksDoc, prosodyOf, wordAt } from "./api.js";
import { P, grid, heardPos, here, seek, setLoop, studio } from "./audio.js";
import { currentPin, markWord, pinText, renderDock } from "./views.js";
import { drawCount, rec, recordPos } from "./record.js";
import { drawBlind, drawLab } from "./rx_ab.js";

/* ------------------------------------------------------------ drawing */

const INK = {};
const surface = (id) => ({ cv: $(id), g: null, w: 0, h: 0, d: 1 });
const hero = surface("wave"), labView = surface("labWave"), blindView = surface("blindWave");
const layers = { base: document.createElement("canvas"), lit: document.createElement("canvas"), key: "", words: [], take: "", box: null, lastWord: -1 };
const fresh = new Map();
let fontTick = 0;
function bumpFontTick() { fontTick++; }

function readInk() {
  const css = getComputedStyle(document.documentElement);
  for (const k of ["bg", "line", "text", "dim", "stem", "voice", "rec"]) INK[k] = css.getPropertyValue("--" + k).trim();
}

function fit(s) {
  const r = s.cv.getBoundingClientRect(), d = clamp(window.devicePixelRatio || 1, 1, 3);
  if (r.width < 2 || r.height < 2) { s.w = 0; return; }
  s.w = r.width;
  s.h = r.height;
  s.d = d;
  const w = Math.round(r.width * d), hi = Math.round(r.height * d);
  if (s.cv.width !== w || s.cv.height !== hi) { s.cv.width = w; s.cv.height = hi; }
  s.g = s.cv.getContext("2d");
}

function wipe(s) {
  s.g.setTransform(s.d, 0, 0, s.d, 0, 0);
  s.g.globalAlpha = 1;
  s.g.clearRect(0, 0, s.w, s.h);
  return s.g;
}

function pill(g, x, y, w, hi) {
  const r = Math.min(w, hi) / 2;
  if (g.roundRect) g.roundRect(x, y, w, hi, r);
  else g.rect(x, y, w, hi);
}

// The waveform: rounded bars, mirrored around "mid".
function bars(g, peak, x0, x1, mid, half, step, wide, top) {
  const n = Math.max(1, Math.floor((x1 - x0) / step)), per = peak.length / n;
  g.beginPath();
  for (let i = 0; i < n; i++) {
    const a = Math.floor(i * per), b = Math.max(a + 1, Math.ceil((i + 1) * per));
    let m = 0;
    for (let j = a; j < b && j < peak.length; j++) if (peak[j] > m) m = peak[j];
    const r = Math.max(wide / 2, Math.pow(Math.min(1, m / top), 0.8) * half);
    pill(g, x0 + i * step, mid - r, wide, 2 * r);
  }
  g.fill();
}

function drawGrid(g, w, hi, v, beat) {
  if (!beat) return;
  const span = v.b - v.a, px = (beat.beat / span) * w;
  let every = 1;
  while (px * beat.beats * every < 7) every *= 2;
  g.fillStyle = INK.line;
  for (let k = Math.ceil((v.a - beat.origin) / beat.beat); ; k++) {
    const t = beat.origin + k * beat.beat;
    if (t > v.b) break;
    const bar = mod(k, beat.beats) === 0;
    if (bar ? mod(k / beat.beats, every) !== 0 : px < 12) continue;
    g.globalAlpha = bar ? 0.85 : 0.35;
    g.fillRect(Math.round(((t - v.a) / span) * w), 0, 1, hi);
  }
  g.globalAlpha = 1;
}

const GLYPH = { kick: "K", snare: "S", closed_hat: "H", open_hat: "H", rim: "P", clap: "P", perc: "P" };
const REACH = { K: 1, S: 0.8, P: 0.64, H: 0.48 };

function drawHits(g, X, hi, t0, beats, alpha) {
  const floor = hi * 0.3;
  let last = -99;
  g.fillStyle = INK.voice;
  g.font = '500 11px "OpenMono Cond", ui-monospace, monospace';
  g.textAlign = "center";
  for (const b of beats) {
    const k = GLYPH[b.role] || "P", x = X(t0 + num(b.at_s));
    const tall = hi * 0.2 * REACH[k] * (0.6 + 0.4 * clamp(num(b.vel, 0.7), 0, 1));
    g.globalAlpha = alpha;
    g.fillRect(Math.round(x * 2) / 2 - 0.75, floor - tall, 1.5, tall);
    if (x - last < 9) continue;
    g.globalAlpha = alpha * 0.85;
    g.fillText(k, x, floor - tall - 5);
    last = x;
  }
  g.globalAlpha = 1;
}

// Notes he sang as bars, with the pitch he really sang as a thread through them.
function drawNotes(g, X, hi, t0, an, alpha) {
  const notes = list(an.melody);
  let lo = 999, top = -999;
  for (const n of notes) { lo = Math.min(lo, num(n.midi)); top = Math.max(top, num(n.midi)); }
  if (!notes.length) return;
  const span = Math.max(10, top - lo + 3), room = hi * 0.3, Y = (m) => 8 + room * (0.5 - (m - (lo + top) / 2) / span);
  const thick = clamp((room / span) * 0.95, 4, 8), thread = new Path2D();
  const f0 = list(an.f0_hz), hop = num(an.f0_hop_s), tune = num(an.tuning_cents) / 100;
  let pen = false, lastX = 0;
  if (hop > 0) for (let i = 0; i < f0.length; i++) {
    const m = f0[i] > 20 ? 69 + 12 * Math.log2(f0[i] / 440) - tune : -999, x = X(t0 + i * hop);
    if (m < lo - 5 || m > top + 5) { pen = false; continue; }
    if (pen && x - lastX < 0.6) continue;
    if (pen) thread.lineTo(x, Y(m)); else thread.moveTo(x, Y(m));
    pen = true;
    lastX = x;
  }
  g.lineWidth = 1.25;
  g.lineJoin = "round";
  g.strokeStyle = INK.voice;
  g.globalAlpha = alpha * 0.5;
  g.stroke(thread);
  g.fillStyle = INK.voice;
  g.globalAlpha = alpha;
  g.beginPath();
  for (const n of notes) {
    const x = X(t0 + num(n.at_s)), x1 = X(t0 + num(n.at_s) + num(n.dur_s));
    pill(g, x, Y(num(n.midi)) - thick / 2, Math.max(thick, x1 - x - 1), thick);
  }
  g.fill();
  g.save();
  g.clip();
  g.strokeStyle = INK.bg;
  g.globalAlpha = 0.5;
  g.stroke(thread);
  g.restore();
  g.globalAlpha = 1;
}

// Where the waveform sits. With cadence marks on, it gives the bottom 34 px to ticks, words and consonants.
function waveBox(hi, cadence) {
  if (!cadence) return { mid: hi * 0.65, half: hi * 0.32 };
  const top = hi * 0.33, half = Math.max(12, (hi - 34 - top) / 2);
  return { mid: top + half, half };
}

function drawVoice(g, w, hi, v, t, alpha, behind, box = waveBox(hi, false)) {
  const X = (s) => ((s - v.a) / (v.b - v.a)) * w, t0 = takeBase(t);
  const pk = peaksDoc(t) || fresh.get(t.id);
  if (pk && list(pk.peak).length) {
    const top = Math.max(0.05, pk.peak.reduce((a, b) => Math.max(a, b), 0));
    g.globalAlpha = behind ? 0.2 : alpha;
    g.fillStyle = behind ? INK.stem : INK.voice;
    bars(g, pk.peak, X(t0), X(t0 + (num(pk.dur_s) || num(t.dur_s))), box.mid, box.half, 5, 3, top);
    g.globalAlpha = 1;
  }
  const an = behind ? null : analysisOf(t);
  if (!an) return;
  if (t.kind === "beatbox" || t.kind === "object" || !list(an.melody).length) drawHits(g, X, hi, t0, list(an.beats), alpha);
  else drawNotes(g, X, hi, t0, an, alpha);
}

const SANS_10 = '400 10.5px -apple-system, BlinkMacSystemFont, "SF Pro Text", system-ui, sans-serif';

// Lays the word labels out once per paint: no overlaps, content and stressed words first when crowded.
function placeWords(g, w, hi, v, t, pr) {
  const X = (s) => ((s - v.a) / (v.b - v.a)) * w, t0 = takeBase(t), out = [];
  g.font = SANS_10;
  const order = pr.words.map((x, i) => i).sort((a, b) => {
    const wa = pr.words[a], wb = pr.words[b], rank = (x) => (x.is_content ? 4 : 0) + x.tier;
    return rank(wb) - rank(wa) || a - b;
  });
  const taken = [];
  for (const i of order) {
    const x = pr.words[i], text = x.word + x.punct, at = Math.round(X(t0 + x.start_s)) + 0.5, wide = g.measureText(text).width;
    if (at < 0 || at + wide > w) continue;
    const a = at - 3, b = at + wide + 3;
    if (taken.some((r) => a < r.b && b > r.a)) continue;
    taken.push({ a, b });
    out.push({ i, x: at, text, wide, content: x.is_content || x.tier >= 2 });
  }
  return out.sort((a, b) => a.i - b.i);
}

// Cadence: P-center ticks under the waveform, word labels along the bottom, plosive and sibilant notches at the edge.
function drawCadence(g, w, hi, v, t, pr, lit, box, placed) {
  const X = (s) => ((s - v.a) / (v.b - v.a)) * w, t0 = takeBase(t), y0 = box.mid + box.half + 3, k = lit ? 1 : 0.62;
  const snap = (x) => Math.round(x * 2) / 2;
  for (const s of pr.syllables) {
    const x = snap(X(t0 + s.p));
    if (x < 0 || x > w) continue;
    if (s.tier === 3) {
      g.fillStyle = INK.voice;
      g.globalAlpha = 0.12 * k;
      g.fillRect(x - 0.5, 0, 1, hi);
      g.globalAlpha = k;
      g.fillRect(x - 0.75, y0, 1.5, 9);
      g.beginPath();
      g.arc(x, y0 + 11.5, 1.25, 0, Math.PI * 2);
      g.fill();
    } else if (s.tier === 2) {
      g.fillStyle = INK.voice;
      g.globalAlpha = 0.72 * k;
      g.fillRect(x - 0.5, y0, 1, 6);
    } else if (s.tier === 1) {
      g.fillStyle = INK.dim;
      g.globalAlpha = 0.55 * k;
      g.fillRect(x - 0.5, y0, 1, 3.5);
    } else {
      g.fillStyle = INK.dim;
      g.globalAlpha = 0.4 * k;
      g.beginPath();
      g.arc(x, y0 + 1, 0.75, 0, Math.PI * 2);
      g.fill();
    }
  }
  for (const c of pr.transients) {
    const x = snap(X(t0 + c.at));
    if (x < 0 || x > w) continue;
    const tall = 1.5 + 2.5 * c.strength;
    g.fillStyle = c.kind === "plosive" ? INK.text : INK.dim;
    g.globalAlpha = (c.kind === "plosive" ? 0.55 : 0.4) * (0.5 + 0.5 * c.strength) * k;
    g.fillRect(x - (c.kind === "plosive" ? 0.5 : 1), hi - tall, c.kind === "plosive" ? 1 : 2, tall);
  }
  g.font = SANS_10;
  g.textAlign = "left";
  g.textBaseline = "alphabetic";
  g.fillStyle = INK.dim;
  for (const p of placed) {
    g.globalAlpha = (p.content ? 0.9 : 0.62) * (lit ? 1 : 0.6);
    g.fillText(p.text, p.x, hi - 7);
  }
  g.globalAlpha = 1;
}

function shadeLoop(g, sc, w, hi, end) {
  const lp = sc.draft || sc.loop;
  if (!lp) return;
  const a = (lp.a / end) * w, b = (lp.b / end) * w, on = sc.draft || sc.loopOn;
  g.fillStyle = INK.voice;
  g.globalAlpha = on ? 0.1 : 0.04;
  g.fillRect(a, 0, b - a, hi);
  g.globalAlpha = on ? 0.6 : 0.25;
  g.fillRect(a, 0, 1, hi);
  g.fillRect(b - 1, 0, 1, hi);
  g.globalAlpha = 1;
}

// The song is painted once, dim and lit, and each frame only shows the two halves around the playhead.
function paintLayers(end) {
  const t = openTake(), idea = readyIdea(), beat = grid(), v = { a: 0, b: end }, pr = prosodyOf(t), cad = cadenceOn(t, pr);
  const others = takes().filter((x) => x !== t && (inIdea(x, idea) || audible(x)));
  const key = JSON.stringify([hero.w, hero.h, hero.d, end, S.pid, docTick, fontTick, beat, t && [t.id, takeStamp(t), fresh.has(t.id), t.prosody || "", t.transcript || ""], others.map((x) => x.id), S.cadence, cad && pr.stamp]);
  if (key === layers.key) return;
  layers.key = key;
  layers.words = [];
  layers.take = t ? t.id : "";
  layers.box = waveBox(hero.h, cad);
  for (const lit of [false, true]) {
    const cv = lit ? layers.lit : layers.base;
    cv.width = hero.cv.width;
    cv.height = hero.cv.height;
    const g = cv.getContext("2d");
    g.setTransform(hero.d, 0, 0, hero.d, 0, 0);
    if (!lit && (t || idea)) drawGrid(g, hero.w, hero.h, v, beat);
    if (!lit) for (const x of others) drawVoice(g, hero.w, hero.h, v, x, 1, true, layers.box);
    if (t) drawVoice(g, hero.w, hero.h, v, t, lit ? 1 : 0.58, false, layers.box);
    if (t && cad) {
      if (!lit) layers.words = placeWords(g, hero.w, hero.h, v, t, pr);
      drawCadence(g, hero.w, hero.h, v, t, pr, lit, layers.box, layers.words);
    }
  }
}

// The word being spoken right now, lit over its label. Cheap: one lookup and at most one label per frame.
function drawNowWord(g, hi, pos) {
  const t = openTake(), pr = prosodyOf(t);
  if (!t || layers.take !== t.id || !layers.words.length || !cadenceOn(t, pr)) return;
  const i = wordAt(pr, pos - takeBase(t), layers.lastWord);
  layers.lastWord = i;
  if (i < 0) return;
  const p = layers.words.find((x) => x.i === i);
  if (!p) return;
  g.clearRect(p.x - 2, hi - 18, p.wide + 4, 14);
  g.font = SANS_10;
  g.textAlign = "left";
  g.textBaseline = "alphabetic";
  g.fillStyle = INK.voice;
  g.globalAlpha = 1;
  g.fillText(p.text, p.x, hi - 7);
}

function drawHero(pos) {
  if (!hero.w) return;
  const g = wipe(hero), w = hero.w, hi = hero.h;
  if (rec.phase === "count" || rec.phase === "live" || rec.phase === "saving") { drawLive(g, w, hi, pos); return; }
  const end = songEnd(), x = clamp(pos / end, 0, 1) * w, lay = (layer) => { g.setTransform(1, 0, 0, 1, 0, 0); g.drawImage(layer, 0, 0); g.setTransform(hero.d, 0, 0, hero.d, 0, 0); };
  paintLayers(end);
  shadeLoop(g, studio, w, hi, end);
  lay(layers.base);
  if (x > 0) {
    g.save();
    g.beginPath();
    g.rect(0, 0, x, hi);
    g.clip();
    lay(layers.lit);
    g.restore();
  }
  if (!studio.has()) return;
  drawNowWord(g, hi, pos);
  g.fillStyle = INK.voice;
  g.fillRect(clamp(x, 0, w - 1.5), 0, 1.5, hi);
}

// While recording, the new take grows in place over the song, or scrolls by when it stands alone.
function drawLive(g, w, hi, now) {
  let v;
  if (rec.over) {
    while (rec.span < now + 2) rec.span *= 1.25;
    v = { a: 0, b: rec.span };
  } else {
    const span = Math.max(6, w / 48), a = Math.max(0, now - span * 0.8);
    v = { a, b: a + span };
  }
  if (rec.timed) drawGrid(g, w, hi, v, grid());
  if (rec.over) for (const t of takes()) if (t.id === S.take || inIdea(t, readyIdea())) drawVoice(g, w, hi, v, t, 1, true);
  const span = v.b - v.a, step = 5, dt = (step / w) * span, hop = 2048 / rec.rate, n = rec.env.length;
  const stop = Math.min(rec.from + n * hop, v.b), mid = hi * 0.65, half = hi * 0.32;
  g.fillStyle = INK.voice;
  g.beginPath();
  for (let k = Math.max(0, Math.floor(Math.max(v.a, rec.from) / dt)); k * dt < stop; k++) {
    const a = Math.floor((k * dt - rec.from) / hop), b = Math.max(a + 1, Math.ceil(((k + 1) * dt - rec.from) / hop));
    let m = 0;
    for (let i = Math.max(0, a); i < b && i < n; i++) if (rec.env[i] > m) m = rec.env[i];
    const r = Math.max(1.5, Math.pow(Math.min(1, m / 0.7), 0.8) * half);
    pill(g, ((k * dt - v.a) / span) * w, mid - r, 3, 2 * r);
  }
  g.fill();
  g.fillStyle = INK.rec;
  g.fillRect(clamp(((now - v.a) / span) * w, 0, w - 1.5), 0, 1.5, hi);
}

function drawStrip(s, sc, peaks, dur, top) {
  if (!s.w) return;
  const g = wipe(s), w = s.w, hi = s.h, end = sc.end(), pos = sc === P.scene ? heardPos() : sc.pos, x = clamp(pos / end, 0, 1) * w;
  shadeLoop(g, sc, w, hi, end);
  if (peaks) for (const lit of [false, true]) {
    g.save();
    g.beginPath();
    g.rect(lit ? 0 : x, 0, lit ? x : w - x, hi);
    g.clip();
    g.globalAlpha = lit ? 1 : 0.55;
    g.fillStyle = INK.voice;
    bars(g, peaks, 0, (dur / end) * w, hi / 2, hi * 0.45, 5, 3, top);
    g.restore();
  }
  if (!sc.has()) return;
  g.fillStyle = INK.voice;
  g.fillRect(clamp(x, 0, w - 1.5), 0, 1.5, hi);
}

function barText(pos) {
  const g = studio.has() || rec.timed ? grid() : null;
  if (!g) return "";
  const k = Math.floor((pos - g.origin) / g.beat + 1e-4);
  return k < 0 ? "pickup" : "bar " + (Math.floor(k / g.beats) + 1) + "." + (mod(k, g.beats) + 1);
}

function drawNow() {
  if (S.view !== "studio") { if (S.tab === "blind") drawBlind(); else drawLab(); return; }
  const pos = rec.phase && rec.phase !== "measure" ? recordPos() : heardPos();
  drawHero(pos);
  markWord(pos);
  setText($("clock"), mmssd(pos));
  setText($("barPos"), barText(pos));
  if (rec.phase === "live") setText($("recClock"), mmssd(rec.frames / rec.rate));
  const line = $("laneHead");
  if (line) line.style.transform = "translateX(" + (clamp(pos / songEnd(), 0, 1) * hero.w).toFixed(1) + "px)";
  const time = $("pinTime");
  if (time && !S.pin) setText(time, pinText(currentPin()));
  drawCount(pos);
}

/* Click to move the playhead, drag to make a loop. */
function bindStage(el, sc) {
  let drag = null;
  const at = (e) => clamp((e.clientX - drag.box.left) / drag.box.width, 0, 1) * sc.end();
  const snap = (t) => {
    const g = sc === studio ? grid() : null;
    if (!g) return t;
    const s = g.origin + Math.round((t - g.origin) / g.beat) * g.beat;
    return s >= 0 && s <= sc.end() && (Math.abs(s - t) / sc.end()) * drag.box.width < 6 ? s : t;
  };
  el.addEventListener("pointerdown", (e) => {
    if (e.button !== 0 || rec.phase || P.scene !== sc || !sc.has()) return;
    drag = { id: e.pointerId, x: e.clientX, box: el.getBoundingClientRect(), moved: false, t: 0 };
    drag.t = at(e);
    try { el.setPointerCapture(e.pointerId); } catch { /* the pointer is already up */ }
  });
  el.addEventListener("pointermove", (e) => {
    if (!drag || e.pointerId !== drag.id || (!drag.moved && Math.abs(e.clientX - drag.x) < 6)) return;
    drag.moved = true;
    const a = snap(drag.t), b = snap(at(e));
    sc.draft = { a: Math.min(a, b), b: Math.max(a, b) };
    drawNow();
  });
  const drop = (e, ok) => {
    if (!drag || e.pointerId !== drag.id) return;
    const { moved } = drag, t = at(e), draft = sc.draft;
    drag = null;
    sc.draft = null;
    if (!ok) { drawNow(); return; }
    if (moved && draft && draft.b - draft.a >= 0.15) { setLoop(sc, draft); return; }
    if (sc.loop && (t < sc.loop.a || t > sc.loop.b)) { sc.loop = null; sc.loopOn = false; }
    seek(t);
    renderDock();
  };
  el.addEventListener("pointerup", (e) => drop(e, true));
  el.addEventListener("pointercancel", (e) => drop(e, false));
}

function markSliders() {
  const el = S.view === "studio" ? $("stage") : S.tab === "blind" ? $("blindStage") : $("labStage"), sc = P.scene;
  el.setAttribute("aria-valuemax", sc.end().toFixed(1));
  el.setAttribute("aria-valuenow", here().toFixed(1));
  el.setAttribute("aria-valuetext", mmssd(here()) + " of " + mmssd(sc.end()));
}


export { INK, bars, bindStage, blindView, bumpFontTick, drawNow, drawStrip, fit, fresh, hero, labView, markSliders, readInk };
