# Architecture

`blood-sound` is a deterministic, offline-first audio synthesis, voice-processing, and scoring
workspace written in pure Blood (`0.0.30`). All DSP, verification, server, and CLI code is Blood
with zero `unsafe` and zero Python; `pkg/sounds*` remain 100% pure Blood with zero C FFI. The only
non-Blood files are `studio/web/` (HTML/CSS/JS and an `AudioWorklet` recorder),
`live/web/piano_worklet.js` (and its silent test `live/web/piano_worklet_test.mjs`), the C11 CoreAudio/CoreMIDI host and AppKit/Swift GUI in `live/macos/`
(the sole interactive audio/MIDI host), the thin C11/C++17/CMake DAW plugin wrappers in `plugins/`,
and the 15-line `scripts/sounds` bootstrap shim.

## Workspace Members

In Blood, a workspace member listed in another member's `deps` cannot `provide { std.sys.Host }` in
`main`. The 11-member workspace therefore separates four `main`-free library packages under `pkg/` (none
may wire a live host `provide`) from seven strict leaf members that own binary or C ABI entry points:

| Member | Package | `caps` | Deps | Role |
| --- | --- | --- | --- | --- |
| `pkg/sounds` | `sounds` | `[]` | none | Runtime DSP, instruments, foley, voice suite, score DSL, pure WAV codecs |
| `pkg/sounds/io` | `sounds.io` | `[.Fs]` | `sounds` | Filesystem WAV read/write, score bounce-to-WAV, kit-directory loader |
| `pkg/sounds/verify` | `sounds.verify` | `[]` | `sounds` | QA, perceptual scoring, offline fitters, Pareto ratchet, PNG sheets |
| `pkg/sounds/stage` | `sounds.stage` | `[.Fs, .Stdio, .Env, .Scheduler]` | `sounds`, `io`, `verify` | Shared offline I/O, mastering, band stage, 50 charts, phrases, patches, harnesses |
| `cli` | `sounds_cli` | host (no net) | `sounds`, `io`, `verify`, `stage` | User-facing CLIs: `lab`, `band`, `ab_pack` |
| `examples` | `sounds_examples` | host (no net) | `sounds`, `io`, `verify`, `stage` | Runnable offline showcases (`scores/`, `pianos/`, `sfx/`) |
| `labs` | `sounds_labs` | host (no net) | `sounds`, `io`, `verify`, `stage` | Offline fitting, calibration, and scoring CLIs |
| `live` | `sounds.live` | `[]` (`ffi:` exports) | `sounds` | Zero-alloc, zero-`unsafe` C ABI live piano engine (7 `KeyedInstrument` pianos), `live/macos/` (`blood-piano` and `Blood Piano.app`), and `live/web/` |
| `plugins` | `sounds.plugins` | `[]` (`ffi:` exports) | `sounds` | Zero-alloc, zero-`unsafe` C ABI DAW plugin suite (217 plugins: CLAP, VST3, AUv2, LV2) |
| `studio` | `sounds_studio` | host + net + proc | `sounds`, `io`, `verify` | Local HTTP/1.1 server, job queue, CLI, and `studio/web/` |
| `tools/sounds_ctl` | `sounds_ctl` | fs/stdio/clock/env/proc | none | Workspace gate (`guards`, `guards_code`, `lex`, `help`), DAG checker, `pkg-smoke`, and runner behind `scripts/sounds` |

## Strict Prefix-Compile DAG (`pkg/sounds`)

`pkg/sounds` keeps a single flat `namespace sounds` with shallow internal subfolders (at most one
level inside each batch) and a strict 7-batch prefix-compile order, tests included:

```text
core < dsp < phys < synth < voice < score < tests
```

`./scripts/sounds dag` enforces this in two ways: it checks `blood map pkg/sounds --deps` for
backward edges (mapping subfolders to their owning batch and ignoring nested packages
`pkg/sounds/io`, `pkg/sounds/verify`, and `pkg/sounds/stage`), and it stages and compiles every prefix `core`,
`core < dsp`, ..., `core < ... < score` in isolation.

