import { MAX_DOCS, touchDoc, trimDocs } from "./doc_cache.js";
import { IOS, NARROW, S, clamp, list, media, num, sentence, sleep, takeStamp } from "./state.js";
import { P, clipArrived } from "./audio.js";
import { flash, queueRender, toast } from "./views.js";

/* ------------------------------------------------------------ talking to the studio */

class ApiError extends Error {
  constructor(status, code = "", detail = "") {
    super(detail || code || "status " + status);
    this.status = status;
    this.code = code;
    this.detail = detail;
  }
}

async function api(method, route, body, opt = {}) {
  for (let tries = 0; ; tries++) {
    const headers = {};
    if (method !== "GET" && method !== "HEAD") headers["X-Sounds-Studio"] = "1";
    const init = { method, cache: "no-store", signal: opt.signal, headers };
    if (body !== undefined) { headers["Content-Type"] = "application/json"; init.body = JSON.stringify(body); }
    const res = await fetch(route, init);
    if (res.status === 503 && tries < 4) {
      flash("Busy, retrying...");
      await sleep(1000 * clamp(Number(res.headers.get("Retry-After")) || 2, 1, 10));
      if (opt.signal && opt.signal.aborted) throw new DOMException("stale", "AbortError");
      continue;
    }
    const text = await res.text();
    let data = null;
    try { data = text ? JSON.parse(text) : null; } catch { data = null; }
    if (!res.ok) throw new ApiError(res.status, data && data.error, data && data.detail);
    return data;
  }
}

function explain(err) {
  if (!err || err.name === "AbortError") return "";
  if (err.status === 503) return "The studio is busy right now. Try again in a moment.";
  if (err.status) return sentence(err.detail) || "The studio answered with " + err.status + ".";
  return "Can't reach the studio. Is it still running?";
}

function fail(err, lead = "") {
  const text = explain(err);
  if (text) toast((lead ? lead + " " : "") + text);
}

// Media loads share a few slots, so the server never sees a burst of connections.
const slots = { free: 6, line: [] };
async function limited(work) {
  if (slots.free > 0) slots.free--;
  else await new Promise((go) => slots.line.push(go));
  try { return await work(); } finally {
    const next = slots.line.shift();
    if (next) next(); else slots.free++;
  }
}

/* ------------------------------------------------------------ peaks, notes and analysis files */

const docs = new Map();
let docTick = 0;

// Returns what is known now: undefined while loading, null when the file isn't there. Loads or refreshes on its own.
function doc(url, stamp) {
  if (!url) return null;
  let e = docs.get(url);
  if (e && e.stamp === stamp && !(e.retry && Date.now() > e.retry)) {
    touchDoc(docs, url, e);
    return e.value;
  }
  if (!e) {
    e = { value: undefined };
    docs.set(url, e);
    trimDocs(docs, MAX_DOCS);
  } else {
    touchDoc(docs, url, e);
  }
  e.stamp = stamp;
  e.retry = 0;
  const mark = (e.mark = {});
  limited(async () => {
    const res = await fetch(url);
    if (res.status === 404) return null;
    if (!res.ok) throw new ApiError(res.status);
    return res.json();
  }).catch(() => {
    if (e.mark === mark) e.retry = Date.now() + 8000;
    return e.value === undefined ? null : e.value;
  }).then((value) => {
    if (e.mark !== mark || docs.get(url) !== e) return;
    e.value = value;
    docTick++;
    queueRender();
  });
  return e.value;
}

// Checked again after every change to the song. An unchanged file costs one small 304.
const docStamp = (t) => takeStamp(t) + "|" + S.rev;
const analysisOf = (t) => (t ? doc(media(t.analysis), docStamp(t)) : null);
const peaksDoc = (t) => (t ? doc(media(t.peaks), docStamp(t)) : null);

