import { $, FLATS, KINDS, NARROW, S, SHARPS, audible, base, catalogNote, changed, clamp, gone, h, icon, ideaOf, ideaStamp, ideas, inIdea, isReady, list, loudEnough, media, mem, mmss, mod, mount, num, openTake, pct, plural, readyIdea, readyIdeas, sentence, setText, short, silent, songEnd, takeBase, takeOf, takes, words } from "./state.js";
import { analysisOf, api, doc, docTick, docs, fail, prosodyOf, wordAt } from "./api.js";
import { P, heardPos, loopOf, preload, seek, studio, sync } from "./audio.js";
import { INK, bars, drawNow, hero, markSliders } from "./timeline.js";
import { dropKept, overPlan, rec, saveKept } from "./record.js";
import { renderLab } from "./rx_ab.js";
import { closePops, newSong, reload, setAnchor } from "./app.js";

/* ------------------------------------------------------------ saying things */

let flashText = "", flashTimer = 0;

function flash(text, ms = 5000) {
  if (S.view !== "studio") { if (text) toast(text, { ms: Math.min(ms, 6000) }); return; }
  flashText = text;
  clearTimeout(flashTimer);
  flashTimer = setTimeout(() => { flashText = ""; renderSay(); }, ms);
  renderSay();
}

// Upload progress has one home, so it never piles up as separate messages.
const progress = (text) => { if (S.view === "studio") flash(text, 60000); };

function toast(text, opt = {}) {
  let over = false, timer = 0;
  const end = (undone) => {
    if (over) return;
    over = true;
    clearTimeout(timer);
    box.remove();
    if (!undone && opt.done) opt.done();
  };
  const box = h("div", { class: "toast" }, h("span", null, text),
    opt.label && h("button", { class: "btn quiet", onclick: () => { end(true); opt.action(); } }, opt.label));
  timer = setTimeout(() => end(false), opt.ms || 5000);
  $("toasts").append(box);
}

function noTune(t) {
  if (!t || t.status !== "ready" || (t.kind !== "vocal" && t.kind !== "hum")) return false;
  const an = analysisOf(t);
  return !!an && !list(an.melody).length && !list(an.beats).length;
}

function baseSay() {
  const all = takes(), t = openTake();
  if (!S.project || !all.length || rec.phase) return "";
  if (t && t.status === "working") return t.cleaned.length ? "Working on it." : "Saved. Cleaning it up.";
  if (t && t.status === "failed") return "This take couldn't be cleaned, but the original is safe. " + sentence(t.error);
  if (noTune(t)) return "I couldn't hear a clear melody. Try humming closer to the mic, or mark this take as beats.";
  const busy = ideas().find((i) => i.status === "working");
  return busy ? "Working on idea " + busy.letter + "." : "";
}

function renderSay() {
  const t = openTake(), offer = !flashText && !rec.phase && noTune(t);
  if (!changed("say", [flashText || baseSay(), offer && t.id])) return;
  mount($("say"), flashText || baseSay(), offer && h("button", { class: "mini", "data-k": "asbeats", onclick: () => readAs(t, "beats") }, "Read it as beats"));
}

async function readAs(t, mode) {
  try {
    await api("POST", base() + "/takes/" + encodeURIComponent(t.id) + "/analyze", { mode, known_bpm: 0 });
    flash("Listening to it again.");
    await reload();
  } catch (err) { fail(err); }
}

/* ------------------------------------------------------------ choosing what to hear */

// Follows the idea: the voice on screen is the one that idea was built from.
function matchTake() {
  const i = readyIdea(), t = openTake();
  if (!i || (t && (inIdea(t, i) || num(t.created_ms) > num(i.created_ms)))) return;
  const own = i.source_takes.map(takeOf).find(Boolean);
  if (own) S.take = own.id;
}

function settle(force = false) {
  const all = readyIdeas(), was = S.idea;
  if (!readyIdea() && (force || !P.playing)) S.idea = all.length ? all[all.length - 1].id : "";
  if (S.idea !== was || !openTake()) matchTake();
  const last = takes();
  if (!openTake()) S.take = last.length ? last[last.length - 1].id : "";
  const i = readyIdea();
  if (S.track && !(i && i.tracks.some((t) => t.id === S.track))) S.track = "";
}

function refresh() {
  preload();
  sync();
  render();
}

function flip(id) {
  const i = ideaOf(id);
  if (!i || rec.phase) return;
  S.peek = "";
  if (!isReady(i)) { S.hold = S.hold === id ? "" : id; render(); return; }
  S.hold = "";
  if (S.idea !== id) {
    S.idea = id;
    matchTake();
    if (S.track && !i.tracks.some((t) => t.id === S.track)) S.track = "";
  }
  refresh();
  markSliders();
}

function showTake(id) {
  S.take = id;
  refresh();
}

function setMember(set, id) {
  if (set.has(id)) set.delete(id); else set.add(id);
  refresh();
}

