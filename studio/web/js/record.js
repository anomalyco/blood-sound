import { $, IOS, LEAD_IN, MAX_WAV, NARROW, S, base, clamp, list, mem, mod, num, openTake, readyIdea, setText, short, sleep, songEnd } from "./state.js";
import { ApiError, fail } from "./api.js";
import { A, P, closeContext, cue, grid, halt, here, lag, pause, posAt, pump, session, stopShot, studio, tick, tickAt, wake } from "./audio.js";
import { fresh } from "./timeline.js";
import { flash, labelKind, progress, refresh, render, toast } from "./views.js";
import { go, makeSong, reload, renderRecPop } from "./app.js";

/* ------------------------------------------------------------ recording */

const rec = {
  phase: "", job: null, rig: null, meta: null, lock: null, grid: null, over: false, timed: false, rate: 48000, at: 0, from: 0, span: 8,
  cut: -1, first: -1, startAt: 0, latency: 0, counts: [], env: [], pending: [], waiting: 0, parts: [], frames: 0, hot: -99, heardAt: 0, about: ""
};

// Takes stay in this browser until the studio confirms them with a 201.
const Store = {
  opening: null,
  open() {
    if (!this.opening) this.opening = new Promise((ok, bad) => {
      const q = indexedDB.open("sounds-studio", 1);
      q.onupgradeneeded = () => {
        q.result.createObjectStore("recs", { keyPath: "id" });
        q.result.createObjectStore("parts", { keyPath: ["rec", "seq"] });
      };
      q.onsuccess = () => ok(q.result);
      q.onerror = () => bad(q.error);
    });
    return this.opening;
  },
  async run(mode, work) {
    const disk = await this.open();
    return new Promise((ok, bad) => {
      const tx = disk.transaction(["recs", "parts"], mode), req = work(tx.objectStore("recs"), tx.objectStore("parts"));
      tx.oncomplete = () => ok(req ? req.result : undefined);
      tx.onerror = tx.onabort = () => bad(tx.error);
    });
  },
  all: (id) => IDBKeyRange.bound([id, 0], [id, 1e9]),
  put: (meta) => Store.run("readwrite", (recs) => recs.put({ ...meta })).catch(() => {}),
  part: (id, seq, bytes) => Store.run("readwrite", (recs, parts) => parts.put({ rec: id, seq, bytes })).catch(() => {}),
  parts: async (id) => list(await Store.run("readonly", (recs, parts) => parts.getAll(Store.all(id)))).map((x) => x.bytes),
  drop: (id) => Store.run("readwrite", (recs, parts) => { recs.delete(id); parts.delete(Store.all(id)); }).catch(() => {})
};

async function recover() {
  let later = false;
  try {
    for (const m of list(await Store.run("readonly", (recs) => recs.getAll()))) {
      if (S.unsaved.some((u) => u.id === m.id) || (rec.meta && rec.meta.id === m.id)) continue;
      if (Date.now() - num(m.touched) < 8000) { later = true; continue; }
      if (num(m.frames) < num(m.rate, 48000) * 0.25) Store.drop(m.id);
      else S.unsaved.push({ ...m, failed: false });
    }
  } catch { return; }
  if (later) setTimeout(recover, 9000);
  render();
}

function pcm24(chunks, frames) {
  const out = new Uint8Array(frames * 3);
  let o = 0;
  for (const c of chunks) for (let i = 0; i < c.length; i++) {
    const v = Math.round((c[i] > 1 ? 1 : c[i] < -1 ? -1 : c[i]) * 8388607);
    out[o++] = v & 255;
    out[o++] = (v >> 8) & 255;
    out[o++] = (v >> 16) & 255;
  }
  return out;
}

