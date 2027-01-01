import { IOS, NARROW, S, amp, audible, clamp, hasVoice, ideaStamp, loudEnough, media, mem, mod, num, openTake, readyIdea, readyIdeas, silent, sleep, songEnd, takeBase, takeFile, takeOf, takeStamp, takes } from "./state.js";
import { analysisOf, clipNow, loadClip, measureClip, settled } from "./api.js";
import { drawNow, markSliders } from "./timeline.js";
import { flash, phrases, queueRender, render, renderDock, repin, settle, toast } from "./views.js";
import { cancelRecording, rec, stopRecording } from "./record.js";

/* ------------------------------------------------------------ sound */

const LEAD = 0.06, FADE = 0.006, FLIP = 0.012, AHEAD = 2.5;
const A = { ctx: null, out: null, buses: new Map(), ticks: {}, pending: new Set(), worklet: false };
const P = { scene: null, playing: false, starting: false, passes: [], timer: 0, token: 0, clickTo: 0 };

function session(type) {
  try { if (navigator.audioSession) navigator.audioSession.type = type; } catch { /* not every browser has it */ }
}

// Creates the context on the first tap. "native" keeps the hardware rate, which the iPhone needs while the mic is open.
async function wake(native = false) {
  if (!A.ctx || A.ctx.state === "closed") {
    const Context = window.AudioContext || window.webkitAudioContext;
    let ctx;
    try { ctx = new Context(native ? { latencyHint: "interactive" } : { latencyHint: "interactive", sampleRate: 48000 }); } catch { ctx = new Context(); }
    A.ctx = ctx;
    A.out = ctx.createGain();
    A.out.connect(ctx.destination);
    A.buses.clear();
    A.pending.clear();
    A.ticks = {};
    A.worklet = false;
    ctx.onstatechange = () => onState(ctx);
  }
  if (!rec.phase) session("playback");
  if (A.ctx.state !== "running") await Promise.race([A.ctx.resume().catch(() => {}), sleep(1500)]);
  return A.ctx;
}

async function closeContext() {
  const ctx = A.ctx;
  if (!ctx) return;
  if (P.playing) halt();
  A.ctx = null;
  A.out = null;
  A.buses.clear();
  A.pending.clear();
  P.passes = [];
  try { await ctx.close(); } catch { /* already closed */ }
}

function onState(ctx) {
  if (ctx !== A.ctx || (ctx.state !== "interrupted" && ctx.state !== "suspended")) return;
  if (rec.phase === "live") stopRecording("interrupted");
  else if (rec.phase === "count") cancelRecording("Something interrupted the mic.");
  else if (P.playing) pause();
}

function bus(key, parent, value = 0) {
  let b = A.buses.get(key);
  if (!b) {
    const node = A.ctx.createGain();
    node.gain.value = value;
    node.connect(parent || A.out);
    A.buses.set(key, (b = { node, value }));
  }
  return b.node;
}

// Linear, because two ideas usually carry the same voice and an equal-power fade would lift it by 3 dB.
function setBus(key, value, dur = FLIP, at = 0) {
  const b = A.buses.get(key);
  if (!b || b.value === value) return;
  const t = Math.max(A.ctx.currentTime, at), gain = b.node.gain;
  gain.cancelScheduledValues(t);
  gain.setValueAtTime(b.value, t);
  if (dur > 0) gain.linearRampToValueAtTime(value, t + dur);
  else gain.setValueAtTime(value, t);
  b.value = value;
}

// +12 dB for listening to what was removed, with a ceiling near -0.5 dB. The last gain undoes the node's own make-up.
function boost() {
  const b = A.buses.get("boost");
  if (b) return b.node;
  const up = A.ctx.createGain(), hold = A.ctx.createDynamicsCompressor(), trim = A.ctx.createGain();
  up.gain.value = 3.98;
  hold.threshold.value = -1.2;
  hold.knee.value = 0;
  hold.ratio.value = 20;
  hold.attack.value = 0.001;
  hold.release.value = 0.08;
  trim.gain.value = 0.924;
  up.connect(hold);
  hold.connect(trim);
  trim.connect(A.out);
  A.buses.set("boost", { node: up, value: 3.98 });
  return up;
}