function flipVoice() {
  if (!readyIdea()) return;
  S.voiceOnly = !S.voiceOnly;
  refresh();
}

function pickTrack(id) {
  S.track = S.track === id ? "" : id;
  render();
}

async function keep(id) {
  const i = ideaOf(id);
  if (!isReady(i)) return;
  i.kept = !i.kept;
  render();
  try {
    await api("POST", base() + "/ideas/" + encodeURIComponent(i.id) + "/keep", { kept: i.kept });
    await reload();
  } catch (err) {
    i.kept = !i.kept;
    render();
    fail(err);
  }
}

// Hides it now and deletes it in 8 seconds, unless he changes his mind.
function dropLater(kind, item, label) {
  const pid = S.pid, key = pid + "/" + kind + "/" + item.id, was = { idea: S.idea, take: S.take };
  if (gone.has(key) || rec.phase) return;
  gone.add(key);
  S.hold = "";
  S.peek = "";
  settle(true);
  refresh();
  const back = () => { gone.delete(key); if (S.pid === pid) { S.idea = was.idea; S.take = was.take; settle(); refresh(); } };
  toast("Deleted " + label + ".", {
    label: "Undo", ms: 8000, action: back,
    done: async () => {
      try { await api("DELETE", base(pid) + "/" + kind + "/" + encodeURIComponent(item.id)); } catch (err) {
        if (err.status !== 404) { back(); fail(err, "Couldn't delete " + label + "."); return; }
      }
      if (S.pid === pid) reload().catch(() => {});
    }
  });
}

async function cleanTake(t, preset) {
  const want = preset || t.preset || (t.kind === "beatbox" || t.kind === "object" ? "percussive" : "singing_clean");
  try {
    S.cleaning.set(t.id, want);
    render();
    await api("POST", base() + "/takes/" + encodeURIComponent(t.id) + "/clean", { preset: want });
    S.asked.add(t.id);
    await reload();
  } catch (err) {
    S.cleaning.delete(t.id);
    render();
    fail(err);
  }
}

/* ------------------------------------------------------------ the page, piece by piece */

const keyName = (root, scale) => (/major|lydian/.test(scale || "major") ? FLATS : SHARPS)[mod(Math.round(num(root)), 12)] + " " + words(scale || "major");

function keyGuess() {
  const p = S.project, i = readyIdea();
  if (!p || p.key_source === "user") return false;
  const an = analysisOf((i && i.source_takes.map(takeOf).find(Boolean)) || openTake());
  return !!an && num(an.key_conf, 1) < 0.05;
}

function renderTop() {
  const p = S.project, guess = keyGuess();
  if (!changed("top", [S.pid, S.view, S.click, guess, S.songs.length, p && [p.title, p.bpm, p.key_root, p.key_scale, p.key_source]])) return;
  const name = p ? p.title || "Untitled" : S.pid ? "Opening..." : "Sounds Studio";
  mount($("titleBtn"), h("span", { id: "titleText" }, name), icon("down"));
  document.title = p ? name + " | Sounds Studio" : "Sounds Studio";
  $("facts").classList.toggle("away", !p || S.view !== "studio");
  setText($("labBtn"), S.view === "lab" ? "Back to the song" : "Voice Lab");
  setText($("clickBtn"), S.click ? "Click on" : "Click off");
  $("clickBtn").setAttribute("aria-pressed", String(S.click));
  $("optClick").checked = S.click;
  if (!p) return;
  const none = p.key_source === "default";
  setText($("keyBtn"), none ? "Key?" : keyName(p.key_root, p.key_scale) + (guess ? "?" : ""));
  $("keyBtn").title = none ? "No key yet. Tap to set it." : guess ? "A gentle guess. Tap to correct it." : "Tap to change the key";
  setText($("bpmBtn"), num(p.bpm) > 0 ? short(p.bpm) + " bpm" : "Tempo?");
  $("bpmBtn").title = "Tap to change the tempo";
}

function renderBanner() {
  const box = $("banner"), left = S.unsaved.filter((u) => !u.hide);
  if (!changed("banner", [S.online, left.map((u) => [u.id, u.busy, u.failed])])) return;
  box.hidden = S.online && !left.length;
  mount(box,
    !S.online && h("div", { role: "status" }, "Can't reach the studio. Trying again."),
    left.map((u) => h("div", { role: "status" },
      h("span", { class: "grow" }, u.failed ? "Your take is safe in this browser. Try again." : "A take from earlier didn't get saved.", " ", h("span", { class: "dim" }, u.name + ", " + mmss(u.frames / u.rate))),
      h("button", { class: "btn", disabled: !!u.busy, onclick: () => saveKept(u) }, u.busy ? "Saving..." : u.failed ? "Try again" : "Save the take from earlier"),
      h("button", { class: "btn quiet", disabled: !!u.busy, onclick: () => dropKept(u) }, "Discard"))));
}

