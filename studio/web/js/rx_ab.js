import { $, NATURAL, S, amp, base, blurbOf, cap, catalogNote, changed, clamp, h, icon, labelOf, list, media, mmss, mmssd, mount, num, openTake, sentence, setText, short, takeOf, takeStamp, takes, words } from "./state.js";
import { api, clipNow, explain, fail, loadClip, measureClip, peaksDoc, peaksOf, settled } from "./api.js";
import { A, FLIP, P, boost, bus, heardPos, pause, play, playShot, setBus, shot, sync, wake } from "./audio.js";
import { blindView, drawStrip, labView, markSliders } from "./timeline.js";
import { cleanTake, render, toast } from "./views.js";
import { go, reload } from "./app.js";

/* ------------------------------------------------------------ voice lab */

const REMOVED = [["clicks", "Clicks", "No clicks were removed here."], ["ess", "Harsh S sounds", "No S sounds were turned down here."], ["breaths", "Breaths", "The breaths were left alone here."]];
const signed = (x) => (x > 0 ? "+" : "") + short(x);

const lab = {
  pos: 0, loop: null, loopOn: false, draft: null,
  take: "", version: "", heard: "", removed: null, lastMod: "", waiting: "", mod: "tune_natural", set: null, exact: false, instOpen: false, patchName: "",
  has: () => !!labTake(),
  end: () => { const t = labTake(); return t ? Math.max(0.5, num(t.dur_s)) : 1; },
  keep: () => versions().map((v) => v.url),
  async ready() {
    const v = labNow(), job = v && loadClip(v.url, v.stamp);
    loadLab();
    return !!(await job);
  },
  channels() {
    const out = [];
    for (const v of versions()) {
      const e = clipNow(v.url);
      if (e) out.push({ key: e.key, buffer: e.buffer, base: 0, to: bus("lab:" + v.id, v.boost ? boost() : A.out) });
    }
    return out;
  },
  mix(dur = FLIP, at = 0) {
    if (!A.ctx) return;
    const now = heardVersion(), gains = labGains();
    for (const v of versions()) setBus("lab:" + v.id, now && v.id === now.id ? gains.get(v.id) || 1 : 0, dur, at);
  }
};

const labTake = () => takeOf(lab.take) || openTake() || takes()[takes().length - 1] || null;

// Everything this take can sound like, all lined up on the same clock.
function versions() {
  const t = labTake();
  if (!t) return [];
  const dir = "takes/" + t.id + "/", stamp = takeStamp(t), out = [{ id: "raw", preset: "raw", label: labelOf("clean_presets", "raw"), url: media(t.raw), stamp: "raw" }];
  for (const p of t.cleaned) if (p !== "raw") out.push({ id: "clean:" + p, preset: p, label: labelOf("clean_presets", p), url: media(dir + "clean/" + p + ".wav"), stamp });
  for (const m of t.mods) if (m.status === "ready" && m.file) out.push({ id: "mod:" + m.id, preset: "", label: modLabel(m), url: media(m.file), stamp: m.id });
  const r = lab.removed;
  if (r && r.take === t.id) out.push({ id: "removed:" + r.preset + ":" + r.kind, preset: r.preset, label: (REMOVED.find((x) => x[0] === r.kind) || ["", ""])[1] + ", +12 dB", url: media(dir + "removed/" + r.preset + "/" + r.kind + ".wav"), stamp, boost: true });
  return out;
}

function labNow() {
  const all = versions(), t = labTake();
  return all.find((v) => v.id === lab.version) || all.find((v) => v.id === "clean:" + (t && t.preset)) || all[0] || null;
}

function heardVersion() {
  const want = labNow();
  if (want && !clipNow(want.url)) return versions().find((v) => v.id === lab.heard && clipNow(v.url)) || want;
  lab.heard = want ? want.id : "";
  return want;
}