/* A pass is one run of the timeline from "from" to "to", starting at context time "when".
   Loops are passes laid end to end, so clips that start late or end early stay in step. */

const passEnd = (p) => (p.to === Infinity ? Infinity : p.when + p.to - p.from);

function spawn(p, c, from = p.when) {
  p.keys.add(c.key);
  const cut = passEnd(p);
  let at = Math.max(p.when, from), off = p.from + at - p.when - c.base;
  if (off < 0) { at -= off; off = 0; }
  if (off >= c.buffer.duration - 0.002 || at >= cut) return;
  const src = A.ctx.createBufferSource(), env = A.ctx.createGain(), g = env.gain;
  src.buffer = c.buffer;
  if (off > 0) {
    g.value = 0;
    g.setValueAtTime(0, at);
    g.linearRampToValueAtTime(1, at + FADE);
  }
  src.connect(env);
  env.connect(c.to);
  src.start(at, off);
  if (cut !== Infinity) {
    const z = Math.max(cut, at + FADE);
    g.setValueAtTime(1, z);
    g.linearRampToValueAtTime(0, z + FADE);
    src.stop(z + FADE + 0.002);
  }
  const n = { src, env, key: c.key, at, over: false };
  src.onended = () => { src.disconnect(); env.disconnect(); p.nodes.delete(n); };
  p.nodes.add(n);
}

function endNode(p, n, at) {
  if (n.over) return;
  n.over = true;
  p.keys.delete(n.key);
  try {
    if (n.at >= at) { n.src.stop(); return; }
    n.env.gain.cancelScheduledValues(at);
    n.env.gain.setValueAtTime(1, at);
    n.env.gain.linearRampToValueAtTime(0, at + FADE);
    n.src.stop(at + FADE + 0.002);
  } catch { /* it already ended */ }
}

function addPass(when, from, to) {
  const p = { when, from, to, nodes: new Set(), keys: new Set() };
  for (const c of P.scene.channels()) spawn(p, c);
  P.passes.push(p);
}

const loopOf = (sc) => (sc && sc.loopOn && sc.loop && sc.loop.b - sc.loop.a > 0.1 ? sc.loop : null);

function posAt(t) {
  for (let i = P.passes.length - 1; i >= 0; i--) {
    const p = P.passes[i];
    if (t >= p.when) return Math.min(p.from + t - p.when, p.to);
  }
  return P.passes.length ? P.passes[0].from : P.scene.pos;
}

const lag = () => clamp(num(A.ctx.outputLatency) || num(A.ctx.baseLatency), 0, 0.6);
const heardPos = () => (P.playing && A.ctx ? posAt(A.ctx.currentTime - lag()) : P.scene.pos);

// Starts the timeline at "from". With keep, the old run plays on until the new one takes over.
function cue(from, opt = {}) {
  const at = opt.when || A.ctx.currentTime + LEAD, lp = opt.free ? null : loopOf(P.scene);
  if (lp && (from < lp.a - 0.002 || from > lp.b - 0.01)) from = lp.a;
  for (const p of P.passes) for (const n of [...p.nodes]) endNode(p, n, at);
  P.passes = opt.keep ? P.passes.filter((p) => p.when < at) : [];
  for (const p of P.passes) p.to = Math.min(p.to, p.from + at - p.when);
  dropTicks(at);
  P.clickTo = at;
  addPass(at, from, lp ? lp.b : Infinity);
  pump();
}