function renderTakes() {
  const box = $("takes"), all = takes(), idea = readyIdea();
  if (!changed("takes", [S.pid, S.take, S.idea, all.map((t) => [t.id, t.name, t.kind, t.status, t.error, t.dur_s, t.cleaned.length, audible(t), inIdea(t, idea)])])) return;
  box.hidden = !all.length;
  mount(box, all.map((t) => {
    const on = t.id === S.take, loud = audible(t), out = idea && !inIdea(t, idea), name = t.name || t.id;
    const hearing = () => { S.hear.set(t.id, !loud); refresh(); };
    return h("div", { class: "take" + (on ? " on" : "") },
      h("button", { class: "take-main", "data-k": "take-" + t.id, "aria-pressed": on, onclick: () => showTake(t.id) },
        h("span", { class: "tname" }, name), h("span", { class: "pill" }, t.kind), h("span", { class: "num small dim" }, mmss(t.dur_s)),
        t.status === "working" && h("span", { class: "state pulse" }, t.cleaned.length ? "Working" : "Cleaning"),
        t.status === "failed" && h("span", { class: "state warn", title: t.error }, t.error === "interrupted" ? "Interrupted" : "Failed")),
      t.status === "failed" && h("button", { class: "mini", onclick: () => cleanTake(t) }, "Try again"),
      out && h("button", { class: "mini", "data-k": "hear-" + t.id, "aria-pressed": loud, title: loud ? "Playing on top. Tap to silence it." : "Silent here. Tap to play it on top.", onclick: hearing }, icon(loud ? "ear" : "hush"), "Not in this idea yet"),
      !idea && all.length > 1 && h("button", { class: "icon", "data-k": "hear-" + t.id, "aria-pressed": loud, "aria-label": (loud ? "Silence " : "Play ") + name, onclick: hearing }, icon(loud ? "ear" : "hush")),
      h("button", { class: "icon", "data-k": "drop-" + t.id, "aria-label": "Delete " + name, title: "Delete", onclick: () => dropLater("takes", t, name) }, icon("x")));
  }));
}

function renderAbout() {
  const t = openTake();
  if (!changed("about", t && [t.id, t.name, t.lufs, t.clipped])) return;
  mount($("about"), t && [
    h("div", { class: "aname" }, t.name || t.id),
    loudEnough(t.lufs) && h("div", { class: "num dim" }, short(t.lufs) + " LUFS"),
    num(t.clipped) > 0 && h("div", { class: "warn", title: "Clipped samples in the original" }, "Clipped a little")]);
}

function renderHello() {
  const box = $("hello"), blank = !S.project && !S.pid, empty = S.booted && !rec.phase && (blank || (S.project && !takes().length && !readyIdea()));
  if (!changed("hello", [empty, blank])) return;
  box.hidden = !empty;
  mount(box, empty && [
    h("div", null, "Sing, hum or tap something."),
    h("p", null, blank ? "Press Record and a new song starts by itself." : "Press Record, or drop a WAV here."),
    blank && h("button", { class: "btn", onclick: () => newSong("") }, "Start a song")]);
}

function phrases() {
  const t = openTake(), an = analysisOf(t);
  if (!an) return [];
  return list(an.phrases).map((x, i) => ({ n: i + 1, a: Math.max(0, takeBase(t) + num(x.start_s)), b: takeBase(t) + num(x.end_s) })).filter((x) => x.b > x.a);
}

function renderPhrases() {
  const all = phrases(), end = songEnd();
  if (!changed("phrases", [all, end, Math.round(hero.w / 24)])) return;
  mount($("phrases"), all.map((x) => h("button", {
    class: "phrase", "data-k": "phrase-" + x.n, "aria-label": "Phrase " + x.n + ", at " + mmss(x.a),
    style: { left: pct(x.a / end), width: "calc(" + pct((x.b - x.a) / end) + " - 3px)" }, onclick: () => seek(x.a)
  }, ((x.b - x.a) / end) * hero.w > 58 ? "phrase " + x.n : String(x.n))));
}

function visit(n) {
  S.litNote = n.id;
  if (S.project.notes.filter((x) => num(x.created_ms) > num(n.created_ms)).length > 4) S.allNotes = true;
  seek(num(n.at_s));
  render();
  const row = document.querySelector('[data-note="' + CSS.escape(n.id) + '"]');
  if (row) row.scrollIntoView({ block: "nearest" });
  setTimeout(() => { if (S.litNote === n.id) { S.litNote = ""; render(); } }, 2400);
}