// Matches loudness at the highest level every version can reach without clipping.
function labGains() {
  const all = versions().filter((v) => !v.boost && clipNow(v.url)).map((v) => [v.id, measureClip(clipNow(v.url))]);
  let goal = -16;
  for (const [, e] of all) if (e.lufs > -60) goal = Math.min(goal, e.lufs - 1 - e.peakDb);
  return new Map(all.map(([id, e]) => [id, e.lufs > -60 ? amp(goal - e.lufs) : 1]));
}

function loadLab() {
  const t = labTake(), now = labNow();
  if (!t) return;
  for (const v of versions()) if (v.id === now.id || v.id === "raw" || v.id === "clean:" + t.preset || num(t.dur_s) <= 120) loadClip(v.url, v.stamp);
}

function refreshLab() {
  loadLab();
  sync();
  render();
}

function pickVersion(id) {
  lab.version = id;
  if (id.startsWith("mod:")) lab.lastMod = id;
  refreshLab();
}

function pickLabTake(id) {
  if (P.playing || P.starting) pause();
  Object.assign(lab, { take: id, version: "", heard: "", removed: null, lastMod: "", pos: 0, loop: null, loopOn: false });
  S.take = id;
  refreshLab();
  markSliders();
}

async function hearRemoved(t, preset, kind, none) {
  const id = "removed:" + preset + ":" + kind;
  if (lab.version === id) { pickVersion("clean:" + preset); return; }
  const woke = wake(), e = await loadClip(media("takes/" + t.id + "/removed/" + preset + "/" + kind + ".wav"), takeStamp(t));
  await woke;
  if (S.view !== "lab" || !labTake() || labTake().id !== t.id) return;
  if (!e || measureClip(e).peakDb < -80) { toast(none); return; }
  lab.removed = { take: t.id, preset, kind };
  pickVersion(id);
  if (!P.playing) play();
}

function drawLab() {
  const t = labTake(), v = t ? heardVersion() : null, e = v ? clipNow(v.url) : null;
  if (e) {
    const gains = labGains();
    let top = 0.05;
    for (const x of versions()) if (!x.boost && clipNow(x.url)) top = Math.max(top, amp(clipNow(x.url).peakDb) * gains.get(x.id));
    drawStrip(labView, lab, peaksOf(e), e.buffer.duration, top / (v.boost ? 3.98 : gains.get(v.id) || 1));
  } else {
    const pk = peaksDoc(t), peak = list(pk && pk.peak);
    drawStrip(labView, lab, peak.length ? peak : null, num(pk && pk.dur_s) || lab.end(), Math.max(0.05, peak.reduce((a, b) => Math.max(a, b), 0)));
  }
  setText($("labClock"), t ? mmssd(P.scene === lab ? heardPos() : lab.pos) + " / " + mmss(lab.end()) : "0:00.0");
}

/* effects */

function natural(id) {
  const c = list(S.catalog.mod_presets).find((x) => x.id === id) || {}, n = NATURAL[id] || NATURAL.whisper, strength = num(c.strength, n.strength);
  return { by: n.by, amount: n.by === "strength" ? strength : n.amount, strength, semitones: num(c.semitones, n.semitones), formant: num(c.formant_semitones, n.formant) };
}

function modLabel(m) {
  const n = NATURAL[m.preset], shift = num(m.semitones) || num(m.formant_semitones);
  return labelOf("mod_presets", m.preset) + " " + (n && n.by === "shift" && shift ? (num(m.semitones) ? signed(num(m.semitones)) : "formant " + signed(num(m.formant_semitones))) : Math.round(num(m.strength) * 100) + "%");
}

function pickMod(id) {
  lab.mod = id;
  lab.set = { ...natural(id) };
  render();
}

function setAmount(a) {
  const n = natural(lab.mod), s = lab.set, half = (x, most) => clamp(Math.round(x * 2) / 2, -most, most);
  s.amount = a;
  if (n.by === "strength") s.strength = a;
  else { s.semitones = half((n.semitones * a) / n.amount, 12); s.formant = half((n.formant * a) / n.amount, 6); }
  paintFx();
}