function pump() {
  if (!P.playing || !A.ctx) return;
  const now = A.ctx.currentTime, sc = P.scene, last = P.passes[P.passes.length - 1];
  P.passes = P.passes.filter((p) => p === last || passEnd(p) > now - 1);
  if (last.to !== Infinity) {
    const lp = loopOf(sc);
    let end = passEnd(last);
    if (!lp && end < now) { finish(); return; }
    while (lp && end < now + AHEAD) { addPass(end, lp.a, lp.b); end += lp.b - lp.a; }
  } else if (!rec.phase && posAt(now - lag()) >= sc.end()) { finish(); return; }
  clicks();
}

function halt() {
  P.playing = false;
  clearInterval(P.timer);
  P.timer = 0;
  if (A.ctx) for (const p of P.passes) for (const n of [...p.nodes]) endNode(p, n, A.ctx.currentTime + 0.002);
  P.passes = [];
  dropTicks(0);
}

function finish() {
  const sc = P.scene;
  halt();
  sc.pos = 0;
  rested();
}

function rested() {
  if (P.scene === studio && S.project && !readyIdea() && readyIdeas().length) { settle(); preload(); render(); }
  renderDock();
  drawNow();
}

async function play() {
  const sc = P.scene;
  if (!sc || rec.phase || P.playing || !sc.has()) return;
  const token = ++P.token;
  P.starting = true;
  stopShot();
  renderDock();
  const woke = wake();
  let ok = false;
  try { ok = await sc.ready(); await woke; } catch (err) { console.warn(err); }
  if (token !== P.token || sc !== P.scene) return;
  P.starting = false;
  if (!ok || !A.ctx || A.ctx.state !== "running") {
    flash(ok ? "Press Play once more to start the sound." : "This can't be played yet. Try again in a moment.");
    renderDock();
    return;
  }
  let at = clamp(sc.pos, 0, sc.end());
  if (!loopOf(sc) && at >= sc.end() - 0.03) at = 0;
  P.playing = true;
  P.passes = [];
  sc.channels();
  sc.mix(0);
  cue(at);
  clearInterval(P.timer);
  P.timer = setInterval(pump, 200);
  renderDock();
  tick();
}

function pause() {
  if (P.starting) { P.token++; P.starting = false; }
  if (P.playing && !rec.phase) {
    P.scene.pos = clamp(heardPos(), 0, P.scene.end());
    halt();
    rested();
  } else renderDock();
}

const toggle = () => (P.playing || P.starting ? pause() : play());

// Lets clips that finished loading join in, and lets clips that no longer belong leave.
function joinNew() {
  if (!P.playing || !A.ctx) return 0;
  const at = A.ctx.currentTime + LEAD, all = P.scene.channels(), keys = new Set(all.map((c) => c.key));
  let fresh = false;
  for (const p of P.passes) {
    if (passEnd(p) <= at) continue;
    for (const n of [...p.nodes]) if (!keys.has(n.key)) endNode(p, n, at);
    for (const c of all) if (!p.keys.has(c.key)) { spawn(p, c, at); fresh = true; }
  }
  return fresh ? at + 0.004 : 0;
}

function sync() {
  if (!P.scene || !A.ctx) return;
  const at = joinNew();
  P.scene.mix(FLIP, at);
}

function clipArrived() {
  sync();
  queueRender();
}

const here = () => (P.playing && A.ctx ? posAt(A.ctx.currentTime) : P.scene.pos);

function seek(t) {
  const sc = P.scene;
  if (!sc || rec.phase || !sc.has()) return;
  sc.pos = clamp(t, 0, sc.end());
  if (P.playing) cue(sc.pos);
  if (sc === studio) repin();
  markSliders();
  drawNow();
}

function reloop() {
  if (P.playing && !rec.phase) cue(posAt(A.ctx.currentTime + LEAD), { keep: true });
}

function setLoop(sc, lp) {
  sc.loop = lp;
  sc.loopOn = !!lp;
  if (lp && !P.playing) sc.pos = lp.a;
  reloop();
  if (sc === studio) repin();
  markSliders();
  renderDock();
  drawNow();
}

