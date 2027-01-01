// Zero-dependency WebAudio AudioWorkletProcessor wrapping sounds.live (bs_piano.wasm).
// Messages in:
//   { type: "init", module | wasmBytes, model?, preset?, room?, roomMix?, gainDb?, velCurve?, knobs?, seed? }
//   { type: "switch", model?, preset?, room?, roomMix?, gainDb?, velCurve?, knobs?, seed? }
//   { type: "event", offset?, kind, data1?, data2?, flags?, value? }
//   { type: "panic" }
//   { type: "dispose" }
// Messages out:
//   { type: "ready", models, knobs, sampleRate }
//   { type: "meter", peak, cpuPct, dropped, heapAllocs, bufferCopies }
//   { type: "error", reason, code?, trap? }

const MAX_EVENTS = 256;
const QUEUE_CAP = MAX_EVENTS - 1; // 1 slot reserved for pending panic / AllNotesOff
const PRIO_RESERVE = 32;
const ORD_CAP = QUEUE_CAP - PRIO_RESERVE;
const EVENT_BYTES = 12;
const QUANTUM = 128;

const EV_NOTE_OFF = 0;
const EV_NOTE_ON = 1;
const EV_CC = 2;
const EV_SET_KNOB = 3;
const EV_SET_GAIN_DB = 4;
const EV_SET_VEL_CURVE = 5;
const EV_ALL_NOTES_OFF = 6;
const EV_ALL_SOUND_OFF = 7;
const EV_SET_ROOM_MIX = 8;
const EV_FLAG_FLOAT = 1;

function makeSlot() {
  return { offset: 0, kind: 0, data1: 0, data2: 0, flags: 0, value: 0, hasValue: false };
}

function makeSlotPool(count) {
  const pool = new Array(count);
  for (let i = 0; i < count; i++) pool[i] = makeSlot();
  return pool;
}

function setSlot(slot, offset, kind, data1, data2, flags, value, hasValue) {
  slot.offset = offset;
  slot.kind = kind;
  slot.data1 = data1;
  slot.data2 = data2;
  slot.flags = flags;
  slot.value = value;
  slot.hasValue = hasValue;
}

function copySlot(dst, src) {
  dst.offset = src.offset;
  dst.kind = src.kind;
  dst.data1 = src.data1;
  dst.data2 = src.data2;
  dst.flags = src.flags;
  dst.value = src.value;
  dst.hasValue = src.hasValue;
}

function evNorm(ev) {
  if ((ev.flags & EV_FLAG_FLOAT) !== 0) {
    if (!ev.hasValue || !Number.isFinite(ev.value)) return 0;
    return ev.value < 0 ? 0 : ev.value > 1 ? 1 : ev.value;
  }
  return (ev.data2 & 0x7f) / 127;
}

function isNoteOnFields(kind, data2, flags, value, hasValue) {
  if (kind !== EV_NOTE_ON) return false;
  if ((flags & EV_FLAG_FLOAT) !== 0) return hasValue && value > 0;
  return (data2 & 0x7f) > 0;
}

function isNoteOn(ev) {
  return isNoteOnFields(ev.kind, ev.data2, ev.flags, ev.value, ev.hasValue);
}

function isPriorityFields(kind, data1, data2, flags, value, hasValue) {
  if (kind === EV_NOTE_OFF || kind === EV_ALL_NOTES_OFF || kind === EV_ALL_SOUND_OFF) return true;
  if (kind === EV_NOTE_ON) return !isNoteOnFields(kind, data2, flags, value, hasValue);
  return kind === EV_CC && (data1 === 120 || data1 === 123 || data1 === 64 || data1 === 66 || data1 === 67);
}

function isPriority(ev) {
  return isPriorityFields(ev.kind, ev.data1, ev.data2, ev.flags, ev.value, ev.hasValue);
}

function isPedalCc(ev) {
  return ev.kind === EV_CC && (ev.data1 === 64 || ev.data1 === 66 || ev.data1 === 67);
}

function clampOff(raw, maxOff) {
  const o = raw >>> 0;
  return o > maxOff ? maxOff : o;
}