- **`core/`**: `AudioBuffer`, WAV codec (16-bit TPDF and 24-bit PCM), `SampleRate`, planar 64-frame
  `StereoBlock`, `ProcessContext`, `Timeline`/`Event`/`Gesture`, `ScalarTrack`/`PointTrack`
  automation curves, `ParamTable` and `Preset` morphing, `fast_math` (including exact per-sample
  `fast_exp`), FFT, `BeatGrid`, and harmony primitives.
- **`dsp/`**: rate-aware filter/delay/K-weight cells (`cells.blood`), `Slot<F>` and typed-pool
  `Chain` (200 wired effect processors: 189 compact 64-byte `Fx` variants plus 11 `FxExt`-only variants across `chain.blood`, `chain_core.blood`, `chain_ext.blood`, `chain_ext_b.blood`, and `chain_wave3.blood`..`chain_wave17.blood`, plus `fx_registry.blood`, 36 curated `FxRackPreset`s in `fx_racks.blood` / `fx_racks_ext.blood`, and 10 standalone Wave-17 stereo effects in `fx/`),
  `ModMatrix`, `MixerGraph` (with PDC), `fx/` (EQ, dynamic/linear-phase EQ, dynamics, multiband,
  saturation, modulation, delays, reverbs, IR reverb, pitch/formant/subharmonic, pedalboard, `Amp`,
  studio bus FX, plate/chamber and spring reverbs, analog tape, streaming vocal/audio-repair, spectral, spatial, and mastering FX), oscillators, filters, saturation,
  `Convolver`/`StereoConvolver`, `room/` (`Room3d`, hybrid room, stage capture, 32-line FDN, early
  scattering, measured IR loader), `data/` (8 embedded CC-BY room IRs and 9 short 42.7 ms speaker-cabinet IRs), `MicPreamp`, `TapeMachine`, and
  the 64-frame `Studio` console (`console.blood`, `kernel.blood`, `events.blood`, `riser.blood`).
- **`phys/`**: 48 kHz physical-modeling primitives, `Soundboard2D`, `SympatheticBank`,
  `KeyedInstrument`, `piano/` (`WaveguideGrand`, `ModalGrand`, `CloseGrand`, `FeltUpright`,
  64-voice `JazzGrand`), `electric/` (`RhodesMk1`, `Wurlitzer200`), `foley/` (`MechKeyboard`, `WhooshSynth`,
  `TactileSynth`, 42 rate-aware procedural SFX engines covering explosions, impacts, shatter, liquids,
  footsteps, cloth, mechanical, ambience, body, fire, weather, combat, fauna, vehicles, props, sci-fi,
  cinema, arcane, workshop, household, earth elements, crowd, sports, suspense, retro tech, transit,
  pyro, medieval, winter and ice, wildlife, kitchen, ocean, creature, demolition, clockwork,
  stationery, electrical, tabletop, signals, laboratory, and steam works, close-mic foley
  engines, and the 337-preset `sfx_catalog` / `sfx_catalog_ext.blood`), and `data/` (generated parametric tables).