function toggleLoop() {
  const sc = P.scene;
  if (!sc || rec.phase || !sc.has()) return;
  if (sc.loop) {
    sc.loopOn = !sc.loopOn;
    reloop();
    if (sc === studio) repin();
    renderDock();
    drawNow();
    return;
  }
  let lp = { a: 0, b: sc.end() };
  if (sc === studio) {
    const pos = here(), all = phrases(), hit = all.find((x) => pos < x.b) || all[all.length - 1];
    if (hit) lp = { a: hit.a, b: Math.min(hit.b, sc.end()) };
  }
  setLoop(sc, lp);
}

function nudge(dir, byPhrase) {
  const pos = here(), g = P.scene === studio ? grid() : null;
  if (P.scene === studio && byPhrase) {
    const all = phrases();
    const next = dir > 0 ? all.find((x) => x.a > pos + 0.05) : [...all].reverse().find((x) => x.a < pos - 0.3);
    if (next) seek(next.a);
    else if (dir < 0) seek(0);
    return;
  }
  seek(pos + dir * (g ? g.beat * g.beats : 2));
}

let frame = 0;
function tick() {
  if (frame) return;
  const step = () => {
    frame = 0;
    drawNow();
    if (P.playing || rec.phase === "count" || rec.phase === "live") frame = requestAnimationFrame(step);
  };
  frame = requestAnimationFrame(step);
}

/* ------------------------------------------------------------ beat and click */

function grid() {
  const p = S.project;
  if (!p) return null;
  const idea = readyIdea();
  let bpm = num(idea && idea.bpm) || num(p.bpm);
  if (bpm < 20) {
    if (!S.click) return null;
    bpm = 90;
  }
  const beats = clamp(Math.round(num(p.beats_per_bar, 4)) || 4, 1, 16);
  const t = (idea && idea.source_takes.map(takeOf).find(Boolean)) || openTake(), an = analysisOf(t);
  const origin = !t ? 0 : an && num(an.downbeat_s) > 0 ? takeBase(t) + an.downbeat_s : num(t.at_s);
  return { bpm, beat: 60 / bpm, beats, origin };
}

function tickSound(strong) {
  const key = strong ? "high" : "low", rate = A.ctx.sampleRate;
  if (!A.ticks[key]) {
    const n = Math.round(rate * 0.04), buf = A.ctx.createBuffer(1, n, rate), x = buf.getChannelData(0);
    for (let i = 0; i < n; i++) x[i] = Math.sin((2 * Math.PI * (strong ? 1760 : 1175) * i) / rate) * Math.exp((-130 * i) / rate) * (strong ? 0.45 : 0.3);
    A.ticks[key] = buf;
  }
  return A.ticks[key];
}

function tickAt(t, strong) {
  const src = A.ctx.createBufferSource(), n = { src, t };
  src.buffer = tickSound(strong);
  src.connect(A.out);
  src.onended = () => { src.disconnect(); A.pending.delete(n); };
  src.start(t);
  A.pending.add(n);
}

function dropTicks(at) {
  for (const n of [...A.pending]) {
    if (n.t < at) continue;
    try { n.src.stop(); } catch { /* it already ended */ }
    A.pending.delete(n);
  }
}

function clicks() {
  const g = grid(), now = A.ctx.currentTime, far = now + 1.6;
  if (!S.click || !g || P.scene !== studio || (rec.phase && S.muteMusic)) { P.clickTo = 0; return; }
  const from = Math.max(P.clickTo, now);
  for (const p of P.passes) {
    const a = Math.max(from, p.when), b = Math.min(far, passEnd(p));
    if (b <= a) continue;
    const first = p.from + a - p.when, last = p.from + b - p.when;
    for (let k = Math.ceil((first - g.origin) / g.beat - 1e-6); ; k++) {
      const pos = g.origin + k * g.beat;
      if (pos >= last - 1e-6) break;
      tickAt(Math.max(now, p.when + pos - p.from), mod(k, g.beats) === 0);
    }
  }
  P.clickTo = Math.max(from, far);
}