class BloodPianoProcessor extends AudioWorkletProcessor {
  constructor(options) {
    super();
    this.ex = null;
    this.handle = 0n;
    this.buf = null;
    this.evPtr = 0;
    this.lPtr = 0;
    this.rPtr = 0;
    this.pkPtr = 0;
    this.trapPtr = 0;
    this.evView = null;
    this.lView = null;
    this.rView = null;
    this.pkView = null;
    this.trapView = null;
    // Fixed-size pre-allocated event ring buffer and per-block commit scratch (zero runtime churn).
    this.ring = makeSlotPool(QUEUE_CAP);
    this.ringHead = 0;
    this.ringLen = 0;
    this.batch = makeSlotPool(MAX_EVENTS);
    // Reused meter payload; MessagePort.postMessage structured-clones synchronously.
    this.meterMsg = {
      type: "meter",
      peak: 0,
      cpuPct: 0,
      dropped: 0,
      heapAllocs: null,
      bufferCopies: null,
    };
    this.panicPending = false;
    this.anoPending = false;
    this.faulted = false;
    this.alive = true;
    this.dropped = 0;
    this.peakHold = 0;
    this.cpuSumMs = 0;
    this.blocks = 0;
    this.reportEvery = Math.max(1, Math.round((sampleRate / QUANTUM) * 0.1));
    this.cfg = { model: 0, preset: 1, room: 1, roomMix: -1, gainDb: 0, velCurve: 1, knobs: {}, seed: 1n };
    // Normalized 0..1 controller snapshots (supports both 7-bit and EV_FLAG_FLOAT events).
    this.cc = { 7: 1, 64: 0, 67: 0 };
    this.allocBase = 0n;
    this.copyBase = 0n;

    this.port.onmessage = (e) => this._onMessage(e.data);
    const po = options && options.processorOptions;
    if (po && (po.module || po.wasmBytes)) this._init(po);
  }

  _ringClear() {
    this.ringHead = 0;
    this.ringLen = 0;
  }

  _ringPush(offset, kind, data1, data2, flags, value, hasValue) {
    const idx = (this.ringHead + this.ringLen) % QUEUE_CAP;
    setSlot(this.ring[idx], offset, kind, data1, data2, flags, value, hasValue);
    this.ringLen++;
  }

  _ringRemoveAt(logicalIdx) {
    const ring = this.ring;
    const head = this.ringHead;
    const len = this.ringLen;
    if (logicalIdx === 0) {
      this.ringHead = (head + 1) % QUEUE_CAP;
      this.ringLen = len - 1;
      return;
    }
    const saved = ring[(head + logicalIdx) % QUEUE_CAP];
    for (let i = logicalIdx; i < len - 1; i++) {
      ring[(head + i) % QUEUE_CAP] = ring[(head + i + 1) % QUEUE_CAP];
    }
    ring[(head + len - 1) % QUEUE_CAP] = saved;
    this.ringLen = len - 1;
  }

  _refreshViews() {
    const mem = this.ex.memory.buffer;
    if (mem === this.buf) return;
    this.buf = mem;
    this.evView = new DataView(mem, this.evPtr, MAX_EVENTS * EVENT_BYTES);
    this.lView = new Float32Array(mem, this.lPtr, QUANTUM);
    this.rView = new Float32Array(mem, this.rPtr, QUANTUM);
    this.pkView = new Float32Array(mem, this.pkPtr, 1);
    this.trapView = this.trapPtr ? new Int32Array(mem, this.trapPtr, 4) : null;
  }

  _trapCode() {
    if (!this.ex) return 0;
    if (typeof this.ex.blood_last_trap_code === "function") return this.ex.blood_last_trap_code() | 0;
    if (!this.evPtr || !this.lPtr || !this.rPtr || !this.pkPtr) return 0;
    this._refreshViews();
    return this.trapView ? this.trapView[0] | 0 : 0;
  }