function paintFx() {
  const s = lab.set, shift = natural(lab.mod).by === "shift";
  setText($("fxAmountText"), Math.round(s.amount * 100) + "%" + (shift ? ", " + signed(s.semitones) + " semitones" : ""));
  $("fxAmount").value = Math.round(s.amount * 100);
  $("fxSemi").value = s.semitones;
  $("fxForm").value = s.formant;
  setText($("fxSemiText"), signed(s.semitones));
  setText($("fxFormText"), signed(s.formant));
}

async function renderMod(t) {
  const s = lab.set, had = new Set(t.mods.map((m) => m.id));
  try {
    const got = await api("POST", base() + "/takes/" + encodeURIComponent(t.id) + "/mod", { preset: lab.mod, strength: Number(s.strength.toFixed(3)), semitones: s.semitones, formant_semitones: s.formant });
    const made = list(got && got.take && got.take.mods).find((m) => !had.has(m.id));
    lab.waiting = made ? made.id : "";
    await reload();
  } catch (err) { fail(err, "The effect didn't start."); }
}

async function makePatch(t) {
  try {
    await api("POST", base() + "/takes/" + encodeURIComponent(t.id) + "/match", { name: lab.patchName.trim() || t.name || "Found sound" });
    lab.patchName = "";
    await reload();
  } catch (err) { fail(err, "The instrument didn't start."); }
}

function openLight(title, url) {
  setText($("lightTitle"), title);
  $("lightPic").classList.remove("full");
  $("lightImg").alt = title;
  $("lightImg").src = url;
  $("light").showModal();
}

/* the lab, piece by piece */

function renderLab() {
  if (changed("labtabs", S.tab)) {
    mount($("labTabs"), [["takes", "Your takes"], ["blind", "Blind test"]].map(([id, label]) => h("label", null, h("input", { type: "radio", name: "labtab", value: id, checked: S.tab === id, "data-k": "tab-" + id, onchange: () => go(S.pid, "lab", id) }), h("span", null, label))));
    $("labTakes").hidden = S.tab !== "takes";
    $("labBlind").hidden = S.tab !== "blind";
  }
  if (S.tab === "blind") { renderBlind(); return; }
  const t = labTake(), all = takes(), now = labNow();
  if (changed("labtakes", [S.pid, all.map((x) => [x.id, x.name, x.kind, x.status, x.dur_s]), t && t.id])) {
    $("labStage").parentElement.hidden = !t;
    mount($("labTakeRow"), !all.length && h("p", { class: "dim" }, "Record something first, then try it here in other voices."), all.map((x) => h("div", { class: "take" + (t && x.id === t.id ? " on" : ""), style: { "padding-right": "8px" } },
      h("button", { class: "take-main", "data-k": "lt-" + x.id, "aria-pressed": !!t && x.id === t.id, onclick: () => pickLabTake(x.id) }, h("span", { class: "tname" }, x.name || x.id), h("span", { class: "pill" }, x.kind), h("span", { class: "num small dim" }, mmss(x.dur_s)), x.status === "working" && h("span", { class: "state pulse" }, "Working")))));
    for (const id of ["labClean", "labRemoved", "labFx"]) $(id).hidden = !t;
  }
  setText($("labNow"), t && now ? now.label + (clipNow(now.url) || !P.playing ? "" : ", loading") : "");
  if (t) { renderClean(t, now); renderRemoved(t, now); renderFx(t, now); }
  renderInst(t);
}