// 24-bit mono WAV at the rate the mic really ran at. An odd frame at the end is dropped so the data stays even.
function wavBlob(parts, rate) {
  const all = parts.slice();
  let bytes = all.reduce((n, p) => n + p.byteLength, 0);
  if (bytes % 2) {
    const last = all.length - 1;
    all[last] = all[last].subarray(0, all[last].byteLength - 3);
    bytes -= 3;
  }
  const head = new DataView(new ArrayBuffer(44)), tag = (at, s) => { for (let i = 0; i < 4; i++) head.setUint8(at + i, s.charCodeAt(i)); };
  tag(0, "RIFF");
  head.setUint32(4, 36 + bytes, true);
  tag(8, "WAVE");
  tag(12, "fmt ");
  head.setUint32(16, 16, true);
  head.setUint16(20, 1, true);
  head.setUint16(22, 1, true);
  head.setUint32(24, rate, true);
  head.setUint32(28, rate * 3, true);
  head.setUint16(32, 3, true);
  head.setUint16(34, 24, true);
  tag(36, "data");
  head.setUint32(40, bytes, true);
  return new Blob([head.buffer, ...all], { type: "audio/wav" });
}

/* sending */

function upload(pid, q, blob, onProgress) {
  const query = Object.keys(q).map((k) => k + "=" + encodeURIComponent(q[k])).join("&");
  return new Promise((ok, bad) => {
    const x = new XMLHttpRequest();
    x.open("POST", base(pid) + "/takes?" + query);
    x.setRequestHeader("Content-Type", "audio/wav");
    x.setRequestHeader("X-Sounds-Studio", "1");
    x.upload.onprogress = (e) => { if (e.lengthComputable && e.total > 4e6) onProgress(Math.round((100 * e.loaded) / e.total)); };
    x.onload = () => {
      let data = null;
      try { data = JSON.parse(x.responseText); } catch { data = null; }
      if (x.status === 201) ok(data);
      else bad(new ApiError(x.status, data && data.error, data && data.detail));
    };
    x.onerror = () => bad(new Error("offline"));
    x.send(blob);
  });
}

async function sendWav(pid, q, blob, onProgress) {
  for (let tries = 0; ; tries++) {
    try { return await upload(pid, q, blob, onProgress); } catch (err) {
      if (err.status !== 503 || tries >= 5) throw err;
      flash("Busy, retrying...");
      await sleep(2000);
    }
  }
}

const presetFor = (kind) => (kind === "beatbox" || kind === "object" ? "percussive" : "singing_clean");
const takeQuery = (m) => ({
  name: m.name, kind: m.kind, at_s: num(m.at_s).toFixed(4), lead_in_s: num(m.lead_in_s).toFixed(4), auto_clean: 1, preset: presetFor(m.kind),
  latency_ms: num(m.latency_ms), click_bpm: num(m.click_bpm), backing_idea: m.backing_idea || ""
});

async function land(pid, got, peak) {
  if (S.pid !== pid || !got || !got.take) return;
  if (peak) fresh.set(got.take.id, { dur_s: got.take.dur_s, peak });
  S.take = got.take.id;
  studio.loopOn = false;
  await reload();
  flash("Saved. Cleaning it up.", 2500);
}

async function saveKept(u) {
  u.busy = true;
  render();
  try {
    const parts = u.parts || await Store.parts(u.id);
    if (parts.length) {
      const pid = S.songs.some((p) => p.id === u.pid) || S.pid === u.pid ? u.pid : S.pid || (await makeSong("")).id;
      const got = await sendWav(pid, takeQuery(u), wavBlob(parts, u.rate), (n) => progress("Saving your take. " + n + "%"));
      if (pid === S.pid) await land(pid, got, null);
      else { toast("Saved."); go(pid, "studio"); }
    } else {
      toast("That earlier take was empty.");
    }
    Store.drop(u.id);
    S.unsaved = S.unsaved.filter((x) => x !== u);
  } catch (err) {
    u.failed = true;
    fail(err);
  }
  u.busy = false;
  render();
}

function dropKept(u) {
  u.hide = true;
  render();
  toast("Discarded " + u.name + ".", {
    label: "Undo", ms: 8000, action: () => { u.hide = false; render(); },
    done: () => { Store.drop(u.id); S.unsaved = S.unsaved.filter((x) => x !== u); }
  });
}