  _resetInstance() {
    const ex = this.ex;
    const h = this.handle;
    const evPtr = this.evPtr;
    const lPtr = this.lPtr;
    const rPtr = this.rPtr;
    const pkPtr = this.pkPtr;
    this.handle = 0n;
    this.evPtr = this.lPtr = this.rPtr = this.pkPtr = this.trapPtr = 0;
    this.buf = null;
    this.evView = this.lView = this.rView = this.pkView = this.trapView = null;
    this.ex = null;
    if (!ex) return;
    try {
      if (h !== 0n && typeof ex.bs_piano_destroy === "function") ex.bs_piano_destroy(h);
      if (typeof ex.blood_free === "function") {
        if (evPtr) ex.blood_free(evPtr, MAX_EVENTS * EVENT_BYTES);
        if (lPtr) ex.blood_free(lPtr, QUANTUM * 4);
        if (rPtr) ex.blood_free(rPtr, QUANTUM * 4);
        if (pkPtr) ex.blood_free(pkPtr, 4);
      }
    } catch (_) {
      // Ignore teardown errors from a previously faulted WASM instance.
    }
  }

  _init(msg) {
    // Always dispose/reset any prior instance and handle before instantiating a new one
    // so an old handle ID can never be destroyed inside the fresh WASM instance.
    this._resetInstance();
    this._ringClear();
    this.panicPending = false;
    this.anoPending = false;
    // Clear committed pedal-down state when replacing the WASM instance so a
    // pending panic or All Notes Off can never leave sustain/una corda stuck.
    this.cc[64] = 0;
    this.cc[67] = 0;
    this.peakHold = 0;
    this.cpuSumMs = 0;
    this.blocks = 0;
    try {
      const mod = msg.module instanceof WebAssembly.Module
        ? msg.module
        : new WebAssembly.Module(msg.wasmBytes);
      const inst = new WebAssembly.Instance(mod, {});
      this.ex = inst.exports;
      if (typeof this.ex.__wasm_call_ctors === "function") this.ex.__wasm_call_ctors();
      this.evPtr = this.ex.blood_alloc(MAX_EVENTS * EVENT_BYTES, 16) >>> 0;
      this.lPtr = this.ex.blood_alloc(QUANTUM * 4, 16) >>> 0;
      this.rPtr = this.ex.blood_alloc(QUANTUM * 4, 16) >>> 0;
      this.pkPtr = this.ex.blood_alloc(4, 16) >>> 0;
      if (!this.evPtr || !this.lPtr || !this.rPtr || !this.pkPtr) {
        throw new Error("blood_alloc failed");
      }
      this.trapPtr = typeof this.ex.__blood_last_trap_ptr === "function"
        ? (this.ex.__blood_last_trap_ptr() >>> 0)
        : 0;
      this._refreshViews();
      this.faulted = false;
      this._switch(msg);
      if (this.handle !== 0n) {
        this.port.postMessage({
          type: "ready",
          models: this.ex.bs_piano_model_count(),
          knobs: this.ex.bs_piano_knob_count(),
          sampleRate,
        });
      }
    } catch (err) {
      const trap = this._trapCode();
      this._resetInstance();
      this.faulted = true;
      this.port.postMessage({ type: "error", reason: String(err), trap });
    }
  }

  _writeEvent(i, offset, kind, data1, data2, flags, value) {
    const base = i * EVENT_BYTES;
    this.evView.setUint32(base, offset >>> 0, true);
    this.evView.setUint8(base + 4, kind & 0xff);
    this.evView.setUint8(base + 5, data1 & 0xff);
    this.evView.setUint8(base + 6, data2 & 0xff);
    this.evView.setUint8(base + 7, flags & 0xff);
    this.evView.setFloat32(base + 8, value, true);
  }