function renderRuler() {
  const end = songEnd(), any = studio.has(), pins = S.project ? S.project.notes.filter((n) => num(n.at_s) <= end) : [];
  if (!changed("ruler", [end, any, S.idea, Math.round(hero.w / 24), pins.map((n) => [n.id, n.at_s, n.status, n.idea_id])])) return;
  const step = [1, 2, 5, 10, 15, 30, 60, 120, 300].find((s) => (s / end) * hero.w >= 64) || 600, marks = [];
  if (any && hero.w) for (let t = 0; t < end - step * 0.25; t += step) marks.push(h("span", { class: "tickl" + (t ? "" : " first"), style: { left: pct(t / end) } }, mmss(t)));
  mount($("ruler"), marks, pins.map((n) => h("button", {
    class: "pin " + n.status + (n.idea_id && n.idea_id !== S.idea ? " far" : ""), "data-k": "pin-" + n.id, style: { left: pct(num(n.at_s) / end) },
    title: mmss(n.at_s) + "  " + n.text, "aria-label": "Note at " + mmss(n.at_s) + ": " + n.text, onclick: () => visit(n)
  })));
}

function renderLanes() {
  const idea = readyIdea(), box = $("lanes");
  const spoken = hasCadence(openTake());
  if (changed("lanes", [S.pid, idea && [idea.id, idea.tracks.map((t) => [t.id, t.label, t.role])], [...S.muted], [...S.solo], S.voiceOnly, S.track, S.lanesOpen, NARROW.matches, spoken, S.cadence])) {
    const off = idea ? silent(idea) : new Set(), open = S.lanesOpen || !NARROW.matches;
    box.hidden = !idea || !idea.tracks.length;
    mount(box, !box.hidden && [
      h("div", { class: "lanehead" },
        h("button", { class: "btn quiet only-narrow", "data-k": "fold", "aria-expanded": open, onclick: () => { S.lanesOpen = !S.lanesOpen; render(); } }, open ? "Hide stems" : "Stems (" + idea.tracks.length + ")"),
        spoken && cadenceButton("btn quiet"),
        h("button", { class: "btn quiet", "data-k": "voice", "aria-pressed": S.voiceOnly, title: "Voice only or full mix (V)", onclick: flipVoice }, "Voice only")),
      open && h("div", { class: "lanebox" }, idea.tracks.map((t) => h("div", { class: "lane" + (off.has(t.id) ? " off" : "") + (S.track === t.id ? " sel" : "") },
        h("div", { class: "lane-l" },
          h("button", { class: "lane-name", "data-k": "track-" + t.id, "aria-pressed": S.track === t.id, title: "Point your next note at " + t.label, onclick: () => pickTrack(t.id) }, t.label || t.id),
          h("button", { class: "ms", "data-k": "mute-" + t.id, "aria-pressed": S.muted.has(t.id), "aria-label": "Mute " + t.label, title: "Mute", onclick: () => setMember(S.muted, t.id) }, "M"),
          h("button", { class: "ms", "data-k": "solo-" + t.id, "aria-pressed": S.solo.has(t.id), "aria-label": "Solo " + t.label, title: "Solo", onclick: () => setMember(S.solo, t.id) }, "S")),
        h("canvas", { "data-track": t.id, onclick: (e) => {
          const r = e.currentTarget.getBoundingClientRect();
          S.track = t.id;
          seek(((e.clientX - r.left) / r.width) * songEnd());
          render();
        } }))), h("div", { class: "lanehd" }, h("i", { id: "laneHead" })))]);
  }
  if (!idea || box.hidden) return;
  const end = songEnd(), stamp = ideaStamp(idea);
  for (const cv of box.querySelectorAll("canvas")) {
    const t = idea.tracks.find((x) => x.id === cv.dataset.track), w = cv.clientWidth, hi = cv.clientHeight;
    if (!t || !w) continue;
    const pk = doc(media(t.peaks), stamp), nd = doc(media(t.notes), stamp) || {}, notes = list(nd.notes), hits = t.role === "drums" ? list(nd.hits) : [];
    const d = clamp(window.devicePixelRatio || 1, 1, 3), key = [w, hi, d, end, docTick, idea.id, stamp, t.peaks, t.notes].join();
    if (cv.dataset.drawn === key) continue;
    cv.dataset.drawn = key;
    cv.width = Math.round(w * d);
    cv.height = Math.round(hi * d);
    const g = cv.getContext("2d");
    g.setTransform(d, 0, 0, d, 0, 0);
    g.fillStyle = INK.stem;
    const peak = list(pk && pk.peak);
    if (peak.length) {
      g.globalAlpha = hits.length ? 0.34 : 0.8;
      bars(g, peak, 0, ((num(pk.dur_s) || num(idea.dur_s)) / end) * w, hi / 2, hi * 0.42, 3, 1.5, Math.max(0.05, peak.reduce((a, b) => Math.max(a, b), 0)));
    }
    if (hits.length) { drawDrumHits(g, w, hi, end, hits); continue; }
    if (!notes.length) continue;
    const lo = notes.reduce((a, n) => Math.min(a, num(n.midi)), 200), up = notes.reduce((a, n) => Math.max(a, num(n.midi)), 0);
    g.fillStyle = INK.text;
    g.globalAlpha = 0.34;
    for (const n of notes) g.fillRect((num(n.at_s) / end) * w, hi - 4 - ((num(n.midi) - lo) / Math.max(1, up - lo)) * (hi - 8), Math.max(1.5, (num(n.dur_s) / end) * w - 0.5), 1);
  }
}