async function importFiles(files) {
  if (rec.phase) return;
  for (const f of [...files]) {
    if (!/\.wav$/i.test(f.name) && !/wav/i.test(f.type)) { toast("Only WAV files can be added, and " + f.name + " isn't one."); continue; }
    if (f.size > MAX_WAV) { toast(f.name + " is over 128 MB."); continue; }
    try {
      if (!S.project) await makeSong("");
      const pid = S.pid, name = f.name.replace(/\.wav$/i, "").slice(0, 60) || autoName(S.kind);
      progress("Saving " + name + ".");
      const got = await sendWav(pid, takeQuery({ name, kind: S.kind, at_s: 0, lead_in_s: 0 }), f, (n) => progress("Saving " + name + ". " + n + "%"));
      await land(pid, got, null);
    } catch (err) {
      progress("");
      fail(err, "Couldn't add " + f.name + ".");
    }
  }
}

/* the mic */

function micTrouble(err) {
  const name = err && err.name;
  if (name === "NotAllowedError" || name === "SecurityError") return "The browser is blocking the mic. Allow it in the site settings, then press Record.";
  if (name === "NotFoundError" || name === "OverconstrainedError") return "No microphone found. Plug one in, then press Record.";
  if (name === "NotReadableError") return "The mic is busy in another app. Close it there, then press Record.";
  if (name === "NoMic") return "This page can't reach the mic. Open it over HTTPS and try again.";
  return "The mic didn't open. Try again.";
}

async function openMic() {
  const md = navigator.mediaDevices;
  if (!md || !md.getUserMedia || !window.AudioWorkletNode) throw Object.assign(new Error("no mic"), { name: "NoMic" });
  const audio = { channelCount: 1, sampleRate: 48000, echoCancellation: false, noiseSuppression: false, autoGainControl: false };
  if (!S.mic) return md.getUserMedia({ audio });
  try { return await md.getUserMedia({ audio: { ...audio, deviceId: { exact: S.mic } } }); } catch (err) {
    if (err.name !== "OverconstrainedError" && err.name !== "NotFoundError") throw err;
    return md.getUserMedia({ audio });
  }
}

async function wireMic(stream, onBlock) {
  const ctx = A.ctx;
  if (!A.worklet) { await ctx.audioWorklet.addModule("/worklet.js"); A.worklet = true; }
  const src = ctx.createMediaStreamSource(stream), mute = ctx.createGain();
  const node = new AudioWorkletNode(ctx, "recorder", { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [1], channelCount: 1, channelCountMode: "explicit" });
  const rig = { ctx, stream, src, node, mute, track: stream.getAudioTracks()[0], done: null };
  node.port.onmessage = (e) => { if (e.data.type === "done") { if (rig.done) rig.done(); } else onBlock(e.data); };
  mute.gain.value = 0;
  src.connect(node);
  node.connect(mute);
  mute.connect(ctx.destination);
  return rig;
}

// Mic first, then the context: on the iPhone the hardware rate follows the audio route.
async function openRig(job, onBlock) {
  session("play-and-record");
  let stream = null;
  try {
    if (IOS) await closeContext(); else wake();
    stream = await openMic();
    if (rec.job !== job) throw new DOMException("canceled", "AbortError");
    await wake(IOS);
    let rig;
    try { rig = await wireMic(stream, onBlock); } catch (err) {
      console.warn(err);
      await closeContext();
      await wake(true);
      rig = await wireMic(stream, onBlock);
    }
    if (rec.job !== job) { await closeRig(rig); throw new DOMException("canceled", "AbortError"); }
    await refreshMics();
    return rig;
  } catch (err) {
    if (stream) for (const t of stream.getTracks()) t.stop();
    session("playback");
    throw err;
  }
}

