/* ------------------------------------------------------------ helpers */

const $ = (id) => document.getElementById(id);
const clamp = (x, lo, hi) => Math.min(hi, Math.max(lo, x));
const sleep = (ms) => new Promise((done) => setTimeout(done, ms));
const num = (x, other = 0) => (typeof x === "number" && Number.isFinite(x) ? x : other);
const list = (x) => (Array.isArray(x) ? x : []);
const amp = (d) => Math.pow(10, d / 20);
const mod = (a, n) => ((a % n) + n) % n;
const pct = (x) => (x * 100).toFixed(3) + "%";
const cap = (s) => (s ? s.charAt(0).toUpperCase() + s.slice(1) : "");
const words = (s) => String(s || "").replace(/_/g, " ");
const plural = (n, one) => n + " " + one + (n === 1 ? "" : "s");
const short = (x, places = 1) => String(Math.round(num(x) * 10 ** places) / 10 ** places);
const sentence = (s) => {
  const t = cap(words(String(s || "").trim()));
  return t && !/[.!?]$/.test(t) ? t + "." : t;
};
const mmss = (t) => {
  const s = Math.max(0, Math.floor(num(t) + 1e-6));
  return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0");
};
const mmssd = (t) => {
  const d = Math.max(0, Math.floor(num(t) * 10 + 1e-6));
  return mmss(Math.floor(d / 10)) + "." + (d % 10);
};

const IOS = /iP(hone|ad|od)/.test(navigator.userAgent) || (navigator.platform === "MacIntel" && navigator.maxTouchPoints > 1);
const NARROW = window.matchMedia("(max-width: 719px)");

const mem = {
  get(key, other = "") {
    try { const v = localStorage.getItem("studio:" + key); return v === null ? other : v; } catch { return other; }
  },
  set(key, value) {
    try { if (value === null) localStorage.removeItem("studio:" + key); else localStorage.setItem("studio:" + key, String(value)); } catch { /* private browsing */ }
  }
};

function add(el, kids) {
  for (const kid of kids.flat(Infinity)) {
    if (kid === null || kid === undefined || kid === false || kid === "") continue;
    el.append(kid.nodeType ? kid : String(kid));
  }
  return el;
}

function h(tag, props, ...kids) {
  const el = document.createElement(tag), p = props || {};
  for (const k of Object.keys(p)) {
    const v = p[k];
    if (v === undefined || v === null || k === "value") continue;
    if (k.startsWith("aria-")) el.setAttribute(k, String(v));
    else if (v === false) continue;
    else if (k === "class") el.className = v;
    else if (k === "style") for (const s of Object.keys(v)) el.style.setProperty(s, v[s]);
    else if (k.startsWith("on")) el.addEventListener(k.slice(2), v);
    else if (k === "checked" || k === "disabled" || k === "open") el[k] = true;
    else el.setAttribute(k, v === true ? "" : String(v));
  }
  if (tag === "button" && !p.type) el.type = "button";
  add(el, kids);
  if (p.value !== undefined && p.value !== null) el.value = p.value;
  return el;
}

function icon(name) {
  const svg = $("ico").content.firstElementChild.cloneNode(true);
  svg.firstElementChild.setAttribute("href", "#i-" + name);
  return svg;
}

function setText(el, text) {
  if (el.textContent !== text) el.textContent = text;
}

// Replaces what is inside el and keeps the scroll position and keyboard focus where they were.
function mount(el, ...kids) {
  const active = document.activeElement;
  const key = active && active !== el && el.contains(active) ? active.getAttribute("data-k") : "";
  const left = el.scrollLeft;
  el.replaceChildren();
  add(el, kids);
  if (left) el.scrollLeft = left;
  if (key) {
    const again = el.querySelector('[data-k="' + CSS.escape(key) + '"]');
    if (again) again.focus({ preventScroll: true });
  }
}

const seen = new Map();
function changed(key, value) {
  const now = JSON.stringify(value) || "";
  if (seen.get(key) === now) return false;
  seen.set(key, now);
  return true;
}

/* ------------------------------------------------------------ what the page knows */

const EMPTY_CATALOG = { moods: [], drum_kits: [], clean_presets: [], mod_presets: [], drum_pieces: [], instruments: [], fx_racks: [], measured_irs: [], voice_personas: [], voice_packs: [] };
const catalogNote = () => (S.catalogState === "offline" ? "Catalog unavailable while offline." : "Loading catalog...");

// Natural settings per effect (all 20 ModPreset IDs). "by" says what the Amount slider moves.
// The 10 layering presets (including formant_dark and formant_bright, which bake fixed -4.5/+4.0 st
// formant shifts inside VoiceMod unit variants) blend dry/wet by strength in od_mod_take.
const NATURAL = {
  tune_natural: { by: "strength", amount: 0.65, strength: 0.65, semitones: 0, formant: 0 },
  tune_firm: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  deeper: { by: "shift", amount: 0.5, strength: 1, semitones: -2, formant: -2 },
  brighter: { by: "shift", amount: 0.5, strength: 1, semitones: 0, formant: 2 },
  octave_down: { by: "shift", amount: 0.5, strength: 1, semitones: -12, formant: -3 },
  harmony_third: { by: "strength", amount: 0.6, strength: 0.6, semitones: 0, formant: 0 },
  double: { by: "strength", amount: 0.5, strength: 0.5, semitones: 0, formant: 0 },
  vocoder: { by: "strength", amount: 0.8, strength: 0.8, semitones: 0, formant: 0 },
  whisper: { by: "strength", amount: 0.7, strength: 0.7, semitones: 0, formant: 0 },
  phone: { by: "strength", amount: 0.8, strength: 0.8, semitones: 0, formant: 0 },
  choir_stack: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  formant_dark: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  formant_bright: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  cassette_demo: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  octave_shimmer: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  intimate_air: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  velvet_double: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  cathedral_vox: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  tape_crooner: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 },
  ghost_harmony: { by: "strength", amount: 1, strength: 1, semitones: 0, formant: 0 }
};