function renderClean(t, now) {
  const hot = now.id.startsWith("mod:") ? "" : now.preset, busy = t.status === "working" || S.cleaning.has(t.id) ? S.cleaning.get(t.id) || "" : "";
  if (!changed("clean", [S.pid, t.id, t.status, t.error, t.preset, t.cleaned, hot, busy, S.catalog.clean_presets, S.catalogState])) return;
  const pick = (id) => {
    if (id === "raw" || t.cleaned.includes(id)) pickVersion(id === "raw" ? "raw" : "clean:" + id);
    else if (!S.cleaning.has(t.id)) cleanTake(t, id);
  };
  mount($("labClean"),
    h("div", { class: "cardhead" }, h("h2", null, "Clean"), h("span", { class: "dim small" }, blurbOf("clean_presets", busy || hot || t.preset))),
    S.catalog.clean_presets.length
      ? h("div", { class: "chips" }, S.catalog.clean_presets.map((c) => h("button", {
        class: "btn", "data-k": "clean-" + c.id, "aria-pressed": hot === c.id, title: c.blurb, disabled: !!busy && busy !== c.id && c.id !== "raw" && !t.cleaned.includes(c.id), onclick: () => pick(c.id)
      }, c.label, busy === c.id && h("span", { class: "dim small pulse" }, "Cleaning..."))))
      : h("p", { class: "dim small" }, catalogNote()),
    t.status === "failed" && h("p", { class: "warn small" }, "That didn't work. " + sentence(t.error)),
    h("div", { class: "row small dim", style: { "min-height": "36px" } }, hot && hot === t.preset ? "This is the one the song uses." : hot && t.status !== "working" && h("button", { class: "btn", "data-k": "useit", onclick: () => cleanTake(t, hot) }, "Use " + labelOf("clean_presets", hot) + " in the song")));
}

function renderRemoved(t, now) {
  const preset = now.preset && now.preset !== "raw" ? now.preset : t.cleaned.includes(t.preset) && t.preset !== "raw" ? t.preset : "", box = $("labRemoved");
  box.hidden = !preset;
  if (!changed("removed", [S.pid, t.id, preset, now.boost && now.id])) return;
  mount(box, preset && [
    h("div", { class: "cardhead" }, h("h2", null, "Hear what was removed"), h("span", { class: "dim small" }, "By " + labelOf("clean_presets", preset) + ", played 12 dB louder than it was")),
    h("div", { class: "chips" }, REMOVED.map(([kind, label, none]) => h("button", { class: "btn", "data-k": "rem-" + kind, "aria-pressed": now.id === "removed:" + preset + ":" + kind, onclick: () => hearRemoved(t, preset, kind, none) }, label, h("span", { class: "num small dim" }, "+12 dB"))))]);
}