async function closeRig(rig) {
  if (!rig) return;
  rig.track.onended = null;
  const done = new Promise((ok) => { rig.done = ok; });
  rig.node.port.postMessage("stop");
  await Promise.race([done, sleep(400)]);
  rig.node.port.onmessage = null;
  for (const n of [rig.src, rig.node, rig.mute]) try { n.disconnect(); } catch { /* the context is already gone */ }
  for (const t of rig.stream.getTracks()) t.stop();
  if (IOS && A.ctx === rig.ctx) await closeContext();
  session("playback");
}

async function refreshMics() {
  try {
    const all = await navigator.mediaDevices.enumerateDevices(), out = all.find((d) => d.kind === "audiooutput" && d.deviceId === "default");
    S.mics = all.filter((d) => d.kind === "audioinput" && d.label && d.deviceId !== "communications").map((d) => ({ id: d.deviceId, label: d.label }));
    S.speaker = out ? out.label : "";
  } catch { S.mics = []; }
  renderRecPop();
}

const pairKey = () => {
  const mic = S.mics.find((m) => m.id === S.mic) || S.mics[0];
  return "lag:" + (mic ? mic.label : "default") + "|" + (S.speaker || "default");
};
const savedLag = () => { const v = mem.get(pairKey(), ""); return v === "" ? null : clamp(Number(v) || 0, -50, 400); };
const autoLag = (track) => {
  const set = track && track.getSettings ? track.getSettings() : {};
  return (A.ctx ? num(A.ctx.baseLatency) + num(A.ctx.outputLatency) : 0) + num(set.latency);
};

/* what plays along */

function overPlan() {
  const idea = readyIdea(), t = openTake();
  if (!idea && !t) return { can: false, on: false, label: "", idea: "" };
  const auto = S.kind !== "object" && (!!idea || (t.kind !== "object" && (t.kind === "beatbox") !== (S.kind === "beatbox")));
  return { can: true, on: S.along === null ? auto : S.along, label: idea ? "idea " + idea.letter : t.name || t.id, idea: idea ? idea.id : "" };
}

const autoName = (kind) => labelKind(kind) + " " + ((S.project ? S.project.takes.filter((t) => t.kind === kind).length : 0) + 1);

function recordPos() {
  if (rec.phase === "opening") return studio.pos;
  if (rec.phase === "saving" || !A.ctx) return rec.from + rec.frames / rec.rate;
  if (rec.timed) return P.playing ? posAt(A.ctx.currentTime - lag()) : rec.at;
  return rec.startAt ? Math.max(0, A.ctx.currentTime - rec.startAt) : 0;
}

function drawCount(pos) {
  const box = $("count"), row = $("beatRow"), g = rec.timed && (rec.phase === "count" || rec.phase === "live") ? rec.grid : null;
  let n = 0;
  if (rec.phase === "count" && A.ctx) for (const c of rec.counts) if (c.t <= A.ctx.currentTime - lag()) n = c.n;
  if (box.hidden !== !n) box.hidden = !n;
  if (n) setText(box, String(n));
  if (row.hidden !== !g) row.hidden = !g;
  if (!g) return;
  if (row.childElementCount !== g.beats) row.replaceChildren(...Array.from({ length: g.beats }, () => document.createElement("i")));
  const lit = rec.phase === "count" ? n - 1 : mod(Math.floor((pos - g.origin) / g.beat + 1e-4), g.beats);
  for (let i = 0; i < g.beats; i++) row.children[i].className = i === lit ? "on" : "";
}

function recSay(text, warn = false) {
  setText($("recNote"), text);
  $("recNote").classList.toggle("warn", warn);
}