const KINDS = [["vocal", "Vocal"], ["hum", "Hum"], ["beatbox", "Beatbox"], ["object", "Object"]];
const SHARPS = ["C", "C\u266F", "D", "E\u266D", "E", "F", "F\u266F", "G", "G\u266F", "A", "B\u266D", "B"];
const FLATS = ["C", "D\u266D", "D", "E\u266D", "E", "F", "F\u266F", "G", "A\u266D", "A", "B\u266D", "B"];
const SCALES = ["major", "minor", "dorian", "pentatonic", "phrygian", "locrian", "harmonic_minor", "diminished"];
const MAX_WAV = 134217728;
const LEAD_IN = 0.25;

const S = {
  catalog: EMPTY_CATALOG, catalogState: "loading", songs: [], online: true,
  pid: "", project: null, rev: 0, busy: 0, view: "studio", tab: "takes",
  idea: "", heard: "", hold: "", peek: "", take: "", track: "", litNote: "",
  muted: new Set(), solo: new Set(), hear: new Map(), wanted: new Set(), cleaning: new Map(),
  voiceOnly: false, lanesOpen: !NARROW.matches, allNotes: false, cadence: mem.get("cadence", "1") !== "0",
  kind: mem.get("kind", "vocal"), mic: mem.get("mic"), mics: [], speaker: "",
  click: mem.get("click") === "1", muteMusic: mem.get("mute") === "1", along: null,
  pin: null, unsaved: [], asked: new Set(), autoLag: 0, takeName: "", booted: false
};
if (!KINDS.some((k) => k[0] === S.kind)) S.kind = "vocal";

const base = (pid = S.pid) => "/api/projects/" + encodeURIComponent(pid);
const media = (rel, pid = S.pid) => (rel ? "/media/" + encodeURIComponent(pid) + "/" + String(rel).split("/").map(encodeURIComponent).join("/") : "");
const labelOf = (group, id, other) => {
  const hit = list(S.catalog[group]).find((x) => x.id === id);
  return hit ? hit.label : other || cap(words(id));
};
const blurbOf = (group, id) => {
  const hit = list(S.catalog[group]).find((x) => x.id === id);
  return hit ? hit.blurb || "" : "";
};

const gone = new Set();
const hidden = (kind, id) => gone.has(S.pid + "/" + kind + "/" + id);
const takes = () => (S.project ? S.project.takes.filter((t) => !hidden("takes", t.id)) : []);
const ideas = () => (S.project ? S.project.ideas.filter((i) => !hidden("ideas", i.id)) : []);
const isReady = (i) => !!i && i.status === "ready" && !!i.mix;
const readyIdeas = () => ideas().filter(isReady);
const ideaOf = (id) => ideas().find((i) => i.id === id) || null;
const takeOf = (id) => takes().find((t) => t.id === id) || null;
const readyIdea = () => { const i = ideaOf(S.idea); return isReady(i) ? i : null; };
const openTake = () => takeOf(S.take);
const loudEnough = (x) => typeof x === "number" && x > -60 && x < 0;

const takeBase = (t) => num(t.at_s) - num(t.lead_in_s);
const takeEnd = (t) => takeBase(t) + num(t.dur_s);
const takeFile = (t) => (t.clean && t.cleaned.length ? t.clean : t.raw);
const takeStamp = (t) => [t.status, t.preset, t.lufs, t.cleaned.join()].join("|");
const ideaStamp = (i) => [i.status, i.lufs, i.dur_s, i.render_ms].join("|");
const inIdea = (t, idea) => !!idea && idea.source_takes.includes(t.id);
const hasVoice = (idea) => idea.tracks.some((t) => t.role === "vocal");

// A take sounds on its own when no idea holds it yet: the open one, and any that is newer than the idea.
function audible(t) {
  const idea = readyIdea();
  if (inIdea(t, idea)) return S.voiceOnly && !hasVoice(idea);
  if (S.hear.has(t.id)) return S.hear.get(t.id);
  return t.id === S.take || (!!idea && num(t.created_ms) > num(idea.created_ms) && t.kind !== "object");
}

function silent(idea) {
  const off = new Set(), solo = idea.tracks.some((t) => S.solo.has(t.id));
  for (const t of idea.tracks) {
    if (S.voiceOnly && hasVoice(idea)) { if (t.role !== "vocal") off.add(t.id); }
    else if (solo ? !S.solo.has(t.id) : S.muted.has(t.id)) off.add(t.id);
  }
  return off;
}

function songEnd() {
  const idea = readyIdea();
  let end = idea ? num(idea.dur_s) : 0;
  for (const t of takes()) if (t.id === S.take || inIdea(t, idea) || audible(t)) end = Math.max(end, takeEnd(t));
  return Math.max(end, 0.5);
}


export { $, EMPTY_CATALOG, FLATS, IOS, KINDS, LEAD_IN, MAX_WAV, NARROW, NATURAL, S, SCALES, SHARPS, amp, audible, base, blurbOf, cap, catalogNote, changed, clamp, gone, h, hasVoice, icon, ideaOf, ideaStamp, ideas, inIdea, isReady, labelOf, list, loudEnough, media, mem, mmss, mmssd, mod, mount, num, openTake, pct, plural, readyIdea, readyIdeas, sentence, setText, short, silent, sleep, songEnd, takeBase, takeFile, takeOf, takeStamp, takes, words };
