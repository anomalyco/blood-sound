import { MAX_DOCS, clearDocs, pruneDocs } from "./doc_cache.js";
import { $, EMPTY_CATALOG, FLATS, KINDS, NARROW, S, SCALES, SHARPS, base, cap, catalogNote, changed, clamp, h, ideas, list, media, mem, mmss, mount, num, plural, readyIdea, sentence, setText, short, takes, words } from "./state.js";
import { api, docs, fail } from "./api.js";
import { A, P, nudge, pause, preload, setClick, setLoop, stopShot, studio, toggle, toggleLoop, trims } from "./audio.js";
import { bindStage, blindView, bumpFontTick, drawNow, fit, fresh, hero, labView, markSliders, readInk } from "./timeline.js";
import { alignWords, currentPin, fillWordsPop, flash, flip, flipCadence, flipVoice, followFor, followText, keep, keyGuess, matchTake, moodButton, moodProblem, pickTrack, queueRender, refresh, render, renderBanner, renderDock, renderHello, renderTell, renderTop, sendNote, settle, sketch, sketchPlan, toast } from "./views.js";
import { cancelRecording, importFiles, measureLag, overPlan, pairKey, rec, recover, refreshMics, savedLag, stopRecording, toggleRecording } from "./record.js";
import { blind, flipBlind, lab, labTake, loadBlind, loadLab, modLabel, pickVersion, versions } from "./rx_ab.js";

/* ------------------------------------------------------------ songs */

let line = new AbortController();

const autoTitle = () => "Song, " + new Date().toLocaleDateString(undefined, { day: "numeric", month: "short" });

function resetSong(pid) {
  line.abort();
  line = new AbortController();
  Object.assign(S, { pid, project: null, rev: 0, busy: 0, idea: "", heard: "", hold: "", peek: "", take: "", track: "", litNote: "", voiceOnly: false, allNotes: false, along: null, pin: null });
  for (const held of [S.muted, S.solo, S.hear, S.wanted, S.cleaning, S.asked, fresh, trims]) held.clear();
  clearDocs(docs);
  Object.assign(studio, { pos: 0, loop: null, loopOn: false, draft: null });
  Object.assign(lab, { pos: 0, loop: null, loopOn: false, draft: null, take: "", version: "", heard: "", removed: null, lastMod: "", waiting: "", patchName: "" });
  for (const [key, b] of [...A.buses]) if (/^(i:|t:|lab:)/.test(key)) { b.node.disconnect(); A.buses.delete(key); }
}

function online(yes) {
  if (S.online === yes) return;
  S.online = yes;
  if (yes && S.catalogState !== "ready") loadCatalog();
  renderBanner();
}

async function loadSongs() {
  const got = await api("GET", "/api/projects");
  S.songs = list(got && got.projects).sort((a, b) => num(b.updated_ms) - num(a.updated_ms));
  renderSongs();
  renderTop();
  renderHello();
}

async function makeSong(title) {
  const p = await api("POST", "/api/projects", { title: title.trim() || autoTitle(), bpm: 0 });
  resetSong(p.id);
  history.replaceState(null, "", hrefOf(p.id, S.view, S.tab));
  applyProject(p);
  mem.set("last", p.id);
  loadSongs().catch(() => {});
  return p;
}

async function newSong(title) {
  if (rec.phase) return;
  if (P.playing || P.starting) pause();
  stopShot();
  closePops();
  try {
    const p = await makeSong(title);
    $("newText").value = "";
    go(p.id, "studio");
  } catch (err) { fail(err, "The song didn't start."); }
}

async function openSong(pid) {
  if (P.playing || P.starting) pause();
  stopShot();
  resetSong(pid);
  render();
  if (!pid) return;
  try {
    await reload();
    mem.set("last", pid);
  } catch (err) {
    if (S.pid !== pid || err.name === "AbortError") return;
    if (err.status === 404) { await lostSong(); return; }
    if (err.status) fail(err); else online(false);
  }
  schedulePoll();
}

async function lostSong() {
  toast("That song isn't here anymore.");
  mem.set("last", null);
  await loadSongs().catch(() => {});
  resetSong("");
  go(S.songs.length ? S.songs[0].id : "", "studio");
  schedulePoll();
}

async function reload() {
  const pid = S.pid;
  if (!pid) return;
  const p = await api("GET", base(pid), undefined, { signal: line.signal });
  if (S.pid === pid && (!S.project || num(p.rev) >= S.rev)) applyProject(p);
}