// The spoken shape of a take: words, syllables, consonant hits and phrases. Absent on older takes.
const prosodyShapes = new WeakMap();
function prosodyOf(t) {
  if (!t || typeof t.prosody !== "string" || !t.prosody) return null;
  const raw = doc(media(t.prosody), docStamp(t) + "|" + String(t.transcript || ""));
  if (!raw || typeof raw !== "object") return null;
  let pr = prosodyShapes.get(raw);
  if (pr) return pr;
  const all = list(raw.words).map((x) => (x && typeof x === "object" ? {
    word: String(x.word || "").trim(), punct: String(x.punct || ""), start_s: num(x.start_s), end_s: Math.max(num(x.end_s), num(x.start_s)),
    is_content: !!x.is_content, tier: 0
  } : null));
  const syllables = list(raw.syllables).filter((x) => x && typeof x === "object").map((x) => ({
    p: num(x.p_center_s, num(x.onset_s)), tier: clamp(Math.round(num(x.stress_tier)), 0, 3), word: Math.round(num(x.word_idx, -1))
  }));
  for (const s of syllables) { const x = all[s.word]; if (x && s.tier > x.tier) x.tier = s.tier; }
  const words = all.filter((x) => x && x.word).sort((a, b) => a.start_s - b.start_s);
  const transients = list(raw.transients).filter((x) => x && (x.kind === "plosive" || x.kind === "sibilant") && num(x.strength) >= 0.35)
    .map((x) => ({ at: num(x.at_s), strength: clamp(num(x.strength), 0, 1), kind: x.kind }));
  pr = { words, syllables, transients, transcript: String(raw.transcript || ""), stamp: [words.length, syllables.length, transients.length, String(raw.transcript || "").length].join(".") };
  prosodyShapes.set(raw, pr);
  return pr;
}

// The word under a moment, measured from the start of the take's file. -1 between words.
function wordAt(pr, rel, guess = -1) {
  const ws = pr.words;
  if (guess >= 0 && guess < ws.length && rel >= ws[guess].start_s && rel < ws[guess].end_s + 0.04) return guess;
  let lo = 0, hi = ws.length - 1, hit = -1;
  while (lo <= hi) {
    const m = (lo + hi) >> 1;
    if (ws[m].start_s <= rel) { hit = m; lo = m + 1; } else hi = m - 1;
  }
  return hit >= 0 && rel < ws[hit].end_s + 0.04 ? hit : -1;
}

const cadenceOn = (t, pr = prosodyOf(t)) => S.cadence && !!pr && pr.syllables.length > 0;

/* ------------------------------------------------------------ decoded audio */

const clips = new Map();
let useTick = 0, decoder = null;

const clipNow = (url) => { const e = url ? clips.get(url) : null; return e && e.buffer ? e : null; };

function decode(bytes) {
  const Offline = window.OfflineAudioContext || window.webkitOfflineAudioContext;
  if (!decoder) decoder = new Offline(1, 1, 48000);
  return new Promise((ok, bad) => {
    const job = decoder.decodeAudioData(bytes, ok, bad);
    if (job && job.then) job.then(ok, bad);
  });
}

async function fetchClip(e) {
  for (let tries = 0; ; tries++) {
    const res = await fetch(e.url);
    if (res.status === 404 || res.status === 403) return { missing: true };
    if (res.status === 503 && tries < 4) { await sleep(1000); continue; }
    if (!res.ok) throw new ApiError(res.status);
    const etag = res.headers.get("ETag") || "";
    if (e.buffer && etag && etag === e.etag) {
      if (res.body) res.body.cancel().catch(() => {});
      return { same: true };
    }
    const bytes = await res.arrayBuffer();
    try { return { etag, buffer: await decode(bytes) }; } catch { return { missing: true }; }
  }
}

// Resolves with the clip, or null when it can't be had. The same address is only decoded again when the file changed.
function loadClip(url, stamp = "") {
  if (!url) return Promise.resolve(null);
  let e = clips.get(url);
  if (!e) clips.set(url, (e = { url, key: url, stamp: null, etag: "", buffer: null, missing: 0, job: null, used: 0, peaks: null, lufs: null, peakDb: 0 }));
  e.used = ++useTick;
  if (e.stamp === stamp) {
    if (e.job) return e.job;
    if (e.buffer) return Promise.resolve(e);
    if (e.missing > Date.now()) return Promise.resolve(null);
  }
  e.stamp = stamp;
  const mark = (e.mark = {});
  e.job = limited(() => fetchClip(e)).then((got) => {
    if (e.mark !== mark) return e.job || (e.buffer ? e : null);
    e.job = null;
    if (got.same) return e;
    if (got.missing) { e.missing = Date.now() + 12000; clipArrived(); return e.buffer ? e : null; }
    e.buffer = got.buffer;
    e.etag = got.etag;
    e.key = url + "#" + ++useTick;
    e.peaks = null;
    e.lufs = null;
    e.missing = 0;
    trimClips();
    clipArrived();
    return e;
  }, () => {
    if (e.mark !== mark) return e.job || (e.buffer ? e : null);
    e.job = null;
    e.stamp = null;
    return e.buffer ? e : null;
  });
  return e.job;
}

