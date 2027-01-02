# `live/`: `blood-piano` Live MIDI Piano Host & `wasm32` AudioWorklet

A low-latency, live-MIDI piano host and freestanding WebAudio `AudioWorklet` built on `sounds` while keeping `pkg/sounds` 100% pure Blood (`caps: []`, zero FFI, zero `unsafe`).

- **`live/package.blood`, `live/engine.blood`, `live/engine_rt.blood`, `live/abi.blood`** (`namespace sounds.live`, `caps: []`): wraps all 7 procedural pianos in `Stream<Resampled<LegacyKeyed<P>>>` plus optional zero-latency measured-IR stereo convolution (`StereoConvolver` + `load_measured_ir`), continuous half-pedaling, strike-counted sostenuto (preserving deferred release velocity and capping per-key outstanding strikes at 8), una corda, sample-accurate smoothed output controls (CC7, gain, measured-IR `room_mix`), coalesced CC120/CC123 handling, pre-convolver non-finite sample sanitization, and a stereo-linked zero-lookahead safety soft limiter (`-3 dBFS` knee, asymptotically approaching `-0.5 dBFS` / `~0.944061` on **sample peaks**; finite `f32` precision can reach the ceiling, and it does not bound inter-sample true peaks). Instances live in `std.hot` behind an opaque `u64` handle (`try_box_new_shared_with_key` + atomic `try_box_lease` / infallible `box_restore`, and `box_retire` in `destroy`, wrapping a 1-element `Vec<PianoEngine>` so only the 24-byte header moves and owned storage is never dropped on the DSP thread). `STATUS_FAULT` (`-4`) is reserved for permanently latched host-reported runtime traps, and `bs_piano_destroy` distinguishes `STATUS_BUSY` (`-2`) from `STATUS_INVALID` (`-1`). Zero `std.Unsafe`, zero mutexes, zero heap allocations or buffer copies in `bs_piano_process`.
- **`live/engine_tests.blood`, `live/close_grand_tests.blood`, `live/room_ir_tests.blood`, `live/priority_tests.blood`**: 28 pure-Blood unit tests covering all 7 models, 44.1/48/88.2/96 kHz, 0-alloc/0-copy warm C ABI processing, `STATUS_BUSY`/`STATUS_INVALID` handle lease paths, CC64 half-pedal, CC66 sostenuto (including re-strikes, pedal-up while held, and deferred release velocity), per-key 8-strike cap, CC120 and actual CC123 (including clearing `sost_down`/`sost_latched` and restoring touched knobs across panic resets), 256x CC120/CC123 burst coalescing, sorted-vs-unsorted equivalence, sample-accurate CC7 offset and 0-frame mute priming, 80-voice stealing, all 8 wet-minus-dry measured-IR rooms, oversize slices, `>256` event priority, and pre-convolver NaN/Inf sanitization.
- **`live/macos/{dsp_host.h,ring.h,host_common.{h,c},dsp_worker.c,blood_piano.c,cli.c,selftest.c,bench.c,Makefile}`**: warning-free C11 (`-Wall -Wextra -Werror`) CoreAudio/CoreMIDI host. Uses an **owned, pre-registered `THREAD_TIME_CONSTRAINT_POLICY` DSP worker thread** (started and warmed with 1 silent block before `AudioOutputUnitStart`) feeding CoreAudio's IO callback through a lock-free SPSC planar stereo ring buffer (`max(4 * buf, 4096)` frames, 1-block-ahead target). CoreAudio's IO callback **never** enters Blood, **never** touches Blood TLS, **never** allocates (0 `malloc`/`free` calls from callback #1 onward), and **never** locks; it validates `ioData`, pops frames (zero-filling and setting `kAudioUnitRenderAction_OutputIsSilence` on underrun/invalid layout), and wakes the DSP worker via Mach `semaphore_signal`. Also includes modern `kMIDIProtocol_1_0` UMP callbacks, `MIDIUniqueID`-tracked rescans (sending All Notes Off when a source disappears), three SPSC event rings with priority-reserved slots and fair per-source draining, a 256-event timestamp-ordered future-MIDI queue (wide 128-bit Mach-tick conversion, clamped to 2 s), out-of-band atomic panic/AllNotesOff/drop-recovery, acknowledged handle swaps via a retired-handle SPSC ring (retrying `STATUS_BUSY`, never discarding failed drops), strict CLI parsing, and full `termios` restoration across `SIGINT`/`SIGTERM`/`SIGQUIT`/`SIGHUP`/`SIGPIPE`/`SIGTSTP`.
- **`live/macos/app/`** (`Blood Piano.app`, `anomaly.blood-piano`): standalone native macOS AppKit/Swift + C11 GUI around `libbs_piano.a` and `dsp_worker.c`, built with `clang` and `swiftc` (`make -C live/macos/app`, no Xcode project, procedural icon via `icon/make_icon.swift`). Starts CoreAudio lazily on first key, MIDI note, or audio toggle, honors `BLOOD_SOUND_SILENT=1`, and ships a 79-check silent `--selftest`. See [live/macos/app/README.md](macos/app/README.md).
- **`live/web/piano_worklet.js`**: zero-dependency `AudioWorkletProcessor` (`blood-piano-processor`) for the freestanding `wasm32-unknown-unknown` build (`bs_piano.wasm`, 0 imports, 15 exports).
- **`live/web/piano_worklet_test.mjs`**: zero-dependency silent replay gate (Node.js 18+ or Bun, no audio device) verifying 0 imports, 15 exports, silent MIDI replay, zero heap allocations/buffer copies, CC67 priority admission and eviction, full-queue eviction with no `NoteOn` available (both non-priority fallback and priority-only All Notes Off recovery), meter accumulator reset on `init`, meter message reuse, all 10 rooms (`0..9`), and out-of-range room `10` rejection.

## Build

### macOS arm64

From the repository root (with `"live"` in `workspace.blood`):

```sh
make -C live/macos
```

`Makefile` always delegates `blood-lib` to `blood build` (which is incremental) so changes in `pkg/sounds`, `workspace.blood`, and `live/*.blood` are never stale. `--rt-prefix bs_rt` hides Blood runtime internals inside `libbs_piano.a`, exporting only the 10 `bs_piano_*` and 5 `bs_rt_*` symbols.

Local `make -C live/macos/app` builds sign `Blood Piano.app` ad hoc (`SIGN=-`) for development and verify with `codesign --verify --deep --strict`. For distribution outside a local machine, pass a Developer ID Application identity via `SIGN=...`, enable the hardened runtime (`--options runtime --timestamp`), and notarize/staple with `xcrun notarytool`.

### `wasm32` (`AudioWorklet`)

```sh
blood build sounds.live --release --opt 3 \
  --target wasm32-unknown-unknown --emit cdylib \
  --wasm-stack-size 4194304 -o target/live/bs_piano.wasm
node live/web/piano_worklet_test.mjs target/live/bs_piano.wasm
```

Running `./scripts/sounds live-wasm` with its default output path also copies `LICENSE` and `THIRD-PARTY-NOTICES.md` into `target/live/` beside `bs_piano.wasm` (and `make -C live/macos/app` copies both into `Blood Piano.app/Contents/Resources/`). If you pass a custom `out.wasm` path or redistribute `bs_piano.wasm`, `libbs_piano.a`, or `Blood Piano.app`, ship both notice files with it because the engine embeds CC BY tables and measured room IRs.

In the browser, serve `bs_piano.wasm` beside [piano_worklet.js](web/piano_worklet.js) and start it from a click or key press:

```js
const ctx = new AudioContext();
await ctx.audioWorklet.addModule("piano_worklet.js");
const piano = new AudioWorkletNode(ctx, "blood-piano-processor", {
  numberOfInputs: 0,
  outputChannelCount: [2],
});
piano.connect(ctx.destination);

piano.port.onmessage = ({ data }) => {
  // kind 1 is note on, data1 is the MIDI key, data2 is the velocity
  if (data.type === "ready") piano.port.postMessage({ type: "event", kind: 1, data1: 60, data2: 96 });
};
const wasmBytes = await (await fetch("bs_piano.wasm")).arrayBuffer();
piano.port.postMessage({ type: "init", wasmBytes, model: 0 }); // model 0 is jazz_grand
```

## Usage

```sh
# List CoreMIDI sources and CoreAudio output devices (silent)
./target/live/blood-piano --list

# Play live (defaults: jazz_grand, jazz_club, builtin room, 128-frame buffer)
./target/live/blood-piano
./target/live/blood-piano --piano felt_upright --preset felt_intimate --buffer 64
./target/live/blood-piano --piano jazz_grand --room maida_vale --room-mix 0.22 --buffer 256
./target/live/blood-piano --knob felt=0.4 --knob tuning_hz=442 --vel-curve soft --gain -3.5

# Silent verification, latency benchmark, and offline 24-bit WAV render
./target/live/blood-piano --selftest
./target/live/blood-piano --bench
./target/live/blood-piano --render-wav demo.wav
```

Set `BLOOD_SOUND_SILENT=1` to make live playback refuse cleanly with exit code `2` (never calls `AudioOutputUnitStart`). All numeric flags are strictly validated and option tokens (`--*`, `-h`) are rejected as flag values, so malformed commands such as `--gain --selftest` or `--midi --list` exit `2` as usage errors without entering live playback.

### Latency & Sample Rates

Because the owned DSP worker stays 1 block ahead of CoreAudio's IO callback, **total software latency is `IO + 1-block DSP`** (plus hardware/driver latency):

- `--buffer 64` @ 48 kHz: `1.33 ms IO + 1.33 ms DSP = 2.67 ms`
- `--buffer 128` @ 48 kHz (default): `2.67 ms IO + 2.67 ms DSP = 5.33 ms`
- `--buffer 256` @ 48 kHz: `5.33 ms IO + 5.33 ms DSP = 10.67 ms`

The 1-block-ahead ring also absorbs `StereoConvolver`'s periodic 512-frame FFT boundary.

At 48 kHz, `Resampled` runs in exact zero-latency passthrough with sample-accurate event placement. At other hardware rates (44.1, 88.2, 96 kHz), it uses the 32-tap, 256-phase windowed-sinc adapter (`+0.33 ms` filter delay); because `Resampled` produces inner 48 kHz audio in 8-frame chunks, incoming event timing at non-48 kHz rates is quantized to that 8-frame inner granularity (`~0.17 ms`). Measured-IR rooms (`maida_vale`, `st_margarets`, `guildhall`, `heslington`, `york_minster`, `lady_chapel`, `dixon_studio`, `hamilton_mausoleum`) run `load_measured_ir` (52 Hz mid / 160 Hz side HPF, `10*log10(48000/rate)` wet-gain compensation) through `StereoConvolver` (`block_size = 512`) in parallel with the dry stereo piano.

### CLI Flags

| Flag | Default | Values |
|---|---|---|
| `--piano` | `jazz_grand` | `jazz_grand`, `felt_upright`, `modal_grand`, `waveguide_grand`, `rhodes_mk1`, `wurlitzer_200`, `close_grand` |
| `--preset` | `jazz_club` | `nominal`, `jazz_club`, `concert`, `felt_intimate`, `felt_midnight`, `giant_20ft`, `suitcase`, `jazz_rhodes`, `wurli_vibrato` |
| `--room` | `builtin` | `dry`, `builtin`, `maida_vale`, `st_margarets`, `guildhall`, `heslington`, `york_minster`, `lady_chapel`, `dixon_studio`, `hamilton_mausoleum` |
| `--room-mix` | preset / `0.18` | `0.0..1.0` (overrides preset `room_mix` for `builtin` or wet send for measured IRs) |
| `--buffer` | `128` | `16..4096` frames (requests `kAudioDevicePropertyBufferFrameSize`; never mutates hardware sample rate) |
| `--gain` | `0` | `-60..+24` dB (`-60` mutes) |
| `--vel-curve` | `1.0` | `soft` (`0.65`), `normal` (`1.0`), `hard` (`1.5`), or exponent `0.25..4.0` |
| `--knob` | none | `name=val` or `piano.name=val` (repeatable) |
| `--midi` | all | CoreMIDI source index or case-insensitive substring |
| `--device` | system default | CoreAudio output device index or case-insensitive substring |
| `--channel` | `all` | `1..16` or `all` |
| `--no-tty` | off | Disable interactive terminal keys and status line |

### Interactive Terminal Keys

- `1`–`7`: switch piano model (built on main thread, swapped at a DSP block boundary with a ~5 ms de-step/fade-in; **ends currently ringing notes** while preserving `CC7`, `gain`, `vel_curve`, `CC64`, `CC67`, `CC1`, `CC74`, and all 16 `piano.*` knob overrides so a muted piano never unmutes)
- `r`: cycle room mode (`dry` -> `builtin` -> `maida_vale` -> `st_margarets` -> `guildhall` -> `heslington` -> `york_minster` -> `lady_chapel` -> `dixon_studio` -> `hamilton_mausoleum`; same state-preserving swap semantics)
- `[` / `]`: master gain `-1.5` / `+1.5` dB
- `p`: panic (out-of-band atomic All Sound Off; cannot be dropped by a flooded MIDI ring)
- `a w s e d f t g y h u j k`: 1-octave QWERTY preview (auto-releases after 450 ms; auto-repeat extends the deadline without emitting duplicate `NoteOn`s); `z` / `x`: octave down/up
- `q`: quit (restores `termios`)

## MIDI Map

| Message | Behavior |
|---|---|
| Note On (`0x9n`) | Accepts MIDI `0..127` (**sounding range is 88 keys, MIDI `21..108` / A0–C8**; keys outside `21..108` are ignored by the instruments). Velocity `1..127` shaped by `vel^gamma`; velocity `0` acts as Note Off. Per-key outstanding strikes are capped at 8. |
| Note Off (`0x8n`) | MIDI `0..127`, release velocity `0..127` (preserved across sostenuto-deferred releases) |
| CC 1 (Mod Wheel) | `piano.felt` on acoustic pianos; `piano.tremolo_depth` on `rhodes_mk1` / `wurlitzer_200` |
| CC 7 (Volume) | Sample-accurate smoothed master volume (`(v/127)^2`, 10 ms one-pole; snapped on 0-frame pre-swap prime) |
| CC 64 (Sustain) | Continuous `0..127` → `0.0..1.0` (half-pedaling) |
| CC 66 (Sostenuto) | `>= 64` latches currently held keys only; `< 64` releases latched unheld keys with balanced `NoteOff` counts and preserved release velocity (re-strikes still physically held remain sounding until lifted) |
| CC 67 (Una Corda) | Continuous `0..127` → `0.0..1.0` soft pedal |
| CC 74 (Brightness) | `piano.hammer_hardness` (`0.0..1.0`) |
| CC 120 (All Sound Off) | Out-of-band immediate silence (coalesced to at most 1 stream/convolver reset per block; restores touched knobs) |
| CC 123 (All Notes Off) | Out-of-band natural release of pedals and held/latched notes (coalesced when already idle) |
| Program Change `0..6` | Routed through the timestamped event path (fires only when due, latest due offset wins, obeys panic epoch cutoffs) and requests async off-RT model construction on the main thread (`0=jazz_grand` … `6=close_grand`). Because construction is async off-RT, the swap takes effect at the next DSP block boundary after build completes, ending ringing notes without re-striking and priming exact DSP-applied controller/pedal/knob state (0-frame, 0-alloc) |

## 16 `piano.*` Knobs

| Index | Name | Range | Nominal |
|---:|---|---:|---:|
| 0 | `hammer_hardness` | `0.0..1.0` | `0.5` |
| 1 | `felt` | `0.0..1.0` | `0.0` |
| 2 | `lid` | `0.0..1.0` | `1.0` |
| 3 | `body` | `0.0..1.0` | `0.5` |
| 4 | `unison_detune` | `0.0..1.2` | `0.5` |
| 5 | `inharmonicity` | `0.0..3.0` | `1.0` |
| 6 | `string_length` | `0.3..4.0` | `1.0` |
| 7 | `age_wear` | `0.0..1.0` | `0.0` |
| 8 | `mech_noise` | `0.0..1.0` | `0.5` |
| 9 | `sympathetic` | `0.0..1.2` | `0.5` |
| 10 | `stereo_width` | `0.0..1.5` | `1.0` |
| 11 | `room_mix` | `0.0..0.85` (`0..1` for IR) | `0.0` |
| 12 | `drive` | `0.0..1.0` | `0.0` |
| 13 | `tremolo_depth` | `0.0..1.0` | `0.0` |
| 14 | `tremolo_hz` | `0.2..14.0` Hz | `4.2` |
| 15 | `tuning_hz` | `300.0..600.0` Hz | `440.0` |

## Real-Time Allocation & Measured Latency (Apple Silicon, arm64)

- **Allocations (`--selftest`):** verified with a `malloc_logger` transient hook (catches `malloc`+`free` pairs, self-checked with `calls=2`), `malloc_zone_statistics`, and `bs_piano_heap_allocs()`/`bs_piano_buffer_copies()`. The simulated CoreAudio IO thread records **`0` `malloc`/`free` calls from callback #1 onward** (never registers Blood TLS). The owned, pre-registered DSP worker records **`0` `malloc`/`free` calls, `0` `heap_allocs`, and `0` `buffer_copies`** after warmup across all 7 models, 44.1/48/96 kHz, measured-IR FFT boundaries, CC bursts, panic, 80-voice stealing, and 30 rapid handle swaps (`created=31 destroyed=31 acked=30 errs=0`).
- **Measured `--bench` results** (paced `THREAD_TIME_CONSTRAINT_POLICY` pthread, `--release --opt 3`, `0` CPU and `0` wall-clock overruns across all 30 rows):

| Model | Room | Rate / Buf | Load | Deadline | p50 / max (CPU) | max% | Overruns (CPU / wall) |
|---|---|---:|---|---:|---:|---:|---:|
| `jazz_grand` | `dry` | 48k / 64 | `8v_chord` | 1333 µs | 72 / 131 µs | 9.8% | 0/120 / 0 |
| `jazz_grand` | `dry` | 48k / 64 | `64v_steal` | 1333 µs | 417 / 1239 µs | 92.9% | 0/120 / 0 |
| `jazz_grand` | `builtin` | 48k / 64 | `64v_steal` | 1333 µs | 1002 / 1192 µs | 89.4% | 0/120 / 0 |
| `jazz_grand` | `builtin` | 48k / 128 | `8v_chord` | 2667 µs | 353 / 377 µs | 14.1% | 0/96 / 0 |
| `jazz_grand` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 1931 / 2209 µs | 82.8% | 0/96 / 0 |
| `jazz_grand` | `builtin` | 48k / 256 | `64v_steal` | 5333 µs | 3876 / 4129 µs | 77.4% | 0/64 / 0 |
| `jazz_grand` | `maida_vale` | 48k / 128 | `64v_steal` | 2667 µs | 1892 / 2538 µs | 95.2% | 0/96 / 0 |
| `jazz_grand` | `maida_vale` | 48k / 128 | `256x_cc120` | 2667 µs | 129 / 141 µs | 5.3% | 0/96 / 0 |
| `jazz_grand` | `maida_vale` | 48k / 128 | `256x_cc123` | 2667 µs | 376 / 848 µs | 31.8% | 0/96 / 0 |
| `jazz_grand` | `st_margarets` | 48k / 256 | `64v_steal` | 5333 µs | 3940 / 4922 µs | 92.3% | 0/64 / 0 |
| `jazz_grand` | `heslington` | 48k / 256 | `64v_steal` | 5333 µs | 4011 / 5111 µs | 95.8% | 0/64 / 0 |
| `felt_upright` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 703 / 818 µs | 30.7% | 0/96 / 0 |
| `modal_grand` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 784 / 936 µs | 35.1% | 0/96 / 0 |
| `waveguide_grand` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 670 / 984 µs | 36.9% | 0/96 / 0 |
| `rhodes_mk1` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 332 / 362 µs | 13.6% | 0/96 / 0 |
| `wurlitzer_200` | `builtin` | 48k / 128 | `64v_steal` | 2667 µs | 332 / 389 µs | 14.6% | 0/96 / 0 |
| `jazz_grand` | `builtin` | 44.1k / 128 | `64v_steal` | 2902 µs | 2140 / 2435 µs | 83.9% | 0/96 / 0 |
| `jazz_grand` | `builtin` | 96k / 128 | `64v_steal` | 1333 µs | 1054 / 1254 µs | 94.1% | 0/96 / 0 |

- **`wasm32` (`bs_piano.wasm`):** `3,419,949` bytes, `0` imports, `15` exports; all 7 models and all 10 rooms (`0..9`) at 48 kHz (plus `close_grand` at 44.1/48/96 kHz and measured-IR rooms `6..9` at 44.1/48/88.2/96 kHz) verified with `0` `heap_allocs` and `0` `buffer_copies`; silent `piano_worklet_test.mjs` covers `jazz_grand`, model switching, `close_grand` (model `6`), all 10 rooms (`0..9`), and room `10` rejection.