async function startRecording() {
  if (rec.phase) return;
  const plan = overPlan(), job = (rec.job = {});
  let at = plan.on ? clamp(here(), 0, songEnd()) : 0;
  if (plan.on && at >= songEnd() - 0.3) at = 0;
  if (P.playing || P.starting) pause();
  stopShot();
  Object.assign(rec, { phase: "opening", over: false, timed: false, env: [], pending: [], waiting: 0, parts: [], frames: 0, cut: -1, first: -1, startAt: 0, counts: [], hot: -99, meta: null });
  recSay("Opening the mic.");
  setText($("recClock"), "0:00.0");
  render();
  let rig = null;
  try {
    const opening = openRig(job, takeIn), song = S.project ? null : makeSong("");
    if (song) song.catch(() => {});
    rig = await opening;
    await song;
    if (plan.on) await studio.ready();
    if (rec.job !== job) throw new DOMException("canceled", "AbortError");

    const ctx = A.ctx, auto = autoLag(rig.track), saved = savedLag(), set = rig.track.getSettings ? rig.track.getSettings() : {};
    const poor = Math.min(num(set.sampleRate) || 48000, ctx.sampleRate) <= 24000;
    const g = grid() || { bpm: 90, beat: 60 / 90, beats: 4, origin: at }, bar = g.beat * g.beats;
    const timed = plan.on || S.click;
    if (timed && !plan.on) at = g.origin + Math.ceil(-g.origin / bar - 1e-6) * bar;
    S.autoLag = Math.round(auto * 1000);
    const latency = saved === null ? auto : saved / 1000, name = S.takeName.trim() || autoName(S.kind);
    Object.assign(rec, {
      rig, grid: g, over: plan.on, timed, rate: Math.round(ctx.sampleRate), at, from: timed ? at - LEAD_IN : 0, span: Math.max(songEnd(), at + 4, 8), latency,
      about: poor ? "This Bluetooth mic records in lower quality. The built-in mic is better for singing." : "Recording " + name,
      meta: {
        id: "rec-" + Date.now().toString(36) + "-" + Math.floor(Math.random() * 1e6).toString(36), pid: S.pid, name, kind: S.kind,
        at_s: at, lead_in_s: timed ? LEAD_IN : 0, latency_ms: timed ? Math.round(latency * 1000) : 0, click_bpm: S.click ? Number(short(g.bpm, 2)) : 0,
        backing_idea: plan.on ? plan.idea : "", rate: Math.round(ctx.sampleRate), frames: 0, touched: Date.now()
      }
    });
    rig.track.onended = () => stopRecording("interrupted");
    if (navigator.wakeLock) navigator.wakeLock.request("screen").then((lock) => { if (rec.phase) rec.lock = lock; else lock.release(); }, () => {});
    if (timed) {
      const start = ctx.currentTime + 0.3 + bar;
      rec.startAt = start;
      rec.cut = Math.round((start + latency - LEAD_IN) * ctx.sampleRate);
      for (let k = Math.ceil((at - bar - g.origin) / g.beat - 1e-6); g.origin + k * g.beat < at - 1e-6; k++) rec.counts.push({ t: start - (at - g.origin - k * g.beat), n: mod(k, g.beats) + 1 });
      rec.phase = "count";
      P.playing = true;
      P.passes = [];
      studio.channels();
      studio.mix(0);
      cue(at, { when: start, free: true });
      clearInterval(P.timer);
      P.timer = setInterval(pump, 200);
      if (!S.muteMusic) for (const c of rec.counts) tickAt(c.t, c.n === 1);
      recSay(NARROW.matches ? "Get ready. Tap again to cancel." : "Get ready. Esc cancels.");
      if (plan.on && !S.muteMusic && !mem.get("phones")) {
        mem.set("phones", "1");
        toast("Headphones help here. Without them the music leaks into your take.", { ms: 8000 });
      }
    } else {
      rec.phase = "live";
      rec.heardAt = performance.now() / 1000;
      recSay(rec.about, poor);
    }
    Store.put(rec.meta);
    render();
    tick();
  } catch (err) {
    if (rig) await closeRig(rig);
    if (rec.job !== job) return;
    rec.job = null;
    rec.phase = "";
    render();
    if (err.status || err instanceof TypeError) fail(err);
    else if (err.name !== "AbortError") flash(micTrouble(err), 9000);
  }
}