function renderFx(t, now) {
  if (!lab.set) lab.set = { ...natural(lab.mod) };
  const ready = t.mods.filter((m) => m.status === "ready"), last = ready.find((m) => "mod:" + m.id === lab.lastMod) || ready[ready.length - 1], onMod = now.id.startsWith("mod:");
  const clean = t.cleaned.includes(t.preset) && t.preset !== "raw" ? "clean:" + t.preset : "raw";
  if (!changed("fx", [S.pid, t.id, t.mods, lab.mod, now.id, last && last.id, clean, S.catalog.mod_presets, S.catalogState])) return;
  const slide = (id, label, lo, hi, step, input) => h("label", { class: "field" }, h("span", null, label, h("b", { class: "num", id: id + "Text", style: { "font-weight": "400" } })), h("input", { type: "range", id, min: lo, max: hi, step, "data-k": id, oninput: input }));
  mount($("labFx"),
    h("div", { class: "cardhead" }, h("h2", null, "Voice effects"), h("span", { class: "dim small" }, blurbOf("mod_presets", lab.mod))),
    S.catalog.mod_presets.length ? h("div", { class: "chips" }, S.catalog.mod_presets.map((m) => h("button", { class: "btn", "data-k": "mod-" + m.id, "aria-pressed": lab.mod === m.id, title: m.blurb, onclick: () => pickMod(m.id) }, m.label))) : h("p", { class: "dim small" }, catalogNote()),
    h("div", { class: "fxrow" }, slide("fxAmount", "Amount", 0, 100, 1, (e) => setAmount(Number(e.target.value) / 100)), h("button", { class: "btn solid", "data-k": "render", onclick: () => renderMod(t) }, "Render effect")),
    h("details", { open: lab.exact, ontoggle: (e) => { lab.exact = e.target.open; } }, h("summary", { "data-k": "exact" }, "Pitch & formant"),
      h("div", { class: "pair" }, slide("fxSemi", "Pitch, semitones", -12, 12, 0.5, (e) => { lab.set.semitones = Number(e.target.value); paintFx(); }), slide("fxForm", "Formant, semitones", -6, 6, 0.5, (e) => { lab.set.formant = Number(e.target.value); paintFx(); }))),
    t.mods.length > 0 && h("div", { class: "chips" },
      last && h("button", { class: "btn", "data-k": "ab", "aria-pressed": !onMod, title: "Flip between the clean take and the effect, at the same moment", onclick: () => pickVersion(onMod ? clean : "mod:" + last.id) }, onMod ? "Compare with clean" : "Back to " + modLabel(last)),
      t.mods.map((m) => m.status === "ready"
        ? h("button", { class: "btn", "data-k": "made-" + m.id, "aria-pressed": now.id === "mod:" + m.id, onclick: () => pickVersion(now.id === "mod:" + m.id ? clean : "mod:" + m.id) }, modLabel(m))
        : h("span", { class: "btn quiet " + (m.status === "failed" ? "warn" : "pulse"), title: m.error || "" }, modLabel(m) + (m.status === "failed" ? " failed. " + sentence(m.error) : ", rendering")))));
  paintFx();
}

function renderInst(t) {
  const all = S.project ? S.project.patches : [], box = $("labInst");
  if (!changed("inst", [S.pid, t && [t.id, t.kind, t.status], all, shot.key.startsWith("patch:") && shot.key])) return;
  box.hidden = !t && !all.length;
  mount(box,
    t && h("details", { open: lab.instOpen || t.kind === "object", ontoggle: (e) => { lab.instOpen = e.target.open; } }, h("summary", { "data-k": "inst" }, "Turn into instrument"),
      h("form", { class: "stack", style: { "max-width": "480px", padding: "4px 0 8px" }, onsubmit: (e) => { e.preventDefault(); makePatch(t); } },
        h("p", { class: "dim small" }, "Finds the tones inside this take and builds an instrument you can play. One clear hit works best."),
        h("div", { class: "tellrow" }, h("input", { type: "text", maxlength: 60, placeholder: t.name || "Desk tap", "aria-label": "Instrument name", "data-k": "patchname", value: lab.patchName, oninput: (e) => { lab.patchName = e.target.value; } }), h("button", { type: "submit", class: "btn" }, "Make it")))),
    all.length > 0 && h("div", { class: "patches" }, all.map((p) => {
      const key = "patch:" + p.id, on = shot.key === key, ok = p.status === "ready";
      return h("div", { class: "patch" },
        ok && p.sheet && h("button", { class: "thumb", "data-k": "sheet-" + p.id, "aria-label": "Open the sheet for " + p.name, onclick: () => openLight(p.name, media(p.sheet)) }, h("img", { src: media(p.sheet), alt: "", loading: "lazy" })),
        h("span", { class: "grow" }, p.name, " ", !ok && h("span", { class: p.status === "failed" ? "warn small" : "dim small pulse" }, p.status === "failed" ? "Didn't work. " + sentence(p.error) : "Finding its tones")),
        ok && p.preview && h("button", { class: "btn", "data-k": key, "aria-pressed": on, onclick: () => playShot(key, media(p.preview), { stamp: p.id }) }, icon(on ? "pause" : "play"), on ? "Stop" : "Play"),
        ok && p.source && h("a", { class: "small dim num", href: media(p.source), target: "_blank", rel: "noopener" }, String(p.source).split("/").pop()));
    })));
}

