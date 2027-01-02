// Silent, zero-dependency WASM + AudioWorklet replay gate for live/web/piano_worklet.js.
// Runs under both Node.js (>= 18) and Bun with no audio device.
import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import vm from "node:vm";

const here = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(here, "../..");
const wasmPath = process.argv[2] || path.join(repoRoot, "target/live/bs_piano.wasm");
const workletPath = process.argv[3] || path.join(here, "piano_worklet.js");

const src = fs.readFileSync(workletPath, "utf8");
assert.equal(/\.push\(|\.splice\(/.test(src), false, "worklet must not use Array.push or Array.splice");

const wasmBytes = fs.readFileSync(wasmPath);
const mod = new WebAssembly.Module(wasmBytes);
const imports = WebAssembly.Module.imports(mod);
const exportsList = WebAssembly.Module.exports(mod);
assert.equal(imports.length, 0, `expected 0 wasm imports, got ${imports.length}`);
assert.equal(exportsList.length, 15, `expected 15 wasm exports, got ${exportsList.length}`);

let registeredName = null;
let RegisteredCtor = null;
const posted = [];
const rawMeterRefs = [];

class FakeAudioWorkletProcessor {
  constructor() {
    this.port = {
      onmessage: null,
      postMessage(msg) {
        if (msg && msg.type === "meter") rawMeterRefs.push(msg);
        posted.push(structuredClone(msg));
      },
    };
  }
}

const sandbox = {
  AudioWorkletProcessor: FakeAudioWorkletProcessor,
  registerProcessor(name, ctor) {
    registeredName = name;
    RegisteredCtor = ctor;
  },
  sampleRate: 48000,
  WebAssembly,
  performance,
  DataView,
  Float32Array,
  Int32Array,
  BigInt,
  Number,
  Object,
  Array,
  Math,
  String,
  Error,
};
vm.runInNewContext(src, sandbox, { filename: "piano_worklet.js" });
assert.equal(registeredName, "blood-piano-processor");
assert.equal(typeof RegisteredCtor, "function");

const proc = new RegisteredCtor({
  processorOptions: { module: mod, model: 0, preset: 1, room: 1, seed: 7 },
});
assert.equal(posted.length, 1);
assert.deepEqual(posted[0], { type: "ready", models: 7, knobs: 16, sampleRate: 48000 });

const outL = new Float32Array(128);
const outR = new Float32Array(128);
const outputs = [[outL, outR]];
const send = (data) => proc.port.onmessage({ data });
const checkUniqueSlots = (label) => {
  assert.equal(new Set(proc.ring).size, 255, `${label}: ring slots must stay unique`);
  assert.equal(new Set(proc.batch).size, 256, `${label}: batch slots must stay unique`);
};
const checkFinite = (label) => {
  for (let i = 0; i < 128; i++) {
    assert.ok(Number.isFinite(outL[i]) && Number.isFinite(outR[i]), `${label}: non-finite sample at ${i}`);
  }
};

// 1. Silent MIDI replay across 2+ meter intervals (~100 ms each at 48 kHz).
send({ type: "event", offset: 4, kind: 1, data1: 60, data2: 100 });
send({ type: "event", offset: 8, kind: 2, data1: 7, data2: 100 });
let maxPeak = 0;
for (let b = 0; b < proc.reportEvery * 2 + 2; b++) {
  assert.equal(proc.process([], outputs), true);
  checkFinite(`replay block ${b}`);
  for (let i = 0; i < 128; i++) {
    const a = Math.max(Math.abs(outL[i]), Math.abs(outR[i]));
    if (a > maxPeak) maxPeak = a;
  }
}
assert.ok(maxPeak > 0.05, `expected audible peak, got ${maxPeak}`);
assert.ok(rawMeterRefs.length >= 2, "expected at least 2 meter messages");
assert.equal(rawMeterRefs[0], rawMeterRefs[1], "meterMsg object must be reused");
const meters = posted.filter((m) => m.type === "meter");
for (const m of meters) {
  assert.deepEqual(Object.keys(m).sort(), ["bufferCopies", "cpuPct", "dropped", "heapAllocs", "peak", "type"]);
  assert.equal(m.heapAllocs, 0, "expected 0 heapAllocs");
  assert.equal(m.bufferCopies, 0, "expected 0 bufferCopies");
  assert.equal(m.dropped, 0);
}
assert.ok(Math.abs(proc.cc[7] - 100 / 127) < 1e-9, "CC7 committed");

// 2. Ring wrap-around + ordinary cap (ORD_CAP = 223) + priority eviction of oldest NoteOn.
for (let i = 0; i < 50; i++) send({ type: "event", kind: 0, data1: 40, data2: 64 });
assert.equal(proc.process([], outputs), true);
assert.ok(proc.ringHead > 0 && proc.ringLen === 0, "ringHead advanced");

send({ type: "event", kind: 2, data1: 7, data2: 90 });
for (let i = 0; i < 222; i++) send({ type: "event", kind: 1, data1: 48 + (i % 24), data2: 80 });
for (let i = 0; i < 5; i++) send({ type: "event", kind: 1, data1: 72, data2: 80 });
assert.equal(proc.ringLen, 223);
assert.equal(proc.dropped, 5);

for (let i = 0; i < 32; i++) send({ type: "event", kind: 0, data1: 48 + (i % 24), data2: 64 });
assert.equal(proc.ringLen, 255);
assert.equal(proc.dropped, 5);

// Next priority NoteOff evicts oldest NoteOn (index 1), preserving CC7 at index 0.
send({ type: "event", kind: 0, data1: 60, data2: 64 });
assert.equal(proc.ringLen, 255);
assert.equal(proc.dropped, 6);
assert.equal(proc.ring[proc.ringHead].kind, 2, "CC7 at head preserved when NoteOn evicted");
checkUniqueSlots("after mid-ring NoteOn eviction");

// 3. Panic clears ring and silences immediately.
send({ type: "panic" });
assert.equal(proc.ringLen, 0);
assert.equal(proc.panicPending, true);
assert.equal(proc.process([], outputs), true);
checkFinite("after panic");
assert.ok(outL.every((x) => Math.abs(x) < 1e-6), "panic silenced output");

// 4a. Full queue with NO NoteOn, containing non-priority CC7s + priority NoteOffs:
//     evicts the oldest non-priority event (skipping a priority NoteOff at head) without ANO.
const dropsPreNoNoteOn = proc.dropped;
send({ type: "event", kind: 0, data1: 36, data2: 64 }); // priority at logical index 0
for (let i = 0; i < 222; i++) send({ type: "event", kind: 2, data1: 7, data2: (i % 100) + 1 }); // non-priority
for (let i = 0; i < 32; i++) send({ type: "event", kind: 0, data1: 48 + (i % 24), data2: 64 }); // priority reserve
assert.equal(proc.ringLen, 255);
assert.equal(proc.dropped, dropsPreNoNoteOn);
send({ type: "event", kind: 2, data1: 67, data2: 0 }); // priority CC67 release
assert.equal(proc.ringLen, 255);
assert.equal(proc.dropped, dropsPreNoNoteOn + 1, "oldest non-priority CC7 evicted");
assert.equal(proc.anoPending, false, "no ANO needed while non-priority victim exists");
assert.equal(proc.ring[proc.ringHead].kind, 0, "priority NoteOff at head preserved");
assert.equal(proc.ring[proc.ringHead].data1, 36);
const second = proc.ring[(proc.ringHead + 1) % 255];
assert.equal(second.kind, 2);
assert.equal(second.data1, 7);
assert.equal(second.data2, 2, "oldest CC7 (data2=1) was evicted, leaving data2=2");
const tail = proc.ring[(proc.ringHead + 254) % 255];
assert.equal(tail.kind, 2);
assert.equal(tail.data1, 67);
assert.equal(tail.data2, 0, "incoming CC67 release placed at tail");
checkUniqueSlots("after no-NoteOn non-priority eviction");
assert.equal(proc.process([], outputs), true);
assert.equal(proc.ringLen, 0);
checkFinite("after no-NoteOn drain");

// 4b. Full queue with ONLY priority events (1 pedal CC64 + 254 NoteOffs):
//     triggers ANO recovery and strips queued pedal CCs.
send({ type: "event", kind: 2, data1: 64, data2: 127 });
for (let i = 0; i < 254; i++) send({ type: "event", kind: 0, data1: 60, data2: 64 });
assert.equal(proc.ringLen, 255);
const dropsBeforeAno = proc.dropped;
send({ type: "event", kind: 0, data1: 62, data2: 64 });
assert.equal(proc.dropped, dropsBeforeAno + 1);
assert.equal(proc.anoPending, true);
assert.equal(proc.ringLen, 254, "pedal CC stripped during ANO recovery");
checkUniqueSlots("after ANO recovery with pedal CC");
assert.equal(proc.process([], outputs), true);
assert.equal(proc.ringLen, 0);
assert.equal(proc.cc[64], 0);
checkFinite("after ANO pedal drain");
checkUniqueSlots("after ANO pedal process drain");

// 4c. Full queue with 255 pure NoteOffs (no NoteOn, no non-priority, no pedal CC):
//     drops incoming priority event deterministically, schedules ANO, and drains all 1 + 255 = 256 events.
for (let i = 0; i < 255; i++) send({ type: "event", kind: 0, data1: 21 + (i % 88), data2: 64 });
assert.equal(proc.ringLen, 255);
const dropsBeforePure = proc.dropped;
send({ type: "event", kind: 0, data1: 60, data2: 64 });
assert.equal(proc.dropped, dropsBeforePure + 1);
assert.equal(proc.anoPending, true);
assert.equal(proc.ringLen, 255, "all 255 NoteOffs retained without corruption");
checkUniqueSlots("after pure-NoteOff overflow");
assert.equal(proc.process([], outputs), true);
assert.equal(proc.anoPending, false);
assert.equal(proc.ringLen, 0, "ANO + 255 NoteOffs fit in MAX_EVENTS=256 batch");
assert.equal(proc.cc[64], 0);
assert.equal(proc.cc[67], 0);
checkFinite("after pure-NoteOff drain");
checkUniqueSlots("after pure-NoteOff process drain");

// 5. Out-of-order offset commit preserves latest offset (CC7=0 at offset 10, CC7=127 at offset 2 -> 0 wins).
send({ type: "event", offset: 10, kind: 2, data1: 7, data2: 0 });
send({ type: "event", offset: 2, kind: 2, data1: 7, data2: 127 });
assert.equal(proc.process([], outputs), true);
assert.equal(proc.cc[7], 0, "stable sort by offset commits offset 10 last");
checkUniqueSlots("after commit sort");

// 6. CC67 (una corda) release is protected at ORD_CAP and during full-ring eviction.
send({ type: "event", kind: 2, data1: 67, data2: 127 });
assert.equal(proc.process([], outputs), true);
assert.equal(proc.cc[67], 1, "CC67 pressed");
const dropsPre67 = proc.dropped;
for (let i = 0; i < 223; i++) send({ type: "event", kind: 1, data1: 48 + (i % 24), data2: 70 });
assert.equal(proc.ringLen, 223);
send({ type: "event", kind: 2, data1: 67, data2: 0 });
assert.equal(proc.ringLen, 224, "CC67 release admitted into priority reserve past ORD_CAP");
assert.equal(proc.dropped, dropsPre67, "CC67 release not dropped at ORD_CAP");
for (let i = 0; i < 31; i++) send({ type: "event", kind: 0, data1: 48 + (i % 24), data2: 64 });
assert.equal(proc.ringLen, 255);
send({ type: "event", kind: 0, data1: 60, data2: 64 });
let sawCc67 = false;
for (let i = 0; i < proc.ringLen; i++) {
  const ev = proc.ring[(proc.ringHead + i) % 255];
  if (ev.kind === 2 && ev.data1 === 67 && ev.data2 === 0) sawCc67 = true;
}
assert.equal(sawCc67, true, "CC67 release preserved during full-ring eviction");
assert.equal(proc.process([], outputs), true);
assert.equal(proc.cc[67], 0, "CC67 release committed");

// 7. Reinit resets peakHold, cpuSumMs, and blocks and continues reusing meterMsg.
proc.peakHold = 0.99;
proc.cpuSumMs = 123.4;
proc.blocks = 17;
const metersBeforeInit = rawMeterRefs.length;
send({ type: "init", module: mod, model: 0, preset: 1, room: 1, seed: 9 });
assert.equal(proc.peakHold, 0, "reinit resets peakHold");
assert.equal(proc.cpuSumMs, 0, "reinit resets cpuSumMs");
assert.equal(proc.blocks, 0, "reinit resets blocks");
for (let b = 0; b < proc.reportEvery; b++) {
  assert.equal(proc.process([], outputs), true);
  checkFinite(`post-init block ${b}`);
}
assert.equal(rawMeterRefs.length, metersBeforeInit + 1, "fresh meter window emitted after reportEvery blocks");
assert.equal(rawMeterRefs[rawMeterRefs.length - 1], rawMeterRefs[0], "meterMsg reused across reinit");
const postInitMeter = posted.filter((m) => m.type === "meter").pop();
assert.ok(postInitMeter.peak < 1e-5, `expected silent post-init peak, got ${postInitMeter.peak}`);

// 8. Model switch (including model 6 close_grand) + CC120 + dispose.
send({ type: "switch", model: 4, preset: 7, room: 0 });
send({ type: "event", kind: 2, data1: 120, data2: 0 });
assert.equal(proc.panicPending, true);
assert.equal(proc.process([], outputs), true);
checkFinite("after switch + CC120");

const metersBeforeClose = posted.filter((m) => m.type === "meter").length;
const dropsBeforeClose = proc.dropped;
send({ type: "switch", model: 6, preset: 0, room: 1, seed: 13 });
send({ type: "event", offset: 0, kind: 2, data1: 7, data2: 127 });
send({ type: "event", offset: 4, kind: 1, data1: 60, data2: 100 });
let closePeak = 0;
for (let b = 0; b < proc.reportEvery + 2; b++) {
  assert.equal(proc.process([], outputs), true);
  checkFinite(`close_grand block ${b}`);
  for (let i = 0; i < 128; i++) {
    const a = Math.max(Math.abs(outL[i]), Math.abs(outR[i]));
    if (a > closePeak) closePeak = a;
  }
}
assert.ok(closePeak > 0.02 && closePeak <= 0.945, `expected audible close_grand peak, got ${closePeak}`);
const closeMeters = posted.filter((m) => m.type === "meter").slice(metersBeforeClose);
assert.ok(closeMeters.length >= 1, "expected meter message for close_grand");
for (const m of closeMeters) {
  assert.equal(m.heapAllocs, 0, "expected 0 heapAllocs on close_grand");
  assert.equal(m.bufferCopies, 0, "expected 0 bufferCopies on close_grand");
  assert.equal(m.dropped, dropsBeforeClose, "expected 0 new drops on close_grand");
}
// 8b. All 10 rooms (0..9) switch and render silently with 0 allocs/copies; room 10 is rejected.
const roomBlocks = 20;
const roomTraces = [];
const dropsBeforeRooms = proc.dropped;
for (let rm = 0; rm < 10; rm++) {
  const roomMix = rm === 0 ? 0 : rm === 1 ? -1 : 0.35;
  const metersPre = posted.filter((m) => m.type === "meter").length;
  send({ type: "switch", model: 0, preset: 1, room: rm, roomMix, seed: 3 });
  assert.equal(proc.cfg.room, rm, `expected cfg.room=${rm}`);
  send({ type: "event", offset: 0, kind: 1, data1: 60, data2: 100 });
  const trace = new Float32Array(roomBlocks * 256);
  let rmPeak = 0;
  const totalBlocks = Math.max(roomBlocks + 1, proc.reportEvery + 1);
  for (let b = 0; b < totalBlocks; b++) {
    assert.equal(proc.process([], outputs), true);
    checkFinite(`room ${rm} block ${b}`);
    for (let i = 0; i < 128; i++) {
      const a = Math.max(Math.abs(outL[i]), Math.abs(outR[i]));
      if (a > rmPeak) rmPeak = a;
      if (b >= 1 && b <= roomBlocks) {
        const base = (b - 1) * 256 + i * 2;
        trace[base] = outL[i];
        trace[base + 1] = outR[i];
      }
    }
  }
  assert.ok(rmPeak > 0.02 && rmPeak <= 0.945, `room ${rm}: unexpected peak ${rmPeak}`);
  const rmMeters = posted.filter((m) => m.type === "meter").slice(metersPre);
  assert.ok(rmMeters.length >= 1, `room ${rm}: expected meter message`);
  for (const m of rmMeters) {
    assert.equal(m.heapAllocs, 0, `room ${rm}: expected 0 heapAllocs`);
    assert.equal(m.bufferCopies, 0, `room ${rm}: expected 0 bufferCopies`);
    assert.equal(m.dropped, dropsBeforeRooms, `room ${rm}: expected 0 new drops`);
  }
  roomTraces.push(trace);
}
const traceRmsDiff = (a, b) => {
  let s = 0;
  for (let i = 0; i < a.length; i++) { const d = a[i] - b[i]; s += d * d; }
  return Math.sqrt(s / a.length);
};
for (let rm = 2; rm < 10; rm++) {
  assert.ok(traceRmsDiff(roomTraces[rm], roomTraces[0]) > 1e-4, `room ${rm}: expected wet-minus-dry signal`);
  for (let other = rm + 1; other < 10; other++) {
    assert.ok(traceRmsDiff(roomTraces[rm], roomTraces[other]) > 1e-4, `rooms ${rm} and ${other} must be distinct`);
  }
}
const preBadLen = posted.length;
send({ type: "switch", model: 0, preset: 1, room: 10, roomMix: 0.2, seed: 3 });
assert.equal(posted.length, preBadLen + 1, "expected error message for room 10");
const badRoomMsg = posted.pop();
assert.deepEqual(badRoomMsg, { type: "error", reason: "bs_piano_create failed", trap: 0 });
assert.equal(proc.cfg.room, 9, "rejected room 10 must leave active room unchanged");
assert.equal(proc.process([], outputs), true);
checkFinite("after rejected room 10");

send({ type: "dispose" });
assert.equal(proc.process([], outputs), false);

// 9. Date.now() fallback when globalThis.performance is absent (e.g. Chrome AudioWorkletGlobalScope).
{
  let fbCtor = null;
  const fbPosted = [];
  let fakeNow = 1000;
  class FbProcessor {
    constructor() {
      this.port = { onmessage: null, postMessage(msg) { fbPosted.push(structuredClone(msg)); } };
    }
  }
  const fbSandbox = {
    AudioWorkletProcessor: FbProcessor,
    registerProcessor(_name, ctor) { fbCtor = ctor; },
    sampleRate: 48000,
    WebAssembly,
    Date: { now: () => { const v = fakeNow; fakeNow += 1; return v; } },
    DataView,
    Float32Array,
    Int32Array,
    BigInt,
    Number,
    Object,
    Array,
    Math,
    String,
    Error,
  };
  vm.runInNewContext(src, fbSandbox, { filename: "piano_worklet.js" });
  const fbProc = new fbCtor({ processorOptions: { module: mod, model: 0, preset: 1, room: 0, seed: 3 } });
  for (let b = 0; b < fbProc.reportEvery; b++) {
    assert.equal(fbProc.process([], outputs), true);
  }
  const fbMeter = fbPosted.find((m) => m.type === "meter");
  assert.ok(fbMeter, "expected meter message without performance.now");
  // Each block advances fakeNow by 1 ms between t0 and t1 on a 128/48000 = 2.667 ms budget -> 37.5%.
  assert.ok(Math.abs(fbMeter.cpuPct - 37.5) < 1e-6, `expected 37.5% cpuPct from Date.now fallback, got ${fbMeter.cpuPct}`);
  assert.equal(fbPosted.filter((m) => m.type === "error").length, 0);
  fbProc.port.onmessage({ data: { type: "dispose" } });
}

const errors = posted.filter((m) => m.type === "error");
assert.equal(errors.length, 0, `unexpected errors: ${JSON.stringify(errors)}`);

console.log(JSON.stringify({
  ok: true,
  wasmBytes: wasmBytes.byteLength,
  imports: imports.length,
  exports: exportsList.length,
  maxPeak: Number(maxPeak.toFixed(4)),
  closePeak: Number(closePeak.toFixed(4)),
  roomsTested: roomTraces.length,
  meterCount: rawMeterRefs.length,
  meterReused: rawMeterRefs.every((ref) => ref === rawMeterRefs[0]),
  finalDropped: proc.dropped,
}));