// The drummer, one row per piece: kick at the bottom, then snare, tom, hat and cymbal on top.
function drawDrumHits(g, w, hi, end, hits) {
  const rowY = (lane) => hi - 3.5 - (lane / 4) * (hi - 7);
  g.globalAlpha = 0.18;
  g.fillStyle = INK.line;
  for (let lane = 0; lane < 5; lane++) g.fillRect(0, Math.round(rowY(lane)), w, 0.5);
  for (const x of hits) {
    const lane = clamp(Math.round(num(x.lane)), 0, 4), vel = clamp(num(x.vel, 0.7), 0, 1), at = Math.round((num(x.at_s) / end) * w * 2) / 2;
    if (at < 0 || at > w) continue;
    const tall = 1.5 + vel * (hi / 7), y = rowY(lane);
    g.fillStyle = lane <= 2 ? INK.voice : INK.text;
    g.globalAlpha = (lane <= 2 ? 0.4 : 0.3) + vel * 0.55;
    g.fillRect(at - 0.6, y - tall / 2, 1.2, tall);
  }
  g.globalAlpha = 1;
}

/* the words he said */

const hasCadence = (t) => { const pr = prosodyOf(t); return !!pr && pr.syllables.length > 0; };

function flipCadence() {
  if (!hasCadence(openTake())) return;
  S.cadence = !S.cadence;
  mem.set("cadence", S.cadence ? "1" : "0");
  render();
}

const cadenceButton = (cls) => h("button", { class: cls, "data-k": "cadence", "aria-pressed": S.cadence, title: "Cadence marks on or off (C)", onclick: flipCadence }, "Cadence");

const wordLit = { take: "", i: -1, el: null };

function renderWords() {
  const t = openTake(), pr = prosodyOf(t), box = $("wordRow"), idea = readyIdea();
  const lanesShown = !!idea && idea.tracks.length > 0, spoken = !!pr && pr.syllables.length > 0, ready = !!t && t.status === "ready";
  const ask = ready && !!pr && !pr.words.length && t.kind === "vocal";
  const show = ready && !!pr && (pr.words.length > 0 || ask || (spoken && !lanesShown));
  if (!changed("words", [S.pid, t && t.id, show, pr && pr.stamp, pr && pr.words.map((x) => x.word + x.punct).join(" "), ask, spoken && !lanesShown, S.cadence])) return;
  box.hidden = !show;
  wordLit.take = t ? t.id : "";
  wordLit.i = -1;
  wordLit.el = null;
  if (!show) { mount(box); return; }
  const strip = pr.words.length ? h("div", { class: "words", id: "wordStrip", role: "group", "aria-label": "What you said. Tap a word to go there." },
    pr.words.map((x, i) => h("button", { class: "word", "data-k": "w-" + i, "data-i": i, title: mmss(takeBase(t) + x.start_s), onclick: () => seek(takeBase(t) + x.start_s) }, x.word + x.punct))) : h("div", { class: "grow" });
  mount(box, strip,
    pr.words.length > 0 && h("button", { class: "mini", "data-k": "editwords", popovertarget: "popWords", title: "Fix the words" }, "Edit"),
    ask && h("button", { class: "mini", "data-k": "addwords", popovertarget: "popWords", title: "Type what you said" }, "Add words"),
    spoken && !lanesShown && cadenceButton("mini"));
  wordLit.el = $("wordStrip");
}

// Lights the word under the playhead in the strip. Only touches the DOM when the word changes.
function markWord(pos) {
  const strip = wordLit.el;
  if (!strip || !strip.isConnected) return;
  const t = openTake(), pr = prosodyOf(t);
  if (!t || t.id !== wordLit.take || !pr) return;
  const i = wordAt(pr, pos - takeBase(t), wordLit.i);
  if (i === wordLit.i) return;
  const kids = strip.children;
  if (wordLit.i >= 0 && kids[wordLit.i]) kids[wordLit.i].classList.remove("now");
  wordLit.i = i;
  const now = i >= 0 ? kids[i] : null;
  if (!now) return;
  now.classList.add("now");
  if (now.offsetTop < strip.scrollTop || now.offsetTop + now.offsetHeight > strip.scrollTop + strip.clientHeight) strip.scrollTop = Math.max(0, now.offsetTop - 2);
}

let wordsTake = "";