/* ------------------------------------------------------------ blind test */

const ENGINES = { raw: "Raw mic", rx_institute: "Reference A", rx_soft: "Reference Soft", blood_institute: "Blood Institute", blood_soft: "Blood Institute Soft" };
const engineName = (id) => ENGINES[id] || cap(words(id));

const blind = {
  pos: 0, loop: null, loopOn: false, draft: null,
  sets: null, id: "", cards: [], active: 0, scores: {}, comment: "", result: null, error: "", peaks: null, sending: false, showOld: false,
  has: () => blind.cards.length > 0 && blind.cards.every((c) => clipNow(c.url)),
  end: () => Math.max(0.5, ...blind.cards.map((c) => (clipNow(c.url) ? clipNow(c.url).buffer.duration : 0))),
  keep: () => blind.cards.map((c) => c.url),
  ready: async () => (await Promise.all(blind.cards.map((c) => loadClip(c.url)))).every(Boolean),
  channels: () => blind.cards.filter((c) => clipNow(c.url)).map((c) => ({ key: clipNow(c.url).key, buffer: clipNow(c.url).buffer, base: 0, to: bus("blind:" + c.token, A.out) })),
  mix(dur = FLIP, at = 0) {
    if (A.ctx) blind.cards.forEach((c, i) => setBus("blind:" + c.token, i === blind.active ? 1 : 0, dur, at));
  }
};

const blindSet = () => list(blind.sets).find((s) => s.id === blind.id) || null;

function openSet(set) {
  if (P.scene === blind && (P.playing || P.starting)) pause();
  // Names are random each round, so sorting by name shuffles the cards and keeps them put on a reload.
  const cards = list(set && set.clips).filter((c) => String(c.url).startsWith("/media/")).map((c) => ({ token: String(c.token), url: c.url })).sort((a, b) => (a.token < b.token ? -1 : 1));
  Object.assign(blind, { id: set ? set.id : "", cards, active: 0, scores: {}, comment: "", result: null, peaks: null, pos: 0, loop: null, loopOn: false, showOld: false });
  for (const c of cards) loadClip(c.url);
}

async function loadBlind() {
  blind.error = "";
  try {
    const got = await api("GET", "/api/rx-ab");
    blind.sets = list(got && got.sets);
    openSet(blind.sets.find((s) => s.id === blind.id) || blind.sets[0] || null);
  } catch (err) { blind.error = explain(err); }
  render();
}

function flipBlind(i) {
  if (!blind.cards[i]) return;
  blind.active = i;
  sync();
  render();
}

async function vote() {
  const set = blindSet();
  if (!set || blind.sending) return;
  blind.sending = true;
  render();
  try {
    blind.result = await api("POST", "/api/rx-ab/vote", { set_id: set.id, round: set.round, comment: blind.comment.trim(), scores: blind.cards.map((c) => ({ token: c.token, score: blind.scores[c.token] })) });
  } catch (err) {
    if (err.status === 409) {
      toast("That round was already over. Here is a fresh one.");
      blind.sending = false;
      await loadBlind();
      return;
    }
    fail(err, "Your scores weren't sent.");
  }
  blind.sending = false;
  render();
}

function drawBlind() {
  if (!blind.peaks && blind.has()) {
    // The average of all five, so the drawing gives nothing away.
    const all = blind.cards.map((c) => peaksOf(clipNow(c.url)));
    blind.peaks = all[0].map((_, i) => all.reduce((n, p) => n + p[i], 0) / all.length);
  }
  drawStrip(blindView, blind, blind.peaks, blind.end(), Math.max(0.05, list(blind.peaks).reduce((a, b) => Math.max(a, b), 0)));
  setText($("labClock"), mmssd(P.scene === blind ? heardPos() : blind.pos) + " / " + mmss(blind.end()));
}