// One block of mic samples. Frames before the cut belong to the count-in and are let go.
function takeIn({ frame: at, samples, peak }) {
  if (!rec.meta || (rec.phase !== "count" && rec.phase !== "live" && rec.phase !== "saving")) return;
  const now = performance.now() / 1000;
  $("recBtn").style.setProperty("--lvl", clamp((20 * Math.log10(peak + 1e-6) + 54) / 54, 0, 1).toFixed(3));
  if (rec.phase === "count" && at + samples.length >= rec.startAt * rec.rate) {
    rec.phase = "live";
    rec.heardAt = now;
    recSay(rec.about);
    render();
  }
  if (rec.cut < 0) { rec.cut = at; rec.startAt = at / rec.rate; }
  if (at + samples.length <= rec.cut) return;
  if (rec.first < 0) rec.first = Math.max(at, rec.cut);
  const part = at < rec.cut ? samples.subarray(rec.cut - at) : samples;
  rec.pending.push(part);
  rec.waiting += part.length;
  rec.frames += part.length;
  rec.env.push(peak);
  if (rec.waiting >= rec.rate * 2) keepTake();
  if (rec.phase !== "live") return;
  if (peak > 0.891) rec.hot = now;
  if (peak > 0.0056) rec.heardAt = now;
  if (now - rec.hot < 3) recSay("Too loud. Move back a little.", true);
  else if (now - rec.heardAt > 3) recSay("Very quiet. Is this the right mic?", true);
  else recSay(rec.about);
  if (rec.frames >= rec.rate * 720) stopRecording("limit");
}

function keepTake() {
  if (!rec.waiting) return;
  const bytes = pcm24(rec.pending, rec.waiting);
  rec.pending = [];
  rec.waiting = 0;
  Store.part(rec.meta.id, rec.parts.length, bytes);
  rec.parts.push(bytes);
  rec.meta.frames = rec.frames;
  rec.meta.touched = Date.now();
  Store.put(rec.meta);
}

function letGo() {
  if (rec.lock) rec.lock.release().catch(() => {});
  rec.lock = null;
  $("recBtn").style.removeProperty("--lvl");
}

async function stopRecording(why = "") {
  if (rec.phase === "opening" || rec.phase === "count") { cancelRecording(); return; }
  if (rec.phase !== "live") return;
  rec.phase = "saving";
  if (P.playing) halt();
  recSay("Saving your take.");
  render();
  if (why !== "interrupted") await sleep((rec.timed ? clamp(rec.latency, 0, 0.4) * 1000 : 0) + 60);
  await closeRig(rec.rig);
  keepTake();
  letGo();
  const meta = rec.meta, parts = rec.parts, step = Math.max(1, rec.env.length / 480), peak = [];
  for (let i = 0; i < rec.env.length; i += step) peak.push(rec.env.slice(Math.floor(i), Math.max(Math.floor(i) + 1, Math.floor(i + step))).reduce((a, b) => Math.max(a, b), 0));
  const late = rec.timed && rec.first > rec.cut ? (rec.first - rec.cut) / rec.rate : 0;
  if (late > 0) {
    meta.at_s += Math.max(0, late - LEAD_IN);
    meta.lead_in_s = Math.max(0, LEAD_IN - late);
  }
  studio.pos = meta.at_s;
  if (why === "limit") toast("Stopped at 12 minutes, the longest a take can be.");
  if (why === "interrupted") toast("Something interrupted the mic. What you recorded is kept.");
  if (meta.frames < meta.rate * 0.25) {
    Store.drop(meta.id);
    flash("That was too short to keep.");
  } else {
    let saved = false;
    try {
      const got = await sendWav(meta.pid, takeQuery(meta), wavBlob(parts, meta.rate), (n) => recSay("Saving your take. " + n + "%"));
      saved = true;
      Store.drop(meta.id);
      S.takeName = "";
      $("takeName").value = "";
      await land(meta.pid, got, peak);
    } catch (err) {
      console.warn(err);
      if (!saved) S.unsaved.push({ ...meta, parts, failed: true });
      if (err.status) fail(err);
    }
  }
  Object.assign(rec, { phase: "", job: null, rig: null, meta: null, parts: [], env: [], over: false, timed: false });
  refresh();
}