function fillWordsPop() {
  const t = openTake(), pr = prosodyOf(t);
  wordsTake = t ? t.id : "";
  $("wordsText").value = (pr && pr.transcript) || (t && t.transcript) || "";
  setText($("wordsWhy"), pr && pr.words.length ? "Fix any word the studio misheard. The timing stays with your voice." : "Type what you said and the words will line up with your voice.");
  $("wordsGo").disabled = !t;
  setText($("wordsGo"), "Align words");
}

async function alignWords() {
  const t = takeOf(wordsTake), text = $("wordsText").value.trim(), go = $("wordsGo");
  if (!t || !text || go.disabled) { if (!text) $("wordsText").focus(); return; }
  go.disabled = true;
  setText(go, "Aligning...");
  try {
    await api("POST", base() + "/takes/" + encodeURIComponent(t.id) + "/words", { text });
    if (t.prosody) { const e = docs.get(media(t.prosody)); if (e) e.stamp = null; }
    closePops();
    flash("Words lined up with your voice.");
    await reload();
  } catch (err) {
    if (err.status === 404 || err.status === 405) toast("This studio can't take words yet. Restart it to get the new version.");
    else fail(err, "The words weren't saved.");
  } finally {
    go.disabled = false;
    setText(go, "Align words");
  }
}

/* ideas */

function sketchPlan() {
  const ok = takes().filter((t) => t.status === "ready"), open = openTake();
  const sung = ok.filter((t) => t.kind === "vocal" || t.kind === "hum"), hit = ok.filter((t) => t.kind === "beatbox");
  const pick = (from) => (from.includes(open) ? open : from[from.length - 1]) || null;
  return { melody: (pick(sung) || {}).id || "", beat: (pick(hit) || {}).id || "" };
}

function moodProblem(id, plan) {
  if (!plan.melody && !plan.beat) return "Needs a finished take";
  if (id.startsWith("speech_") && !plan.melody) return "Needs a spoken or sung take";
  if (id === "beats_only" && !plan.beat) return "Needs a beatbox take";
  if (id === "melody_double" && !plan.melody) return "Needs a sung or hummed take";
  return "";
}

const moodButton = (m, why, pressed, onclick) => h("button", { class: "mood", "data-k": "mood-" + m.id, "aria-pressed": pressed, disabled: !!why, onclick }, m.label, h("small", null, why || m.blurb));

// How tightly the band follows the spoken rhythm, 0 (grid) to 100 (exact).
const followFor = (mood) => ({ speech_drums: 100, speech_chords: 100, speech_pocket: 80, speech_synth: 80, speech_horns: 85 })[mood] || 85;
const followText = (v) => (v >= 100 ? "100% (exact)" : v <= 0 ? "0% (grid)" : v + "%");

async function sketch(mood, melody, beat, seed, kit = "", follow = followFor(mood) / 100) {
  try {
    flash("Sketching...");
    const body = { mood, melody_take: melody, beat_take: beat, seed };
    body.drum_kit = kit || ""; body.follow = Number(clamp(num(follow, 0.85), 0, 1).toFixed(2));
    const got = await api("POST", base() + "/sketch", body);
    if (got && got.idea) S.wanted.add(got.idea.id);
    await reload();
  } catch (err) {
    if (err.status === 409) flash("That take is still being cleaned. Try again in a moment.");
    else fail(err);
  }
}

function ideaCard(i, waiting) {
  const from = i.parent ? ideaOf(i.parent) : null, on = i.id === S.idea;
  return h("button", {
    class: "idea" + (on ? " on" : ""), "data-k": "idea-" + i.id, "aria-pressed": on, "aria-label": "Idea " + i.letter + ", " + i.name + (i.kept ? ", kept" : ""),
    onclick: () => flip(i.id),
    onpointerenter: (e) => { if (e.pointerType === "mouse") { S.peek = i.id; renderCaption(); } },
    onpointerleave: (e) => { if (e.pointerType === "mouse") { S.peek = ""; renderCaption(); } }
  }, h("span", { class: "letter" + (waiting === i.id || i.status === "working" ? " pulse" : "") }, i.letter),
  h("span", { class: "iname" }, i.name),
  from && h("span", { class: "from" }, "from " + from.letter),
  i.kept && icon("star"),
  i.status === "working" && h("span", { class: "state pulse" }, "Working"),
  i.status === "failed" && h("span", { class: "state warn" }, "Failed"),
  h("span", { class: "by " + (i.author === "agent" ? "agent" : "sketch"), title: i.author === "agent" ? "From the agent" : "Quick sketch" }));
}