function renderBlind() {
  const set = blindSet(), loaded = blind.cards.filter((c) => clipNow(c.url)).length, shown = blind.result, names = new Map(list(shown && shown.reveal).map((r) => [r.token, r]));
  if (changed("blindhead", [blind.sets && blind.sets.map((s) => [s.id, s.label, s.round]), blind.id, blind.error])) {
    $("blindWrap").hidden = !set;
    mount($("blindHead"),
      list(blind.sets).length > 1 && h("div", { class: "chips" }, blind.sets.map((s) => h("button", { class: "btn", "data-k": "set-" + s.id, "aria-pressed": s.id === blind.id, onclick: () => { openSet(s); render(); } }, s.label || s.id))),
      blind.error ? h("p", { class: "warn" }, blind.error, " ", h("button", { class: "btn", onclick: loadBlind }, "Try again"))
        : !blind.sets ? h("p", { class: "dim" }, "Getting the clips.")
          : !set ? h("p", { class: "dim" }, "There is no blind test here yet.")
            : h("p", { class: "dim" }, (blind.sets.length > 1 ? "" : (set.label || set.id) + ". ") + "Round " + set.round + ". Five versions of the same recording in random order. Flip while it plays, then score each one from 1 to 5."));
  }
  const all = blind.cards.length > 0 && blind.cards.every((c) => blind.scores[c.token]), lost = blind.cards.some((c) => settled(c.url) && !clipNow(c.url));
  if (changed("blindbody", [blind.id, set && set.round, blind.cards, loaded, lost, blind.active, blind.scores, blind.sending, !!shown, blind.showOld, !!(set && set.last_reveal)])) {
    mount($("blindBody"), set && [
      h("div", { class: "cards5" }, blind.cards.map((c, i) => {
        const r = names.get(c.token);
        return h("div", { class: "bcard" + (i === blind.active ? " on" : "") },
          h("button", { class: "bflip", "data-k": "card-" + i, "aria-pressed": i === blind.active, "aria-label": "Hear " + (i + 1), title: "Key " + (i + 1), onclick: () => flipBlind(i) }, i + 1),
          h("div", { class: "who" + (r ? "" : " dim") }, r ? engineName(r.engine) : blind.scores[c.token] ? "Scored" : "Score it"),
          h("div", { class: "seg", role: "radiogroup", "aria-label": "Score for " + (i + 1) }, [1, 2, 3, 4, 5].map((n) => h("label", null, h("input", { type: "radio", name: "score-" + i, value: n, checked: blind.scores[c.token] === n, disabled: !!shown, "data-k": "score-" + i + "-" + n, onchange: () => { blind.scores[c.token] = n; render(); } }), h("span", null, n)))));
      })),
      loaded < blind.cards.length && h("p", { class: "dim" }, lost ? "One of the clips is missing. " : "Loading " + loaded + " of " + blind.cards.length + ".", lost && h("button", { class: "btn", onclick: loadBlind }, "Load them again")),
      !shown && h("label", { class: "field", style: { "max-width": "640px" } }, h("span", null, "What did you notice? (optional)"), h("textarea", { maxlength: 2000, "data-k": "comment", value: blind.comment, oninput: (e) => { blind.comment = e.target.value; } })),
      h("div", { class: "row" }, shown
        ? h("button", { class: "btn solid", "data-k": "next", onclick: loadBlind }, "Next blind round")
        : [h("button", { class: "btn solid", "data-k": "submit", disabled: !all || blind.sending || loaded < blind.cards.length, onclick: vote }, blind.sending ? "Sending..." : "Submit & reveal"), !all && h("span", { class: "dim small" }, "Score all " + blind.cards.length + " to see which is which.")],
        !shown && set.last_reveal && h("button", { class: "btn quiet", "data-k": "old", "aria-expanded": blind.showOld, onclick: () => { blind.showOld = !blind.showOld; render(); } }, blind.showOld ? "Hide the last result" : "See the last result"))]);
  }
  const r = shown || (blind.showOld && set && set.last_reveal) || null;
  if (changed("blindreveal", [blind.id, r, shot.key.startsWith("gone:") && shot.key, !!shown])) mount($("blindReveal"), r && revealParts(r, !!shown));
  setText($("labNow"), !set ? "" : shown && names.get((blind.cards[blind.active] || {}).token) ? engineName(names.get(blind.cards[blind.active].token).engine) : "Version " + (blind.active + 1));
}