function setClick(on) {
  S.click = on;
  mem.set("click", on ? "1" : "0");
  if (P.playing && A.ctx) {
    if (on) { P.clickTo = A.ctx.currentTime + 0.02; clicks(); } else dropTicks(0);
  }
  render();
}

/* ------------------------------------------------------------ the song as something to play */

const trims = new Map();

// Stems can sum a little quieter than the mastered mix. This finds the gain that lines them up.
function stemTrim(i) {
  const mix = clipNow(media(i.mix)), parts = i.tracks.map((t) => clipNow(media(t.file)));
  if (!mix || !parts.length || parts.some((p) => !p)) return 1;
  const key = mix.key + parts.map((p) => p.key).join(), old = trims.get(i.id);
  if (old && old.key === key) return old.gain;
  const x = mix.buffer.getChannelData(0), ys = parts.map((p) => p.buffer.getChannelData(0));
  const n = Math.min(x.length, ...ys.map((y) => y.length)), step = Math.max(1, Math.floor(n / 200000));
  let xy = 0, yy = 0;
  for (let k = 0; k < n; k += step) {
    let sum = 0;
    for (const y of ys) sum += y[k];
    xy += x[k] * sum;
    yy += sum * sum;
  }
  let gain = yy > 1e-9 ? clamp(xy / yy, 0.25, 4) : 1;
  if (Math.abs(20 * Math.log10(gain)) < 0.1) gain = 1;
  trims.set(i.id, { key, gain });
  return gain;
}

async function loadIdea(i) {
  const off = silent(i), jobs = [loadClip(media(i.mix), ideaStamp(i))];
  if (off.size) for (const t of i.tracks) if (!off.has(t.id)) jobs.push(loadClip(media(t.file), ideaStamp(i)));
  return (await Promise.all(jobs)).find(Boolean) || null;
}

const loadTake = (t) => loadClip(media(takeFile(t)), takeStamp(t));

const studio = {
  pos: 0, loop: null, loopOn: false, draft: null,
  has: () => !!readyIdea() || takes().length > 0,
  end: songEnd,
  keep() {
    const idea = readyIdea(), out = takes().filter(audible).map((t) => media(takeFile(t)));
    if (idea) out.push(media(idea.mix), ...idea.tracks.map((t) => media(t.file)));
    return out;
  },
  async ready() {
    const idea = readyIdea(), jobs = takes().filter(audible).map(loadTake);
    if (idea) jobs.push(loadIdea(idea));
    return (await Promise.all(jobs)).some(Boolean);
  },
  channels() {
    if (rec.phase && !rec.over) return [];
    const out = [], music = bus("music", A.out, 1);
    for (const i of readyIdeas()) {
      const g = "i:" + i.id, all = bus(g, music), mix = clipNow(media(i.mix));
      if (mix) out.push({ key: mix.key, buffer: mix.buffer, base: 0, to: bus(g + "/mix", all) });
      for (const t of i.tracks) {
        const c = clipNow(media(t.file));
        if (c) out.push({ key: c.key, buffer: c.buffer, base: 0, to: bus(g + "#" + t.id, bus(g + "/stems", all)) });
      }
    }
    for (const t of takes()) {
      const c = audible(t) ? clipNow(media(takeFile(t))) : null;
      if (c) out.push({ key: c.key, buffer: c.buffer, base: takeBase(t), to: bus("t:" + t.id, music) });
    }
    return out;
  },
  mix(dur = FLIP, at = 0) {
    if (!A.ctx) return;
    const all = readyIdeas(), want = readyIdea(), loaded = (i) => !!clipNow(media(i.mix));
    const loud = all.map((i) => i.lufs).filter(loudEnough), floor = loud.length ? Math.min(...loud) : 0;
    // Until the new idea has loaded, the old one keeps playing.
    const idea = want && !loaded(want) ? all.find((i) => i.id === S.heard && loaded(i)) || want : want;
    S.heard = idea ? idea.id : "";
    const extra = takes().filter(audible), ideaOn = idea && !(S.voiceOnly && !hasVoice(idea)), room = (ideaOn ? 1 : 0) + extra.length > 1 ? amp(-3) : 1;
    for (const i of all) {
      const g = "i:" + i.id, off = silent(i), quiet = S.voiceOnly && !hasVoice(i);
      const trim = loudEnough(i.lufs) ? amp(Math.min(0, floor - i.lufs)) : 1;
      const stems = off.size > 0 && i.tracks.every((t) => off.has(t.id) || settled(media(t.file)));
      setBus(g, idea && i.id === idea.id && !quiet ? trim * room : 0, dur, at);
      setBus(g + "/mix", stems ? 0 : 1, dur, at);
      setBus(g + "/stems", stems ? stemTrim(i) : 0, dur, at);
      for (const t of i.tracks) setBus(g + "#" + t.id, off.has(t.id) ? 0 : 1, dur, at);
    }
    for (const t of takes()) setBus("t:" + t.id, extra.includes(t) ? room : 0, dur, at);
    setBus("music", rec.phase && S.muteMusic ? 0 : 1, dur, at);
  }
};
P.scene = studio;