function renderIdeas() {
  const all = ideas(), row = $("ideaRow"), box = $("moodBox"), plan = sketchPlan(), waiting = P.playing && readyIdea() && S.heard !== S.idea ? S.idea : "";
  if (changed("ideas", [S.pid, S.idea, waiting, all.map((i) => [i.id, i.letter, i.name, i.status, i.kept, i.author, i.parent])])) {
    row.hidden = !all.length;
    mount(row, all.map((i) => ideaCard(i, waiting)), h("button", { class: "btn quiet", popovertarget: "popSketch", "data-k": "sketch", style: { "min-height": "48px" }, onclick: (e) => { setAnchor(e.currentTarget); } }, icon("plus"), "New sketch"));
  }
  const empty = !all.length && takes().length > 0;
  if (changed("moods", [empty, plan, S.catalog.moods, S.catalogState])) {
    box.hidden = !empty;
    mount(box, empty && (S.catalog.moods.length
      ? [h("p", null, "Pick a mood, or tell the agent what you hear."),
        h("div", { class: "moods" }, S.catalog.moods.map((m) => moodButton(m, moodProblem(m.id, plan), false, () => sketch(m.id, m.id === "beats_only" ? "" : plan.melody, plan.beat, 1, "", followFor(m.id) / 100))))]
      : h("p", { class: "dim small" }, catalogNote())));
  }
  renderCaption();
}

function renderCaption() {
  const i = ideaOf(S.peek) || ideaOf(S.hold) || ideaOf(S.idea), box = $("caption");
  if (!changed("caption", i && [i.id, i.letter, i.name, i.summary, i.status, i.error, i.kept, i.author, i.lufs, i.dur_s])) return;
  box.hidden = !i;
  if (!i) { mount(box); return; }
  const facts = [i.author === "agent" ? "From the agent" : "Quick sketch", isReady(i) && mmss(i.dur_s), isReady(i) && loudEnough(i.lufs) && short(i.lufs) + " LUFS"].filter(Boolean).join(", ");
  mount(box,
    h("p", { title: i.status === "failed" ? sentence(i.error) : i.summary || "" }, i.status === "failed" ? h("span", { class: "warn" }, "This one didn't work out. " + sentence(i.error)) : i.status === "working" ? "Working on it." : h("b", null, i.summary || i.name), " ", h("span", { class: "small" }, facts)),
    h("div", { class: "row", style: { gap: "0" } },
      isReady(i) && h("button", { class: "btn quiet", "data-k": "keep", "aria-pressed": !!i.kept, title: "Keep this idea (K)", onclick: () => keep(i.id) }, icon("star"), i.kept ? "Kept" : "Keep"),
      h("button", { class: "btn quiet", "data-k": "dropidea", onclick: () => dropLater("ideas", i, "idea " + i.letter) }, "Delete")));
}

/* notes to the agent */

function renderNotes() {
  const all = S.project ? [...S.project.notes].sort((a, b) => num(b.created_ms) - num(a.created_ms)) : [], shown = S.allNotes ? all : all.slice(0, 5);
  if (!changed("notes", [S.pid, shown, all.length, S.litNote, ideas().map((i) => [i.id, i.letter, i.status])])) return;
  mount($("notes"), shown.map((n) => {
    const idea = ideaOf(n.idea_id), made = ideaOf(n.reply_idea), track = idea && idea.tracks.find((t) => t.id === n.track_id), take = takeOf(n.take_id);
    const span = num(n.end_s) > num(n.at_s) + 0.05 ? " to " + mmss(n.end_s) : "";
    const said = { open: "Waiting for the agent.", working: "Working on it.", declined: "Declined.", done: made ? "Done, made" : "Done." }[n.status] || sentence(n.status);
    return h("div", { class: "note" + (S.litNote === n.id ? " lit" : ""), "data-note": n.id },
      h("q", null, n.text),
      h("button", { class: "link num small", "data-k": "at-" + n.id, title: "Go to this moment", onclick: () => visit(n) }, mmss(n.at_s) + span),
      idea && h("button", { class: "link", "data-k": "on-" + n.id, onclick: () => flip(idea.id) }, "idea " + idea.letter),
      (track || take) && h("span", { class: "dim" }, track ? track.label : take.name),
      h("span", { class: n.status === "done" ? "good" : n.status === "working" ? "dim pulse" : "dim" }, said),
      n.status === "done" && made && h("button", { class: "link made", "data-k": "made-" + n.id, onclick: () => flip(made.id) }, made.letter + " " + made.name),
      n.reply && h("div", { class: "reply" }, n.reply));
  }), all.length > 5 && h("div", null, h("button", { class: "btn quiet", "data-k": "allnotes", onclick: () => { S.allNotes = !S.allNotes; render(); } }, S.allNotes ? "Show fewer" : "Show all " + all.length + " notes")));
}

function currentPin() {
  const lp = loopOf(studio), at = lp ? lp.a : clamp(P.scene === studio ? heardPos() : studio.pos, 0, songEnd());
  return { at, end: lp ? lp.b : at };
}

const pinText = (pin) => "at " + mmss(pin.at) + (pin.end > pin.at + 0.05 ? " to " + mmss(pin.end) : "");

function repin() {
  if (S.pin) S.pin = currentPin();
  renderTell();
}