function revealParts(r, current) {
  const rows = [...list(r.reveal)].sort((a, b) => num(b.mean_score) - num(a.mean_score)), metrics = list(r.metrics), removed = list(r.removed), engines = [...new Set(removed.map((x) => x.engine))];
  const numberOf = (token) => blind.cards.findIndex((c) => c.token === token) + 1, tidy = (x) => (typeof x === "number" ? String(Number(x.toPrecision(4))) : String(x));
  return [
    h("section", { class: "card" }, h("h2", null, current ? "Which was which" : "Round " + r.round + ", revealed"),
      h("table", null, h("thead", null, h("tr", null, current && h("th", { scope: "col" }, "Card"), h("th", { scope: "col" }, "Version"), h("th", { scope: "col", class: "num" }, "Your score"), h("th", { scope: "col", class: "num" }, "Average so far"))),
        h("tbody", null, rows.map((x) => h("tr", null, current && h("td", { class: "num", style: { "text-align": "left" } }, numberOf(x.token) || ""), h("td", null, engineName(x.engine)), h("td", { class: "num" }, tidy(x.score)), h("td", { class: "num" }, short(x.mean_score, 2))))))),
    r.diff_png && h("section", { class: "card" }, h("h2", null, "What changed"),
      h("button", { class: "thumb", style: { "max-width": "760px" }, "data-k": "diff", "aria-label": "Open the difference image full size", onclick: () => openLight("What changed", r.diff_png) }, h("img", { src: r.diff_png, alt: "Difference image of the engines" }))),
    removed.length > 0 && h("section", { class: "card" }, h("div", { class: "cardhead" }, h("h2", null, "Hear what was removed"), h("span", { class: "dim small" }, "Played 12 dB louder than it was")),
      engines.map((id) => h("div", { class: "row" }, h("span", { style: { "min-width": "170px" } }, engineName(id)), removed.filter((x) => x.engine === id).map((x) => {
        const key = "gone:" + x.url, on = shot.key === key, what = REMOVED.find((k) => k[0] === x.kind) || [x.kind, cap(words(x.kind)), "There is nothing to hear here."];
        return h("button", { class: "btn", "data-k": key, "aria-pressed": on, disabled: num(x.peak, 1) <= 0, onclick: () => playShot(key, x.url, { boost: true, stamp: "round " + r.round, empty: what[2] }) }, icon(on ? "pause" : "play"), what[1], h("span", { class: "num small dim" }, "+12 dB"));
      })))),
    metrics.length > 0 && h("section", { class: "card" }, h("h2", null, "Measurements"),
      h("table", null, h("thead", null, h("tr", null, h("th", { scope: "col" }, "Check"), h("th", { scope: "col", class: "num" }, "Value"), h("th", { scope: "col", class: "num" }, "Limit"), h("th", { scope: "col" }, "Result"))),
        h("tbody", null, metrics.map((m) => h("tr", null, h("td", null, cap(words(m.name))), h("td", { class: "num" }, tidy(m.value)), h("td", { class: "num" }, tidy(m.limit)), h("td", { class: m.pass ? "good" : "warn" }, m.pass ? "Pass" : "Miss"))))))
  ];
}


export { blind, drawBlind, drawLab, flipBlind, lab, labTake, loadBlind, loadLab, modLabel, pickVersion, renderLab, versions };