function applyProject(p) {
  const prev = S.project && S.project.id === p.id ? S.project : null;
  p.takes = list(p.takes).map((t) => ({ ...t, cleaned: list(t.cleaned), mods: list(t.mods) }));
  p.ideas = list(p.ideas).map((i) => ({ ...i, tracks: list(i.tracks), source_takes: list(i.source_takes) }));
  p.patches = list(p.patches);
  p.notes = list(p.notes);
  S.project = p;
  S.rev = num(p.rev);
  pruneDocs(docs, p, media, MAX_DOCS);
  for (const [id, preset] of [...S.cleaning]) {
    const t = p.takes.find((x) => x.id === id);
    if (!S.asked.has(id) || (t && t.status === "working")) continue;
    S.cleaning.delete(id);
    S.asked.delete(id);
    if (t && t.status === "ready" && t.cleaned.includes(preset) && labTake() && labTake().id === id) lab.version = "clean:" + preset;
  }
  if (prev) news(prev, p);
  settle();
  if (S.view === "lab" && S.tab === "takes") loadLab();
  refresh();
  markSliders();
  schedulePoll();
}

// Says what just finished. New ideas are shown when nothing plays, and only offered when something does.
function news(prev, p) {
  const before = (group) => new Map(prev[group].map((x) => [x.id, x]));
  const oldIdeas = before("ideas"), oldNotes = before("notes"), oldTakes = before("takes"), oldPatches = before("patches");
  for (const i of p.ideas) {
    const old = oldIdeas.get(i.id), was = old ? old.status : "";
    if (i.status === "ready" && was !== "ready") {
      const mine = S.wanted.delete(i.id), still = !P.playing && !P.starting && !rec.phase;
      if (still && (mine || !readyIdea())) { S.idea = i.id; S.hold = ""; matchTake(); flash("Idea " + i.letter + " is ready."); }
      else toast("Idea " + i.letter + " is ready.", { label: "Flip to " + i.letter, ms: 9000, action: () => { flip(i.id); if (S.view !== "studio") go(S.pid, "studio"); } });
    } else if (i.status === "failed" && was === "working") {
      S.hold = i.id;
      flash("Idea " + i.letter + " didn't work out. " + sentence(i.error), 8000);
    }
  }
  for (const n of p.notes) {
    const old = oldNotes.get(n.id), made = p.ideas.find((i) => i.id === n.reply_idea);
    if (old && old.status !== n.status && n.status === "done") flash(made ? "Done, made " + made.letter + "." : "Done. " + sentence(n.reply), 8000);
  }
  for (const t of p.takes) {
    const old = oldTakes.get(t.id);
    for (const m of t.mods) {
      if (m.id !== lab.waiting || m.status === "working") continue;
      lab.waiting = "";
      if (m.status === "failed") toast("The effect didn't work. " + sentence(m.error));
      else if (S.view === "lab" && !P.playing && labTake() && labTake().id === t.id) { lab.lastMod = "mod:" + m.id; lab.version = lab.lastMod; }
      else toast(modLabel(m) + " is ready.");
    }
    if (old && old.status === "working" && t.status === "failed" && S.view === "studio") flash("That take couldn't be cleaned, but the original is safe. " + sentence(t.error), 8000);
  }
  for (const x of p.patches) {
    const old = oldPatches.get(x.id);
    if (old && old.status === "working" && x.status === "ready") toast(x.name + " is ready to play.");
  }
}

let metaLine = Promise.resolve();
function saveMeta(patch) {
  const pid = S.pid;
  metaLine = metaLine.then(async () => {
    const p = S.project;
    if (!p || S.pid !== pid) return;
    try {
      await api("POST", base() + "/meta", {
        if_rev: S.rev, title: p.title, bpm: num(p.bpm), beats_per_bar: num(p.beats_per_bar, 4), swing_pct: num(p.swing_pct, 50),
        key_root: num(p.key_root), key_scale: p.key_scale || "major", ...patch
      });
      await reload();
    } catch (err) {
      if (err.status !== 409) { fail(err); return; }
      await reload().catch(() => {});
      toast("The song changed while you were editing. This is the latest, so try once more.");
    }
    renderKeyPop();
  });
  return metaLine;
}

let pollTimer = 0;
function working() {
  const p = S.project, busy = (x) => x.status === "working";
  return S.busy > 0 || (!!p && (p.takes.some((t) => busy(t) || t.mods.some(busy)) || p.ideas.some(busy) || p.patches.some(busy) || p.notes.some(busy)));
}

function schedulePoll() {
  clearTimeout(pollTimer);
  if (!document.hidden) pollTimer = setTimeout(poll, working() ? 1000 : 4000);
}