function renderTell() {
  const idea = readyIdea(), track = idea && idea.tracks.find((t) => t.id === S.track), take = idea ? null : openTake(), off = idea ? silent(idea).size : 0;
  const box = $("tellText");
  box.disabled = !S.project;
  $("tellSend").disabled = !S.project;
  if (!changed("tell", [S.pin, idea && idea.id, idea && idea.letter, track && track.id, track && track.label, take && take.id, take && take.name, off, !!S.project])) return;
  mount($("pins"), S.project && [
    h("button", { class: "mini num", id: "pinTime", "data-k": "pintime", title: "Pin to the playhead again", onclick: () => { if (S.pin) S.pin = currentPin(); renderTell(); } }, pinText(S.pin || currentPin())),
    idea && h("span", null, "idea " + idea.letter),
    take && h("span", null, take.name),
    track && h("button", { class: "mini", "data-k": "untrack", "aria-label": "Don't point at " + track.label, onclick: () => pickTrack(track.id) }, track.label, icon("x")),
    off > 0 && h("span", null, plural(off, "stem") + " silent")]);
}

async function sendNote() {
  const box = $("tellText"), text = box.value.trim();
  if (!text || !S.project || box.readOnly) return;
  const pin = S.pin || currentPin(), idea = readyIdea(), take = openTake(), off = idea ? [...silent(idea)] : [];
  box.readOnly = true;
  try {
    const got = await api("POST", base() + "/notes", {
      text, idea_id: idea ? idea.id : "", track_id: idea ? S.track : "", take_id: take && !inIdea(take, idea) ? take.id : "",
      at_s: Number(pin.at.toFixed(3)), end_s: Number(pin.end.toFixed(3)), muted: off
    });
    box.value = "";
    S.pin = null;
    if (got && got.note) S.litNote = got.note.id;
    $("dock").classList.remove("telling");
    box.blur();
    await reload();
    setTimeout(() => { S.litNote = ""; render(); }, 2400);
  } catch (err) { fail(err, "Your note wasn't sent."); } finally { box.readOnly = false; render(); }
}

/* bottom bar */

function renderDock() {
  const sc = P.scene, on = (P.playing && !rec.phase) || P.starting, can = !!sc && sc.has() && !rec.phase;
  if (changed("play", [on, P.starting, can])) {
    const b = $("playBtn");
    b.replaceChildren(icon(on ? "pause" : "play"));
    b.setAttribute("aria-label", on ? "Pause" : "Play");
    b.classList.toggle("pulse", P.starting);
    b.disabled = !can;
  }
  const plan = overPlan(), busy = !!rec.phase;
  if (changed("rec", [rec.phase, S.kind, plan])) {
    const b = $("recBtn");
    b.dataset.phase = rec.phase;
    b.disabled = rec.phase === "saving" || rec.phase === "measure";
    b.setAttribute("aria-label", rec.phase === "live" ? "Stop recording" : busy ? "Cancel recording" : "Record");
    b.title = busy ? "Stop (R)" : "Record (R)";
    $("hero").classList.toggle("busy", busy && rec.phase !== "measure");
    $("recIdle").hidden = busy;
    $("recLive").hidden = !busy;
    $("recSide").classList.toggle("live", busy);
    setText($("recCap"), labelKind(S.kind));
    for (const id of ["alongBtn", "alongPop"]) {
      const a = $(id);
      a.hidden = !plan.can;
      setText(a, plan.on ? "Over " + plan.label : "On its own");
      a.title = plan.on ? "Records while " + plan.label + " plays. Tap to record on its own." : "Records without music. Tap to record over " + plan.label + ".";
    }
    for (const r of document.querySelectorAll("input[data-kind]")) r.checked = r.value === S.kind;
  }
  if (changed("looping", [!!(sc && sc.loop), !!(sc && sc.loopOn)])) $("labLoop").setAttribute("aria-pressed", String(!!(sc && sc.loop && sc.loopOn)));
}

const labelKind = (id) => (KINDS.find((k) => k[0] === id) || KINDS[0])[1];

let queued = false;
function queueRender() {
  if (queued) return;
  queued = true;
  setTimeout(() => { queued = false; render(); }, 0);
}

function render() {
  renderTop();
  renderBanner();
  if (S.view === "studio") {
    renderTakes();
    renderAbout();
    renderHello();
    renderPhrases();
    renderRuler();
    renderWords();
    renderSay();
    renderLanes();
    renderIdeas();
    renderNotes();
    renderTell();
  } else renderLab();
  renderDock();
  drawNow();
}


export { alignWords, cleanTake, currentPin, fillWordsPop, flash, flip, flipCadence, flipVoice, followFor, followText, keep, keyGuess, labelKind, markWord, matchTake, moodButton, moodProblem, phrases, pickTrack, pinText, progress, queueRender, refresh, render, renderBanner, renderDock, renderHello, renderTell, renderTop, repin, sendNote, settle, sketch, sketchPlan, toast };