  _switch(msg) {
    if (!this.ex) return;
    const next = {
      model: msg.model !== undefined ? (msg.model >>> 0) : this.cfg.model,
      preset: msg.preset !== undefined ? (msg.preset >>> 0) : this.cfg.preset,
      room: msg.room !== undefined ? (msg.room >>> 0) : this.cfg.room,
      roomMix: msg.roomMix !== undefined ? Number(msg.roomMix) : this.cfg.roomMix,
      gainDb: msg.gainDb !== undefined ? Number(msg.gainDb) : this.cfg.gainDb,
      velCurve: msg.velCurve !== undefined ? Number(msg.velCurve) : this.cfg.velCurve,
      knobs: Object.assign({}, this.cfg.knobs),
      seed: msg.seed !== undefined ? BigInt(msg.seed) : this.cfg.seed,
    };
    if (msg.knobs && typeof msg.knobs === "object") Object.assign(next.knobs, msg.knobs);

    const sr = Math.round(sampleRate) >>> 0;
    const preAlloc = this._readHeapAllocs();
    const preCopy = this._readBufferCopies();
    const skipSwitchAllocs = () => {
      this.allocBase += this._readHeapAllocs() - preAlloc;
      this.copyBase += this._readBufferCopies() - preCopy;
    };
    const nh = this.ex.bs_piano_create(next.model, sr, QUANTUM, next.preset, next.room, next.roomMix, next.seed);
    this._refreshViews();
    if (!nh || nh === 0n) {
      skipSwitchAllocs();
      this.port.postMessage({ type: "error", reason: "bs_piano_create failed", trap: this._trapCode() });
      return;
    }
    const fail = (reason, code) => {
      const trap = this._trapCode();
      this.ex.bs_piano_destroy(nh);
      skipSwitchAllocs();
      this.port.postMessage({ type: "error", reason, code, trap });
    };
    let rc = this.ex.bs_piano_set_gain_db(nh, next.gainDb) | 0;
    if (rc !== 0 || this._trapCode() !== 0) return fail("bs_piano_set_gain_db failed", rc);
    rc = this.ex.bs_piano_set_vel_curve(nh, next.velCurve) | 0;
    if (rc !== 0 || this._trapCode() !== 0) return fail("bs_piano_set_vel_curve failed", rc);
    for (const [k, v] of Object.entries(next.knobs)) {
      rc = this.ex.bs_piano_set_knob(nh, Number(k) >>> 0, Number(v)) | 0;
      if (rc !== 0 || this._trapCode() !== 0) return fail("bs_piano_set_knob failed", rc);
    }
    // 0-frame prime preserves committed normalized CC7/CC64/CC67 and snaps the gain smoother (no unmute pop).
    // Pending panic/ANO releases pedals on the next process(), so do not prime stale pedal-down into nh.
    const clearPedals = this.panicPending || this.anoPending;
    this._refreshViews();
    this._writeEvent(0, 0, EV_CC, 7, 0, EV_FLAG_FLOAT, this.cc[7]);
    this._writeEvent(1, 0, EV_CC, 64, 0, EV_FLAG_FLOAT, clearPedals ? 0 : this.cc[64]);
    this._writeEvent(2, 0, EV_CC, 67, 0, EV_FLAG_FLOAT, clearPedals ? 0 : this.cc[67]);
    rc = this.ex.bs_piano_process(nh, this.evPtr, 3, this.lPtr, 0, this.rPtr, 0, this.pkPtr) | 0;
    this._refreshViews();
    if (rc !== 0 || this._trapCode() !== 0) return fail("bs_piano_process prime failed", rc);

    if (this.handle !== 0n) this.ex.bs_piano_destroy(this.handle);
    this.handle = nh;
    this.cfg = next;
    this.faulted = false;
    this._rebaseAllocCounters();
  }

  _readHeapAllocs() {
    return typeof this.ex.bs_piano_heap_allocs === "function" ? this.ex.bs_piano_heap_allocs() : 0n;
  }

  _readBufferCopies() {
    return typeof this.ex.bs_piano_buffer_copies === "function" ? this.ex.bs_piano_buffer_copies() : 0n;
  }

  _rebaseAllocCounters() {
    this.allocBase = this._readHeapAllocs();
    this.copyBase = this._readBufferCopies();
  }

  _triggerPanic() {
    this._ringClear();
    this.panicPending = true;
    this.anoPending = false;
  }

  _triggerAnoRecovery() {
    // Discard queued NoteOns and pedal CCs in place so they cannot replay after the recovery AllNotesOff.
    const ring = this.ring;
    const head = this.ringHead;
    const len = this.ringLen;
    let keep = 0;
    for (let i = 0; i < len; i++) {
      const srcIdx = (head + i) % QUEUE_CAP;
      const ev = ring[srcIdx];
      if (!isNoteOn(ev) && !isPedalCc(ev)) {
        if (keep !== i) {
          const dstIdx = (head + keep) % QUEUE_CAP;
          const tmp = ring[dstIdx];
          ring[dstIdx] = ev;
          ring[srcIdx] = tmp;
        }
        keep++;
      }
    }
    this.ringLen = keep;
    this.anoPending = true;
  }