async function poll() {
  const pid = S.pid;
  clearTimeout(pollTimer);
  try {
    if (pid) {
      const now = await api("GET", base(pid) + "/rev", undefined, { signal: line.signal });
      if (pid === S.pid) {
        online(true);
        S.busy = num(now.busy);
        if (!S.project || num(now.rev) !== S.rev) await reload();
      }
    } else {
      await loadSongs();
      online(true);
      if (S.songs.length && !S.pid && !rec.phase) go(S.songs[0].id, S.view, S.tab);
    }
  } catch (err) {
    if (err.name !== "AbortError" && pid === S.pid) {
      if (err.status === 404) { await lostSong(); return; }
      if (!err.status) online(false);
    }
  }
  schedulePoll();
}

/* ------------------------------------------------------------ where we are */

const hrefOf = (pid, view, tab) => "#/" + [pid && "p/" + encodeURIComponent(pid), view === "lab" && "voice", view === "lab" && tab === "blind" && "blind"].filter(Boolean).join("/");

function go(pid, view, tab = "takes") {
  const to = hrefOf(pid, view, tab);
  if (location.hash === to) route(); else location.hash = to;
}

function readRoute() {
  const parts = location.hash.replace(/^#\/?/, "").split("/");
  let pid = "";
  if (parts[0] === "p") {
    if (/^[a-z0-9][a-z0-9-]{0,47}$/.test(parts[1] || "")) pid = parts[1];
    parts.splice(0, 2);
  }
  const view = parts[0] === "voice" ? "lab" : "studio";
  return { pid, view, tab: view === "lab" && parts[1] === "blind" ? "blind" : "takes" };
}

function route() {
  if (rec.phase) {
    history.replaceState(null, "", hrefOf(S.pid, S.view, S.tab));
    flash("Stop recording first.");
    return;
  }
  const to = readRoute(), pid = to.pid || S.pid, moved = to.view !== S.view || to.tab !== S.tab;
  if (moved) {
    if (P.playing || P.starting) pause();
    stopShot();
    S.view = to.view;
    S.tab = to.tab;
    P.scene = to.view === "studio" ? studio : to.tab === "blind" ? blind : lab;
    $("app").dataset.view = S.view;
    $("studio").hidden = S.view !== "studio";
    $("lab").hidden = S.view !== "lab";
    if (P.scene === lab) { lab.take = S.take; loadLab(); }
    if (P.scene === blind && !blind.sets) loadBlind();
    window.scrollTo(0, 0);
  }
  if (pid !== S.pid) { openSong(pid); return; }
  if (moved) preload();
  render();
  markSliders();
}

/* ------------------------------------------------------------ small windows */

let anchor = null;
function setAnchor(el) { anchor = el; }
const openPop = () => document.querySelector("[popover]:popover-open");
function closePops() {
  const pop = openPop();
  if (pop) pop.hidePopover();
}

function place(pop) {
  const w = Math.min(Number(pop.dataset.width) || 340, window.innerWidth - 16), tall = window.innerHeight;
  const r = anchor && anchor.isConnected ? anchor.getBoundingClientRect() : { left: 8, top: 56, bottom: 64 };
  const up = pop.hasAttribute("data-up") || tall - r.bottom < r.top;
  pop.style.width = w + "px";
  pop.style.left = clamp(r.left, 8, window.innerWidth - w - 8) + "px";
  pop.style.top = up ? "auto" : r.bottom + 8 + "px";
  pop.style.bottom = up ? tall - r.top + 8 + "px" : "auto";
  pop.style.maxHeight = Math.max(200, (up ? r.top : tall - r.bottom) - 16) + "px";
}

function ago(ms) {
  const min = Math.floor((Date.now() - num(ms)) / 60000);
  if (min < 1) return "just now";
  if (min < 60) return min + " min ago";
  if (min < 1440) return Math.floor(min / 60) + " h ago";
  return new Date(num(ms)).toLocaleDateString(undefined, { day: "numeric", month: "short" });
}

function renderSongs() {
  if (!changed("songs", [S.songs, S.pid, Math.floor(Date.now() / 60000)])) return;
  mount($("songList"), S.songs.length ? S.songs.map((p) => h("button", { class: "song", "data-k": "song-" + p.id, "aria-current": p.id === S.pid, onclick: () => { closePops(); go(p.id, "studio"); } },
    h("b", null, p.title || p.id), h("span", { class: "small dim" }, ago(p.updated_ms)),
    h("span", { class: "small dim" }, [plural(num(p.takes), "take"), plural(num(p.ideas), "idea"), num(p.open_notes) > 0 && plural(p.open_notes, "open note")].filter(Boolean).join(", ")))) : h("p", { class: "dim" }, "No songs yet."));
}

function renderKeyPop() {
  const p = S.project;
  if (!p) return;
  const names = /major|lydian/.test(p.key_scale || "major") ? FLATS : SHARPS, scales = SCALES.includes(p.key_scale) || !p.key_scale ? SCALES : [...SCALES, p.key_scale];
  setText($("keyWhy"), p.key_source === "user" ? "You set this key." : p.key_source === "default" ? "No key yet. Pick one, or let the next take decide." : keyGuess() ? "This is a gentle guess from your singing. Pick another if it sounds wrong." : "Heard in your singing. Pick another if it sounds wrong.");
  mount($("roots"), names.map((name, i) => h("button", { class: "btn", "data-k": "root-" + i, "aria-pressed": p.key_source !== "default" && num(p.key_root) === i, onclick: () => saveMeta({ key_root: i }) }, name)));
  mount($("scaleSel"), scales.map((s) => h("option", { value: s }, cap(words(s)))));
  $("scaleSel").value = p.key_scale || "major";
}

function renderBpmPop() {
  const p = S.project;
  if (!p) return;
  $("bpmIn").value = num(p.bpm) > 0 ? short(p.bpm) : "";
  mount($("beatsSel"), [2, 3, 4, 5, 6, 7, 9, 12].map((n) => h("option", { value: n }, n)));
  $("beatsSel").value = String(num(p.beats_per_bar, 4));
  $("swingIn").value = String(Math.round(num(p.swing_pct, 50)));
  setText($("swingText"), $("swingIn").value + "%");
}

const want = { mood: "intimate", kit: "", follow: null };

function showFollow() {
  const v = clamp(Math.round(num(want.follow, followFor(want.mood))), 0, 100);
  $("sketchFollow").value = String(v);
  setText($("sketchFollowText"), followText(v));
}

function renderSketchPop() {
  const plan = { melody: $("sketchMelody").value, beat: $("sketchBeat").value }, all = list(S.catalog.moods);
  if (!all.some((m) => m.id === want.mood)) want.mood = all.length ? all[0].id : "intimate";
  const pick = (m) => moodButton(m, moodProblem(m.id, plan), want.mood === m.id, () => { want.mood = m.id; want.follow = null; renderSketchPop(); });
  const song = all.filter((m) => !m.id.startsWith("speech_")), speech = all.filter((m) => m.id.startsWith("speech_"));
  mount($("sketchMoods"), all.length ? [song.map(pick), speech.length > 0 && h("div", { class: "pill moodsep" }, "Speech cadence"), speech.map(pick)] : h("p", { class: "dim small" }, catalogNote()));
  showFollow();
  $("sketchGo").disabled = !all.length || !!moodProblem(want.mood, plan);
}

function fillSketchPop() {
  const ok = takes().filter((t) => t.status === "ready"), plan = sketchPlan(), option = (t) => h("option", { value: t.id }, t.name + ", " + mmss(t.dur_s));
  mount($("sketchMelody"), h("option", { value: "" }, "No melody"), ok.filter((t) => t.kind === "vocal" || t.kind === "hum").map(option));
  mount($("sketchBeat"), h("option", { value: "" }, "No beat"), ok.filter((t) => t.kind === "beatbox" || t.kind === "object").map(option));
  $("sketchMelody").value = plan.melody;
  $("sketchBeat").value = plan.beat;
  const kits = list(S.catalog.drum_kits);
  $("sketchKitField").hidden = !kits.length;
  $("sketchDuo").hidden = !kits.length;
  mount($("sketchKit"), h("option", { value: "" }, "Automatic"), kits.map((k) => h("option", { value: String(k.id), title: k.blurb || "" }, k.label || cap(words(k.id)))));
  if (!kits.some((k) => k.id === want.kit)) want.kit = "";
  $("sketchKit").value = want.kit;
  renderSketchPop();
}

function renderRecPop() {
  const saved = savedLag(), now = saved === null ? num(S.autoLag) : saved;
  $("lagIn").value = String(now);
  setText($("lagText"), now + " ms" + (saved === null ? ", automatic" : ""));
  $("lagAuto").disabled = saved === null;
  $("optClick").checked = S.click;
  $("optMute").checked = S.muteMusic;
  if (!changed("mics", [S.mics, S.mic])) return;
  const pick = $("micSel");
  mount(pick, h("option", { value: "" }, S.mics.length ? "System default" : "Names appear after your first take"), S.mics.filter((m) => m.id !== "default").map((m) => h("option", { value: m.id }, m.label)));
  pick.value = S.mics.some((m) => m.id === S.mic) ? S.mic : "";
  pick.disabled = !S.mics.length;
}

function parseVoiceNotes(raw) {
  const out = [];
  for (const part of String(raw || "").split(",")) {
    const tok = part.trim();
    if (!tok) continue;
    const [mRaw, dRaw] = tok.split(":");
    const midi = Number(mRaw), dur = dRaw === undefined || dRaw.trim() === "" ? 0.45 : Number(dRaw);
    if (!Number.isFinite(midi) || midi < 24 || midi > 108 || !Number.isFinite(dur) || dur < 0.05 || dur > 16) return null;
    out.push({ midi, dur_s: dur, vel: 0.82 });
  }
  return out;
}

function syncVoicePop() {
  const mode = $("voiceMode").value, isSpeak = mode === "speak", isChoir = mode === "choir";
  const packs = list(S.catalog.voice_packs), hasPacks = isSpeak && packs.length > 0;
  $("voicePackField").hidden = !hasPacks;
  $("voicePack").disabled = !hasPacks;
  const picked = hasPacks ? packs.find((p) => p.file === $("voicePack").value) : null;
  const pvoices = picked ? list(picked.voices) : [];
  $("voicePackVoiceField").hidden = !picked || !pvoices.length;
  $("voicePackVoice").disabled = !picked || !pvoices.length;
  if (picked) {
    const prev = $("voicePackVoice").value;
    mount($("voicePackVoice"), pvoices.map((v) => h("option", { value: v.name }, v.name)));
    if (pvoices.some((v) => v.name === prev)) $("voicePackVoice").value = prev;
  }
  $("voicePersonaField").hidden = isChoir || !!picked;
  $("voiceSingFields").hidden = isSpeak;
  $("voiceNotesField").hidden = isSpeak || !!$("voiceMelody").value;
  $("voiceChairsField").hidden = !isChoir;
  $("voiceSpaceField").hidden = !isChoir && $("voiceLang").value !== "latin";
  $("voiceText").maxLength = isSpeak ? 2000 : 1000;
  $("voiceGo").disabled = !S.project;
}

function fillVoicePop() {
  const packs = list(S.catalog.voice_packs), prevPack = $("voicePack").value;
  mount($("voicePack"), h("option", { value: "" }, "Built-in parametric"), packs.map((p) => h("option", { value: p.file }, p.name || p.file)));
  $("voicePack").value = packs.some((p) => p.file === prevPack) ? prevPack : "";
  const personas = list(S.catalog.voice_personas), prevPer = $("voicePersona").value || "neutral";
  mount($("voicePersona"), personas.length ? personas.map((p) => h("option", { value: p.id, title: p.blurb || "" }, p.label || cap(words(p.id)))) : h("option", { value: "neutral" }, "Neutral"));
  $("voicePersona").value = personas.some((p) => p.id === prevPer) ? prevPer : "neutral";
  const mel = takes().filter((t) => t.status === "ready" && t.analysis && (t.kind === "vocal" || t.kind === "hum"));
  const prevMel = $("voiceMelody").value;
  mount($("voiceMelody"), h("option", { value: "" }, "Typed notes below"), mel.map((t) => h("option", { value: t.id }, t.name + ", " + mmss(t.dur_s))));
  $("voiceMelody").value = mel.some((t) => t.id === prevMel) ? prevMel : "";
  const irs = list(S.catalog.measured_irs), prevSp = $("voiceSpace").value || "heslington";
  mount($("voiceSpace"), h("option", { value: "dry" }, "Dry"), irs.map((r) => h("option", { value: r.id, title: r.blurb || "" }, r.label || cap(words(r.id)))));
  $("voiceSpace").value = prevSp === "dry" || irs.some((r) => r.id === prevSp) ? prevSp : (irs.length ? irs[0].id : "dry");
  syncVoicePop();
}

async function submitVoicePop() {
  if (!S.project) return;
  const mode = $("voiceMode").value, text = $("voiceText").value.trim(), name = $("voiceName").value.trim();
  if (!text) { $("voiceText").focus(); return; }
  let path = "/speak", body = { text, name };
  if (mode === "speak") {
    const pack = !$("voicePack").disabled ? $("voicePack").value : "";
    if (pack) { body.pack = pack; if (!$("voicePackVoice").disabled) body.voice = $("voicePackVoice").value; }
    else body.persona = $("voicePersona").value || "neutral";
  } else {
    path = "/sing";
    const melody = $("voiceMelody").value;
    if (melody) body.melody_take = melody;
    else {
      const notes = parseVoiceNotes($("voiceNotes").value);
      if (!notes || !notes.length) { toast("Enter notes like 60:0.4, 62:0.4, 64:0.6."); $("voiceNotes").focus(); return; }
      body.notes = notes;
    }
    body.lang = $("voiceLang").value || "en";
    body.persona = $("voicePersona").value || "neutral";
    body.choir = mode === "choir";
    body.chairs = clamp(Math.round(Number($("voiceChairs").value)) || 4, 1, 24);
    body.space = $("voiceSpace").value || "heslington";
  }
  closePops();
  try {
    const got = await api("POST", base() + path, body);
    if (got && got.take && got.take.id) S.take = got.take.id;
    await reload();
  } catch (err) { fail(err, "The voice take didn't start."); }
}

const FILL = { popSongs: () => { $("renameText").value = S.project ? S.project.title || "" : ""; $("renameForm").hidden = !S.project; renderSongs(); loadSongs().catch(() => {}); }, popKey: renderKeyPop, popBpm: renderBpmPop, popSketch: fillSketchPop, popWords: fillWordsPop, popVoice: fillVoicePop, popRec: () => { renderRecPop(); refreshMics(); } };

/* ------------------------------------------------------------ keys and taps */

function writeNote() {
  if (!S.project) return;
  $("dock").classList.add("telling");
  $("tellText").focus();
}

function leaveNote() {
  $("tellText").blur();
  $("dock").classList.remove("telling");
}

function onKey(e) {
  if (e.defaultPrevented || e.metaKey || e.ctrlKey || e.altKey || e.isComposing) return;
  const el = e.target instanceof Element ? e.target : document.body, box = el.closest("textarea, select, input:not([type=range]):not([type=radio]):not([type=checkbox])");
  if (box) {
    if (e.key === "Escape" && box.id === "tellText") { e.preventDefault(); leaveNote(); }
    return;
  }
  if (document.querySelector("dialog[open]") || openPop()) return;
  const key = e.key.length === 1 ? e.key.toLowerCase() : e.key, sideways = key === "ArrowLeft" || key === "ArrowRight";
  if (key === " ") {
    if (el.closest("button, summary, a, input[type=radio], input[type=checkbox]")) return;
    e.preventDefault();
    if (e.repeat) return;
    if (rec.phase === "live") stopRecording(); else toggle();
    return;
  }
  if (sideways) {
    if (el.closest("input")) return;
    e.preventDefault();
    nudge(key === "ArrowRight" ? 1 : -1, e.shiftKey);
    return;
  }
  if (e.repeat) return;
  if (key === "?") { $("keys").showModal(); return; }
  if (key === "l") { toggleLoop(); return; }
  if (key === "Escape") {
    if (rec.phase === "count" || rec.phase === "opening") cancelRecording();
    else if (P.scene.loop) setLoop(P.scene, null);
    else if (S.track) pickTrack(S.track);
    return;
  }
  if (/^[1-9]$/.test(key)) {
    const n = Number(key) - 1;
    if (P.scene === blind) flipBlind(n);
    else if (P.scene === lab) { const v = versions().filter((x) => !x.boost)[n]; if (v) pickVersion(v.id); }
    else if (ideas()[n]) flip(ideas()[n].id);
    return;
  }
  if (S.view !== "studio") return;
  if (key === "r") toggleRecording();
  else if (key === "k") keep(S.idea);
  else if (key === "m") setClick(!S.click);
  else if (key === "v") flipVoice();
  else if (key === "c") flipCadence();
  else if (key === "n") { e.preventDefault(); writeNote(); }
}

function setKind(kind) {
  S.kind = kind;
  S.along = null;
  mem.set("kind", kind);
  renderDock();
}

function bind() {
  const on = (id, type, fn) => $(id).addEventListener(type, fn);
  for (const [id, name] of [["kindsDock", "kinddock"], ["kindsPop", "kindpop"]]) mount($(id), KINDS.map(([kind, label]) => h("label", null, h("input", { type: "radio", name, value: kind, checked: S.kind === kind, "data-kind": kind, onchange: () => setKind(kind) }), h("span", null, label))));

  bindStage($("stage"), studio);
  bindStage($("labStage"), lab);
  bindStage($("blindStage"), blind);

  on("playBtn", "click", toggle);
  on("recBtn", "click", toggleRecording);
  on("clickBtn", "click", () => setClick(!S.click));
  on("labBtn", "click", () => go(S.pid, S.view === "lab" ? "studio" : "lab"));
  on("labLoop", "click", toggleLoop);
  for (const id of ["alongBtn", "alongPop"]) on(id, "click", () => { S.along = !overPlan().on; renderDock(); });

  on("tell", "submit", (e) => { e.preventDefault(); sendNote(); });
  on("tellText", "focus", () => { if (!S.pin || !$("tellText").value) S.pin = currentPin(); renderTell(); });
  on("tellText", "blur", () => { if (!$("tellText").value.trim()) { S.pin = null; $("dock").classList.remove("telling"); renderTell(); } });
  on("tellOpen", "click", () => { if ($("dock").classList.contains("telling")) leaveNote(); else writeNote(); });

  on("renameForm", "submit", (e) => { e.preventDefault(); const title = $("renameText").value.trim(); if (title) saveMeta({ title }).then(() => loadSongs()).catch(() => {}); closePops(); });
  on("newForm", "submit", (e) => { e.preventDefault(); newSong($("newText").value); });
  on("scaleSel", "change", () => saveMeta({ key_scale: $("scaleSel").value }));

  const scale = (k) => { const v = Number($("bpmIn").value) || 0; if (v) $("bpmIn").value = short(clamp(v * k, 30, 260)); };
  const taps = [];
  const tap = () => {
    const now = performance.now();
    if (taps.length && now - taps[taps.length - 1] > 2200) taps.length = 0;
    taps.push(now);
    if (taps.length > 9) taps.shift();
    if (taps.length > 2) $("bpmIn").value = short(clamp((60000 * (taps.length - 1)) / (now - taps[0]), 30, 260));
  };
  on("bpmHalf", "click", () => scale(0.5));
  on("bpmTwice", "click", () => scale(2));
  on("bpmTap", "pointerdown", tap);
  on("bpmTap", "click", (e) => { if (!e.detail) tap(); });
  on("swingIn", "input", () => setText($("swingText"), $("swingIn").value + "%"));
  on("bpmForm", "submit", (e) => {
    e.preventDefault();
    const bpm = Number($("bpmIn").value);
    if (!(bpm >= 30 && bpm <= 260)) { $("bpmIn").focus(); return; }
    saveMeta({ bpm, beats_per_bar: Number($("beatsSel").value), swing_pct: Number($("swingIn").value) });
    closePops();
  });

  on("sketchMelody", "change", renderSketchPop);
  on("sketchBeat", "change", renderSketchPop);
  on("sketchMix", "click", () => { $("sketchSeed").value = String(1 + Math.floor(Math.random() * 99998)); });
  on("sketchKit", "change", () => { want.kit = $("sketchKit").value; });
  on("sketchFollow", "input", () => { want.follow = Number($("sketchFollow").value); showFollow(); });
  on("sketchForm", "submit", (e) => {
    e.preventDefault();
    if (moodProblem(want.mood, { melody: $("sketchMelody").value, beat: $("sketchBeat").value })) return;
    const follow = clamp(num(Number($("sketchFollow").value), followFor(want.mood)), 0, 100) / 100;
    sketch(want.mood, $("sketchMelody").value, $("sketchBeat").value, clamp(Math.round(Number($("sketchSeed").value)) || 1, 1, 99999), $("sketchKit").value, follow);
    closePops();
  });
  on("wordsForm", "submit", (e) => { e.preventDefault(); alignWords(); });
  for (const id of ["voiceMode", "voicePack", "voiceMelody", "voiceLang"]) on(id, "change", syncVoicePop);
  on("voiceForm", "submit", (e) => { e.preventDefault(); submitVoicePop(); });

  on("micSel", "change", () => { S.mic = $("micSel").value; mem.set("mic", S.mic); renderRecPop(); });
  on("takeName", "input", () => { S.takeName = $("takeName").value; });
  on("optClick", "change", () => setClick($("optClick").checked));
  on("optMute", "change", () => { S.muteMusic = $("optMute").checked; mem.set("mute", S.muteMusic ? "1" : "0"); });
  on("lagIn", "input", () => { mem.set(pairKey(), $("lagIn").value); renderRecPop(); });
  on("lagAuto", "click", () => { mem.set(pairKey(), null); renderRecPop(); });
  on("lagMeasure", "click", measureLag);
  on("importBtn", "click", () => { closePops(); $("file").click(); });
  on("file", "change", () => { const picked = [...$("file").files]; $("file").value = ""; importFiles(picked); });

  for (const pop of document.querySelectorAll("[popover]")) pop.addEventListener("beforetoggle", (e) => { if (e.newState === "open") { place(pop); FILL[pop.id](); } });
  for (const id of ["light", "keys"]) {
    on(id, "click", (e) => { if (e.target === $(id)) $(id).close(); });
    on(id + "Close", "click", () => $(id).close());
  }
  on("lightImg", "click", () => $("lightPic").classList.toggle("full"));

  // After a tap the button lets go of the focus, so Space means play again. Keyboard focus is left alone.
  let touched = -1e9;
  document.addEventListener("pointerdown", () => { touched = performance.now(); }, true);
  document.addEventListener("click", (e) => { const b = e.target instanceof Element && e.target.closest("[popovertarget]"); if (b) anchor = b; }, true);
  for (const type of ["click", "change"]) document.addEventListener(type, () => {
    if (performance.now() - touched < 800) setTimeout(() => {
      const a = document.activeElement;
      if (a && a.matches("button, summary, a, input[type=radio]") && !a.closest("[popover], dialog")) a.blur();
    }, 0);
  });
  document.addEventListener("keydown", onKey);

  const hasFiles = (e) => !!e.dataTransfer && [...e.dataTransfer.types].includes("Files");
  let depth = 0;
  window.addEventListener("dragenter", (e) => { if (hasFiles(e)) { e.preventDefault(); depth++; $("drop").hidden = false; } });
  window.addEventListener("dragover", (e) => { if (hasFiles(e)) e.preventDefault(); });
  window.addEventListener("dragleave", (e) => { if (hasFiles(e)) { depth = Math.max(0, depth - 1); if (!depth) $("drop").hidden = true; } });
  window.addEventListener("drop", (e) => {
    if (!hasFiles(e)) return;
    e.preventDefault();
    depth = 0;
    $("drop").hidden = true;
    importFiles(e.dataTransfer.files);
  });

  window.addEventListener("hashchange", route);
  window.addEventListener("beforeunload", (e) => { if (rec.phase === "live" || rec.phase === "saving") { e.preventDefault(); e.returnValue = ""; } });
  document.addEventListener("visibilitychange", () => { if (document.hidden) clearTimeout(pollTimer); else if (S.booted) poll(); });
  NARROW.addEventListener("change", () => { S.lanesOpen = !NARROW.matches; render(); });
  if (navigator.mediaDevices && navigator.mediaDevices.addEventListener) navigator.mediaDevices.addEventListener("devicechange", refreshMics);

  const measure = () => { fit(hero); fit(labView); fit(blindView); drawNow(); queueRender(); };
  const watch = new ResizeObserver(measure);
  for (const id of ["stage", "labStage", "blindStage"]) watch.observe($(id));
  window.addEventListener("resize", measure);
  if (window.visualViewport) {
    // Keeps the bar above the on-screen keyboard.
    const lift = () => {
      const v = window.visualViewport, gap = window.innerHeight - v.height - v.offsetTop;
      $("dock").style.transform = v.scale < 1.05 && gap > 80 ? "translateY(" + -Math.round(gap) + "px)" : "";
    };
    window.visualViewport.addEventListener("resize", lift);
    window.visualViewport.addEventListener("scroll", lift);
  }
  if (document.fonts && document.fonts.load) document.fonts.load('500 11px "OpenMono Cond"').then(() => { bumpFontTick(); drawNow(); }, () => {});
}

async function start() {
  try { await loadSongs(); } catch (err) {
    online(false);
    setTimeout(start, 3000);
    return;
  }
  online(true);
  S.booted = true;
  const at = readRoute(), last = mem.get("last");
  const pid = at.pid || (S.songs.some((p) => p.id === last) ? last : S.songs.length ? S.songs[0].id : "");
  if (pid !== at.pid) history.replaceState(null, "", hrefOf(pid, at.view, at.tab));
  route();
  recover();
  schedulePoll();
}

readInk();
bind();
for (const s of [hero, labView, blindView]) fit(s);
render();
function loadCatalog() {
  api("GET", "/api/catalog").then((got) => {
    const next = { ...EMPTY_CATALOG };
    for (const k of Object.keys(EMPTY_CATALOG)) if (got && Array.isArray(got[k])) next[k] = got[k];
    S.catalog = next;
    S.catalogState = "ready";
    render();
    try { if ($("popSketch") && $("popSketch").matches(":popover-open")) fillSketchPop(); } catch {}
    try { if ($("popVoice") && $("popVoice").matches(":popover-open")) fillVoicePop(); } catch {}
  }).catch(() => {
    if (S.catalogState !== "ready") {
      S.catalogState = "offline";
      render();
      try { if ($("popSketch") && $("popSketch").matches(":popover-open")) fillSketchPop(); } catch {}
    }
  });
}
loadCatalog();
start();


export { closePops, go, makeSong, newSong, reload, renderRecPop, setAnchor };