async function cancelRecording(text = "") {
  if (rec.phase !== "opening" && rec.phase !== "count") return;
  const { rig, meta } = rec;
  if (P.playing) halt();
  Object.assign(rec, { phase: "", job: null, rig: null, meta: null, over: false, timed: false });
  if (meta) Store.drop(meta.id);
  letGo();
  flash(text || "Canceled.", 2500);
  render();
  await closeRig(rig);
}

const toggleRecording = () => (rec.phase ? stopRecording() : startRecording());

// Four short chirps out of the speakers, found again in the mic. The gap is the round trip.
async function measureLag() {
  if (rec.phase) return;
  if (P.playing || P.starting) pause();
  stopShot();
  const job = (rec.job = {}), heard = [];
  let rig = null, text = "I couldn't hear the ticks. Turn the speakers up a little and try again.";
  rec.phase = "measure";
  recSay("Listening for four ticks.");
  setText($("recClock"), "");
  setText($("lagNote"), "Listening for four ticks.");
  render();
  try {
    rig = await openRig(job, (m) => heard.push(m));
    const ctx = rig.ctx, rate = ctx.sampleRate, n = Math.round(rate * 0.012), buf = ctx.createBuffer(1, n, rate), x = buf.getChannelData(0);
    for (let i = 0; i < n; i++) {
      const t = i / rate;
      x[i] = 0.7 * Math.sin(2 * Math.PI * (1000 * t + (2500 / 0.012) * t * t)) * Math.pow(Math.sin((Math.PI * i) / n), 2);
    }
    const start = ctx.currentTime + 0.5;
    for (let k = 0; k < 4; k++) {
      const s = ctx.createBufferSource();
      s.buffer = buf;
      s.connect(ctx.destination);
      s.start(start + k * 0.45);
    }
    await sleep(2650);
    await closeRig(rig);
    rig = null;
    if (heard.length) {
      const zero = heard[0].frame, last = heard[heard.length - 1], far = Math.floor(rate * 0.42);
      const mic = new Float32Array(last.frame - zero + last.samples.length + far + n + Math.ceil(rate)), sum = new Float32Array(far), hits = [];
      for (const m of heard) mic.set(m.samples, m.frame - zero);
      for (let k = 0; k < 4; k++) {
        const from = Math.max(0, Math.round((start + k * 0.45) * rate) - zero);
        let best = 0, where = 0;
        for (let l = 0; l < far; l++) {
          let c = 0;
          for (let i = 0; i < n; i++) c += mic[from + l + i] * x[i];
          c = Math.abs(c);
          sum[l] += c;
          if (c > best) { best = c; where = l; }
        }
        hits.push(where);
      }
      let peak = 0;
      for (let l = 1; l < far; l++) if (sum[l] > sum[peak]) peak = l;
      const middle = [...sum].sort((a, b) => a - b)[Math.floor(far / 2)], agree = hits.filter((l) => Math.abs(l - peak) < rate * 0.003).length;
      if (sum[peak] > middle * 6 && agree >= 3) {
        const ms = clamp(Math.round((peak / rate) * 1000), -50, 400);
        mem.set(pairKey(), ms);
        text = "Measured " + ms + " ms, and saved it for this mic and these speakers.";
      }
    }
  } catch (err) { text = micTrouble(err); }
  if (rig) await closeRig(rig);
  rec.phase = "";
  rec.job = null;
  render();
  renderRecPop();
  setText($("lagNote"), text);
}


export { cancelRecording, drawCount, dropKept, importFiles, measureLag, overPlan, pairKey, rec, recordPos, recover, refreshMics, saveKept, savedLag, stopRecording, toggleRecording };