function trimClips() {
  const room = (IOS || NARROW.matches ? 220 : 900) * 1048576;
  const keep = new Set(P.scene ? P.scene.keep() : []);
  let total = 0;
  const held = [];
  for (const e of clips.values()) {
    if (!e.buffer) continue;
    const size = e.buffer.length * e.buffer.numberOfChannels * 4;
    total += size;
    held.push({ e, size });
  }
  held.sort((a, b) => a.e.used - b.e.used);
  for (const { e, size } of held) {
    if (total <= room) break;
    if (keep.has(e.url)) continue;
    clips.delete(e.url);
    total -= size;
  }
}

const settled = (url) => { const e = clips.get(url); return !!e && (!!e.buffer || e.missing > 0); };

function peaksOf(e, count = 480) {
  if (e.peaks) return e.peaks;
  const out = new Array(count).fill(0), n = e.buffer.length;
  for (let ch = 0; ch < Math.min(2, e.buffer.numberOfChannels); ch++) {
    const x = e.buffer.getChannelData(ch);
    for (let i = 0; i < n; i++) {
      const v = x[i] < 0 ? -x[i] : x[i], k = Math.floor((i / n) * count);
      if (v > out[k]) out[k] = v;
    }
  }
  return (e.peaks = out);
}

// Integrated loudness and sample peak. Mono counts as two equal channels, like the server's numbers.
function measureClip(e) {
  if (e.lufs !== null) return e;
  const buf = e.buffer, n = buf.length, hop = 4800, cells = Math.ceil(n / hop), z = new Float64Array(cells);
  const channels = Math.min(2, buf.numberOfChannels), twice = channels === 1 ? 2 : 1;
  let peak = 0;
  for (let ch = 0; ch < channels; ch++) {
    const x = buf.getChannelData(ch);
    let a1 = 0, a2 = 0, b1 = 0, b2 = 0;
    for (let i = 0; i < n; i++) {
      const s = x[i], m = s < 0 ? -s : s;
      if (m > peak) peak = m;
      const y = 1.53512485958697 * s + a1;
      a1 = -2.69169618940638 * s + 1.69065929318241 * y + a2;
      a2 = 1.19839281085285 * s - 0.73248077421585 * y;
      const w = y + b1;
      b1 = -2 * y + 1.99004745483398 * w + b2;
      b2 = y - 0.99007225036621 * w;
      z[Math.floor(i / hop)] += w * w * twice;
    }
  }
  const lufs = (p) => -0.691 + 10 * Math.log10(p + 1e-20);
  const mean = (xs) => xs.reduce((a, b) => a + b, 0) / Math.max(1, xs.length);
  const blocks = [];
  if (cells < 4) blocks.push(z.reduce((a, b) => a + b, 0) / Math.max(1, n));
  for (let i = 0; i + 4 <= cells; i++) blocks.push((z[i] + z[i + 1] + z[i + 2] + z[i + 3]) / (4 * hop));
  const loud = blocks.filter((p) => lufs(p) > -70);
  e.peakDb = 20 * Math.log10(peak + 1e-9);
  if (!loud.length) { e.lufs = -99; return e; }
  const gate = lufs(mean(loud)) - 10, kept = loud.filter((p) => lufs(p) > gate);
  e.lufs = lufs(mean(kept.length ? kept : loud));
  return e;
}


export { ApiError, analysisOf, api, cadenceOn, clipNow, doc, docTick, docs, explain, fail, loadClip, measureClip, peaksDoc, peaksOf, prosodyOf, settled, wordAt };