- **`synth/`**: sample-rate-aware composable synthesis (260 catalog instruments across 11 families,
  defaulting to `EngineGen.Studio` with `EngineGen.Classic` for `0.1.0` A/B), `exciter/`,
  `horn/` (H+N+T v4 engine with bandwidth-enhanced partials, OU liveness, `HornFir`, dedicated
  Harmon table support, and `HarmonCavity`), `low_brass.blood`, `woodwinds.blood`, `bowed.blood`,
  and shared `wind_polish.blood`, `reeds/` (64-harmonic `Accordion`, `BarrelOrgan`, `PipeOrgan`,
  the `Bagpipe` with its chanter and drones on one bag, and shared frame-counted `RdRamp`), `drum/` (24-voice `DrumKit`, 41 `DrumPiece`s, 26 styles,
  shared nonlinear cymbal plates, 2-hand 2D wire-brush snare), `bass/` (4-string 192-partial
  `UprightBass`, `DoubleBass`, `ElectricBass`), `keys/` (concert keys, organs, and rotary cabinet),
  `bowed/`, `mallet/`, `pluck/`, `wind/` (promoted studio acoustic engines), `guitar/` (17
  electric, specialty acoustic, and world plucked-string engines, all wired),
  `luthier/` (8 acoustic and electric luthier guitars), `studio_keys/` (8 studio basses and specialty
  keyboards), `world/` (8 engines; 6 wired, `tabla` and `steelpan` standalone), `orch/` (8 wired),
  `folk/` (8 wired), `heritage/` (8 engines; 7 wired, `glass_armonica` standalone), `atlas/` (8 engines;
  7 wired, `gamelan` standalone), `horizon/` (8 engines; 7 wired, `musical_saw` standalone),
  `solstice/` (8 engines; 6 wired, `jaw_harp` and `berimbau` standalone), `meridian/` (8 engines;
  6 wired, `angklung` and `cuica` standalone), `equinox/` (8 engines; 7 wired, `ney` standalone),
  `nocturne/` (8 wired), `cadence/` (8 engines; 6 wired, `pandeiro` and `flexatone` standalone), `percussion/` (standalone `Blackwater`,
  `Fault`, and `Shear` engines plus `Chassis` resonator), `poly/` (16 curated `AnalogPoly`, `FmSynth`, `WavetableSynth`,
  `WestCoastSynth`, and `AnalogDrumSynth` entries plus `Arpeggiator`), `modern/` (16 vintage and
  modern polyphonic synth entries across 5 engines), `experimental/` (16 granular, chiptune, modal,
  and extended Karplus-Strong entries across 4 engines), `texture/` (18 cinema, modal, and friction
  texture synths), `vocal/` (glottis, vocal tract, 36,000-word CMUdict G2P and talker speech, `WorldVocoder`,
  hybrid `SP6D`/`SP7C`/`SP8G` speech and `sing_text`, parametric `voc_table.blood` codec,
  `StudioChoir`/`StudioSinger`/`StudioWhisper`/`StudioThroat`, `VocalPackVoice` [8 wired,
  `solo_mezzo` standalone], and optional `BSVP` v1 voice-pack runtime with no bundled weights),
  `data/` (generated parametric tables, 7 fitted vocal banks, `sp_voice_{m,f}*.blood` speech tables,
  packed G2P lexicon, and Harmon mute FIR), `Tanpura`, `Mandolin`, `Harpsichord`,
  `ChamberStrings`, `MusicBox`, `bells.blood`, `plucked.blood`, `TonewheelOrgan`, `BrassSection`,
  `Resampled<P>`, `catalog.blood`, and `catalog_ext.blood`.
- **`voice/`**: COLA STFT/ISTFT, zero-phase `f64` filtering, LPC/LSAR gap interpolation, voice
  repair (`clean_voice`, 16 `CleanPreset`s, `voice_diagnose`, `natural_deess`, `wet_mouth_declick`, `dialogue_dereverb`, `adaptive_dehum`, `room_tone_fill`, and offline latency-compensated `repair_suite.blood`), pitch tracking and voice mods (`mod_voice`, 20
  `ModPreset`s, 24-band ERB vocoder), melody/key/beat transcription, and speech prosody extraction
  with monotonic-DP word alignment.
- **`score/`**: typed cue specs (`BoomSpec`, `BraamSpec`, `ReeseSpec`, `GlassSpec`, `SwellCue`,
  `DrumSpec`, `ModalSpec`), strict cell-ladder step DSL (`Score.lint`), `KitBank.procedural()`, `Score.play` and `Score.audio`,
  `BeatClock`/`Motif`/`Piece` automation DSL with typed rigs and `HornPlayer`, `synth_render`,
  `CueSheet` (`render_cue_sheet`, `render_cue_sheet_with_voice_pack`, `SyncReport`), `Score.speak_pack`, 128-program GM Standard MIDI File renderer (`render_midi_bytes`, `render_midi_file`), `sketch_song` (11 moods), and `speech/` (`groove`, `harmony`, `horns`).