// Quietly fetches what Play and the number keys will need. Nothing sounds until a tap.
function preload() {
  if (S.view !== "studio" || !S.project) return;
  const idea = readyIdea(), small = NARROW.matches || IOS;
  if (idea) loadIdea(idea);
  for (const t of takes()) if (audible(t)) loadTake(t);
  const others = readyIdeas().filter((i) => i !== idea).sort((a, b) => num(b.created_ms) - num(a.created_ms));
  for (const i of others.slice(0, small ? 1 : 2)) if (!small || num(i.dur_s) <= 90) loadClip(media(i.mix), ideaStamp(i));
  if (idea && !small && num(idea.dur_s) <= 240) for (const t of idea.tracks) loadClip(media(t.file), ideaStamp(idea));
}

/* ------------------------------------------------------------ one-off previews */

const shot = { key: "", src: null, gain: null };

function stopShot() {
  const { src, gain } = shot;
  shot.key = "";
  shot.src = null;
  if (!src || !A.ctx) return;
  const t = A.ctx.currentTime;
  try { gain.gain.setTargetAtTime(0, t, 0.004); src.stop(t + 0.03); } catch { /* it already ended */ }
}

async function playShot(key, url, opt = {}) {
  const same = shot.key === key;
  stopShot();
  if (same || rec.phase) { render(); return; }
  if (P.playing || P.starting) pause();
  shot.key = key;
  render();
  const woke = wake();
  const e = await loadClip(url, opt.stamp || "");
  await woke;
  if (shot.key !== key) return;
  if (!e || !A.ctx || measureClip(e).peakDb < -80) {
    shot.key = "";
    toast(opt.empty || "There is nothing to hear here.");
    render();
    return;
  }
  const src = A.ctx.createBufferSource(), gain = A.ctx.createGain();
  src.buffer = e.buffer;
  src.connect(gain);
  gain.connect(opt.boost ? boost() : A.out);
  src.onended = () => {
    gain.disconnect();
    if (shot.src === src) { shot.key = ""; shot.src = null; render(); }
  };
  shot.src = src;
  shot.gain = gain;
  src.start();
  render();
}


export { A, FLIP, P, boost, bus, clipArrived, closeContext, cue, grid, halt, heardPos, here, lag, loopOf, nudge, pause, play, playShot, posAt, preload, pump, seek, session, setBus, setClick, setLoop, shot, stopShot, studio, sync, tick, tickAt, toggle, toggleLoop, trims, wake };