  _commitEvent(ev) {
    const kind = ev.kind;
    const d1 = ev.data1;
    if (kind === EV_CC) {
      if (d1 === 7 || d1 === 64 || d1 === 67) {
        this.cc[d1] = evNorm(ev);
      } else if (d1 === 120 || d1 === 123) {
        this.cc[64] = 0;
        this.cc[67] = 0;
      }
    } else if (kind === EV_ALL_NOTES_OFF || kind === EV_ALL_SOUND_OFF) {
      this.cc[64] = 0;
      this.cc[67] = 0;
    } else if (kind === EV_SET_GAIN_DB && ev.hasValue && Number.isFinite(ev.value)) {
      const v = ev.value;
      this.cfg.gainDb = v < -60 ? -60 : v > 24 ? 24 : v;
    } else if (kind === EV_SET_VEL_CURVE && ev.hasValue && Number.isFinite(ev.value) && ev.value > 0) {
      const v = ev.value;
      this.cfg.velCurve = v < 0.25 ? 0.25 : v > 4 ? 4 : v;
    } else if (kind === EV_SET_ROOM_MIX && ev.hasValue && Number.isFinite(ev.value)) {
      const v = ev.value;
      this.cfg.roomMix = v < 0 ? 0 : v > 1 ? 1 : v;
    } else if (kind === EV_SET_KNOB && d1 < 16 && ev.hasValue && Number.isFinite(ev.value)) {
      this.cfg.knobs[d1] = ev.value;
    }
  }

  _commitBatch(nev, maxOff) {
    const batch = this.batch;
    // Stable insertion sort by clamped uint32 offset, matching engine_rt.blood.
    for (let i = 1; i < nev; i++) {
      const key = batch[i];
      const ko = clampOff(key.offset, maxOff);
      let j = i;
      while (j > 0 && clampOff(batch[j - 1].offset, maxOff) > ko) {
        batch[j] = batch[j - 1];
        j--;
      }
      batch[j] = key;
    }
    for (let i = 0; i < nev; i++) {
      this._commitEvent(batch[i]);
    }
  }

  _enqueue(msg) {
    const offset = (msg.offset || 0) >>> 0;
    const kind = (msg.kind || 0) & 0xff;
    const data1 = (msg.data1 || 0) & 0xff;
    const data2 = (msg.data2 || 0) & 0xff;
    const flags = (msg.flags || 0) & 0xff;
    const hasValue = msg.value !== undefined;
    const value = hasValue ? Number(msg.value) : 0;

    if (kind === EV_ALL_SOUND_OFF || (kind === EV_CC && data1 === 120)) {
      this._triggerPanic();
      return;
    }
    if (!isPriorityFields(kind, data1, data2, flags, value, hasValue)) {
      if (this.ringLen < ORD_CAP) {
        this._ringPush(offset, kind, data1, data2, flags, value, hasValue);
      } else {
        this.dropped++;
      }
      return;
    }
    if (this.ringLen < QUEUE_CAP) {
      this._ringPush(offset, kind, data1, data2, flags, value, hasValue);
      return;
    }
    // Ring is full: evict oldest NoteOn (else oldest non-priority event) to protect releases/pedals.
    const ring = this.ring;
    const head = this.ringHead;
    const len = this.ringLen;
    let victim = -1;
    for (let i = 0; i < len; i++) {
      if (isNoteOn(ring[(head + i) % QUEUE_CAP])) { victim = i; break; }
    }
    if (victim < 0) {
      for (let i = 0; i < len; i++) {
        if (!isPriority(ring[(head + i) % QUEUE_CAP])) { victim = i; break; }
      }
    }
    if (victim >= 0) {
      this._ringRemoveAt(victim);
      this.dropped++;
      this._ringPush(offset, kind, data1, data2, flags, value, hasValue);
    } else {
      // Every queued slot is already a priority event; schedule AllNotesOff recovery.
      this.dropped++;
      this._triggerAnoRecovery();
    }
  }

  _dispose() {
    this.alive = false;
    this._ringClear();
    this._resetInstance();
  }