- **`tests/`**: `Batch "tests"` (`marks: [.Test, .Leaf]`), covering laws, sub-block bit-identity,
  multi-rate parity, and warm-bounce zero-allocation checks.

## Zero-Allocation 64-Frame Kernel

- Control updates run on fixed `QUANTUM = 64`-frame boundaries.
- `Studio.render_block`, `Stream.process`, `Stream.process_from`, and DSP inner loops carry
  `@budget(max_heap_allocs: 0)`. Warm-bounce tests assert `heap_allocs() == 0` (and
  `buffer_copies() == 0` on `Stream`).
- Work that allocates (such as pre-rendering reverse swells) runs before the kernel in
  `Studio.set_events` or `prepare`.
- `Stream` splits arbitrary host block sizes on absolute 64-frame boundaries and event frames,
  gating once-per-quantum updates on `ctx.lo == 0` and end-of-quantum updates on
  `ctx.hi == QUANTUM` for sub-block bit-identity.
- Parallel voices, FM operators, modal resonators, and FDN reverb lines use `std.simd.f32x4` with
  `+1.0e-18` denormal bias and `ft_mul_add4` (no raw `std.simd.f32x4.fma`, keeping `wasm32` fast with zero native bit-diff). Every per-sample `exp(-1/N)` decay uses `fast_exp`.

## Two-Port Synthesis and Measured-Table Families

New synthesis modules are sample-rate-aware (taking `SampleRate` in `Module.prepare`, never
hardcoding `48000`):

- **Per-voice contact** is two-way per-sample via `Port { v, y, g }` (`Exciter`, `Resonator`,
  `Pickup`).
- **Per-instrument output** is one-way in `<= 64`-frame planar `StereoBlock`s through `SharedBody`
  and `Chain` (`Slot<F>`, `MixLaw.DryUnity`, latched K-weighted `BypassMode.LevelMatched`, `Tap`,
  `GrTrace`, `ModMatrix`).
- **Recipes are enums, state is typed storage.** `Patch` selects `ExciterSpec`, `ResonatorSpec`,
  `PickupSpec`, `BodySpec`, `VoicePlan`, and `ChainSpec`; `Any*` and `Chain` hold typed pools
  selected by a tag (no `dyn Trait`). Downstream callers can also compose the static layer directly
  (`Coupled<E, R, P>`, `Instrument<V, B>`, `Slot<F>`).
- **Measured instruments, never note samples.** Acoustic families (`horns`, `low_brass`,
  `woodwinds`, `bowed`, `ChamberStrings`, `strings`, `plucked`, `Mandolin`, `Harpsichord`,
  `mallets`, `bells`, `MusicBox`, `reeds/`, `friction`, `organ`, `DrumKit`, `UprightBass`, and
  the `phys/` pianos) play fitted parametric
  tables plus deterministic per-note variation. Fixed-rate 48 kHz engines adapt to any host
  `SampleRate` through `Resampled<P>` (32-tap, 256-phase windowed sinc).

## `Room3d` and Shared-Room Capture

`CatalogRenderSpec.dry` strips baked-in room and hall stages so players can be placed together in
`Room3d` (`pkg/sounds/dsp/room/`): 3D image-source early reflections, causal per-mic early diffuse
scattering, a 32-line FDN with 6-stage allpass input diffusion, optional zero-latency partitioned
FFT convolution with the eight embedded direct-stripped `MeasuredIr` spaces (with
`10 * log10(48000 / rate)` wet-gain compensation) or an external IR, post-mic echo chamber sends,
off-axis `MicPreamp` voicing (`Flat`, `LargeTubeCondenser`, `TubeCondenser`, `VintageRibbon`,
`FigureEightRibbon`, `SmallCondenser`) with pre-saturation `pad_db`, and `TapeMachine` with
unity-compensated `headroom_db`.