  _onMessage(msg) {
    if (!msg || !this.alive) return;
    if (msg.type === "init") this._init(msg);
    else if (msg.type === "switch") this._switch(msg);
    else if (msg.type === "panic") this._triggerPanic();
    else if (msg.type === "dispose") this._dispose();
    else if (msg.type === "event") this._enqueue(msg);
  }

  process(_inputs, outputs) {
    if (!this.alive) return false;
    const out = outputs[0];
    if (!out || out.length === 0) return true;
    const outL = out[0];
    const outR = out.length > 1 ? out[1] : null;
    const frames = outL.length;
    if (!this.ex || this.handle === 0n || this.faulted || frames > QUANTUM) {
      outL.fill(0);
      if (outR) outR.fill(0);
      return true;
    }
    this._refreshViews();
    const batch = this.batch;
    const maxOff = frames > 0 ? frames - 1 : 0;
    let nev = 0;
    if (this.panicPending) {
      setSlot(batch[nev], 0, EV_ALL_SOUND_OFF, 0, 0, 0, 0, false);
      this._writeEvent(nev++, 0, EV_ALL_SOUND_OFF, 0, 0, 0, 0);
      this.panicPending = false;
      this.anoPending = false;
    } else if (this.anoPending) {
      setSlot(batch[nev], 0, EV_ALL_NOTES_OFF, 0, 0, 0, 0, false);
      this._writeEvent(nev++, 0, EV_ALL_NOTES_OFF, 0, 0, 0, 0);
      this.anoPending = false;
    }
    const ring = this.ring;
    while (this.ringLen > 0 && nev < MAX_EVENTS) {
      const ev = ring[this.ringHead];
      this.ringHead = (this.ringHead + 1) % QUEUE_CAP;
      this.ringLen--;
      copySlot(batch[nev], ev);
      this._writeEvent(nev++, ev.offset, ev.kind, ev.data1, ev.data2, ev.flags, ev.value);
    }

    const hasPerf = typeof globalThis.performance !== "undefined" && typeof globalThis.performance.now === "function";
    const t0 = hasPerf ? globalThis.performance.now() : Date.now();
    let rc = 0;
    try {
      rc = this.ex.bs_piano_process(this.handle, this.evPtr, nev, this.lPtr, frames, this.rPtr, frames, this.pkPtr);
    } catch (err) {
      this.faulted = true;
      outL.fill(0);
      if (outR) outR.fill(0);
      this.port.postMessage({ type: "error", reason: String(err), trap: this._trapCode() });
      return true;
    }
    const rawDt = (hasPerf ? globalThis.performance.now() : Date.now()) - t0;
    const dt = rawDt > 0 ? rawDt : 0;
    this._refreshViews();
    const trap = this._trapCode();
    if (rc !== 0 || trap !== 0) {
      this.faulted = true;
      outL.fill(0);
      if (outR) outR.fill(0);
      this.port.postMessage({ type: "error", reason: "bs_piano_process failed", code: rc, trap });
      return true;
    }
    if (nev > 0) this._commitBatch(nev, maxOff);
    outL.set(frames === QUANTUM ? this.lView : this.lView.subarray(0, frames));
    if (outR) outR.set(frames === QUANTUM ? this.rView : this.rView.subarray(0, frames));
    const pk = this.pkView[0];
    if (pk > this.peakHold) this.peakHold = pk;
    this.cpuSumMs += dt;
    if (++this.blocks >= this.reportEvery) {
      const budgetMs = (1000 * frames * this.blocks) / sampleRate;
      const m = this.meterMsg;
      m.peak = this.peakHold;
      m.cpuPct = budgetMs > 0 ? (100 * this.cpuSumMs) / budgetMs : 0;
      m.dropped = this.dropped;
      m.heapAllocs = typeof this.ex.bs_piano_heap_allocs === "function" ? Number(this.ex.bs_piano_heap_allocs() - this.allocBase) : null;
      m.bufferCopies = typeof this.ex.bs_piano_buffer_copies === "function" ? Number(this.ex.bs_piano_buffer_copies() - this.copyBase) : null;
      this.port.postMessage(m);
      this.peakHold = 0;
      this.cpuSumMs = 0;
      this.blocks = 0;
    }
    return true;
  }
}

registerProcessor("blood-piano-processor", BloodPianoProcessor);