## Verification (`pkg/sounds/verify`)

Keeping `sounds.verify` in its own `caps: []` package keeps the runtime `sounds` library lean while
giving `cli`, `examples`, `labs`, and `studio` shared measurement code:

- `qa.blood`: ITU-R BS.1770-4 LUFS (dual-mono convention on decoded mono WAVs), 4x true peak, LRA,
  Welch FFT spectral balance, stereo correlation, DC offset, click detection, and
  `stitched_wrap_clicks` for cyclic loops, and `failed_checks` explaining each failed check and limit.
- `ear/`: 17-axis calibrated Real-Ears perceptual scoring, 5-band HNR, onset/texture/psychoacoustic
  axes, ISO-style IR metrics, and group-stratified CV probes.
- `fit/`: offline table fitters for horns (LS SMS + IR deconvolution + mute), upright bass, drums,
  struck strings, singing voices, and hits, plus `optimizer.blood` (`SepCmaEs` and masked DE).
- `pareto.blood`, `axes.blood`, `ledger.blood`: 16-axis Pareto ratchet (exit codes `0..4`) that
  never auto-keeps `.Holdout` or `.Spent` splits.
- `sheet/`: pure-Blood 24-bit RGB LZ77 PNG encoder (`canvas.blood`) producing `1440x900` inspect,
  diff, and prosody contact sheets.

## Sounds Studio (`studio/`)

`sounds_studio.main` serves `studio/web/` on `127.0.0.1:8533` using non-blocking `std.sys.Net` and
`std.sys.Poll`, with HTTP `Range` (206), `Host`/`Origin` checks, atomic `.lock/` project writes,
`inbox.jsonl`, blinded `rx-ab` sets, prosody word alignment, and zero-recompile JSON arrangements
(`render-plan`). Heavy DSP runs in a background `PoolTasks` worker (`ops_dsp.blood`); all `od_*`
functions keep `std.sys.Env` out of their `needs` rows so they remain safe inside forked workers.

## Live MIDI Piano (`live/`)

`sounds.live` (`caps: []`, zero `unsafe`/`std.Unsafe`, `ffi:` export list in `live/package.blood`
only) wraps all 7 `KeyedInstrument` pianos (including `close_grand`) in `Stream<Resampled<LegacyKeyed<P>>>` with optional
`StereoConvolver` measured-IR rooms behind an opaque `std.hot` handle (`bs_piano_*`). It compiles
both as a native `staticlib` (`./scripts/sounds live-build`) for the C11 CoreAudio/CoreMIDI host
`blood-piano` in `live/macos/` and the standalone AppKit/Swift `Blood Piano.app` GUI in
`live/macos/app/` (the sole interactive audio/MIDI host; CoreAudio's IO callback only reads a
lock-free SPSC ring fed by an owned DSP worker thread, and `Blood Piano.app` starts CoreAudio
lazily and honors `BLOOD_SOUND_SILENT=1`) and as a freestanding
`wasm32-unknown-unknown` `cdylib` (`./scripts/sounds live-wasm`) driven by
`live/web/piano_worklet.js` and verified silently by `live/web/piano_worklet_test.mjs`. `pkg/sounds*` remain 100% pure Blood with zero FFI.

## DAW Plugins (`plugins/`)

`sounds.plugins` (`caps: []`, zero `unsafe`/`std.Unsafe`, `ffi:` export list in
`plugins/package.blood` only) exposes 217 plugins (38 instruments and 179 stereo audio effects) from
one shared `staticlib` compiled with `--rt-prefix bs_plug_rt` (`./scripts/sounds plugins-build`).
Thin C11/C++17 wrappers and CMake `FetchContent` (pinned commit SHAs, zero vendored SDKs) produce
CLAP, VST3, AUv2 (macOS arm64), and LV2 (Linux, optional macOS) bundles with host-drawn generic UIs,
`BSP1` state serialization, and latency-compensated bypass. See [plugins/README.md](plugins/README.md).
