# Changelog

All notable changes to `blood-sound` are documented in this file.

## [Unreleased]

## [0.2.0] - 2027-01-01

<<<<<<< HEAD
Targets Blood `0.0.29`. Expands the catalog to 91 instruments across 11 families (81 in `Piece` and
10 `Score` synths), 10 drum kit styles (41 pieces), and 143 procedural SFX presets, with no sampled
notes.
||||||| parent of d9cdba2 (wip: v0.2.0)
Targets Blood `0.0.29`. Expands the catalog to 90 instruments across 11 families (80 in `Piece` and
10 `Score` synths), 10 drum kit styles (41 pieces), and 143 procedural SFX presets, with no sampled
notes.
=======
Targets Blood `0.0.29`. Expands the catalog to 122 instruments across 11 families (112 playable in
`Piece` and `catalog_render`, plus 10 `Score` synths), 59 `Chain` effects, 40 DAW plugins (12
instruments and 28 audio effects), 10 drum kit styles (41 pieces), and 143 procedural SFX presets,
with no sampled notes.
>>>>>>> d9cdba2 (wip: v0.2.0)

### Added

- **DAW plugin suite: 40 plugins (#69, #81):** new 11th workspace member `plugins/` (`sounds.plugins`,
  `caps: []`, zero `unsafe`, `--rt-prefix bs_plug_rt`) compiling 12 instruments and 28 audio effects
  into CLAP, VST3, AUv2 (macOS arm64), and LV2 (Linux, optional macOS) bundles with live reverb,
  single-source-of-truth latency reporting, latency-compensated bypass, `BSP1` state chunks, and
  `./scripts/sounds plugins-build` / `plugins-install`. Plugin SDKs are fetched at build time from
  pinned commit SHAs (no vendored SDKs).
- **Polyphonic, FM, wavetable, west-coast, and analog drum synths (#30, #72):** `AnalogPoly`,
  6-operator `FmSynth`, mipmapped `WavetableSynth`, `WestCoastSynth`, 12-voice GM-mapped
  `AnalogDrumSynth`, and `Arpeggiator`, with anti-aliasing and preset polish. All 16 curated
  `poly_synth_entries()` IDs are wired into the main catalog (`family: "Synths"`, playable in
  `Piece` and `catalog_render`), 3D stage routing/seating, and original solo audition phrases:
  `warm_poly_pad`, `dark_brass_poly`, `wide_unison_saw`, `acid_mono_bass`, `hollow_pwm_keys`,
  `sync_lead`, `fm_tine_keys`, `fm_glass_bell`, `fm_slap_bass`, `fm_brass_swell`, `wt_evolving_pad`,
  `wt_growl_bass`, `wt_glass_keys`, `wc_vactrol_pluck`, `wc_folded_lead`, and `analog_drum_kit`.
- **Electric, specialty acoustic, and world plucked strings (#32, #80):** `StudioElectricGuitar`,
  `PickupModel`, `GuitarAmp`, `SpecialtyAcoustic`, `WorldPluck`, and strum helpers, with realism
  upgrades across pickups, bodies, and amps. 15 of the 17 `guitar_family_entries()` IDs are wired
  into the main catalog (`family: "Strings"`), 3D stage routing/seating, and original solo audition
  phrases: `single_coil_clean`, `single_coil_quack`, `neck_humbucker`, `bridge_crunch`,
  `hollowbody_guitar`, `baritone_guitar`, `extended_drop_guitar`, `twelve_string_guitar`,
  `resonator_guitar`, `ukulele`, `slide_guitar`, `pedal_steel`, `sitar`, `oud`, and `koto`.
  `single_coil_twang` and `banjo` remain available as standalone engines via
  `guitar_family_entries()` and `render_guitar_family()`.
- **59 `Chain` effects (#5, #19, #20, #47, #79):** studio bus FX (`biquad64`, `analog_tape`,
  `bus_dynamics`, `console_bus`, `master_bus`, `plate_chamber`, `spring_tank`), hybrid modal/IR
  room engine and multi-mic stage capture presets; DAW-grade EQ, dynamics, stereo, and color
  processors; creative modulation, delay, reverb, filter, and pedalboard FX; full `Chain` wiring
  with `fx_bench`; and 9 additional rate-aware effects (`DynamicEq`, `FormantFilter`,
  `SubharmonicSynth`, `PitchShifter`, `TapeStop`, `TiltEq`, `Bitcrusher`, `ModalResonator`, and
  `IrReverb`).
- **DAW core primitives (#27):** SMF MIDI codec, tempo map and looping transport, PDC-compensated
  `MixerGraph`, live metering, and time-stretch.
- **Studio-engine promotion and default routing (#11, #16, #17, #56, #74):** promoted studio
  engines across pianos, keys, organs, guitars, bass, amps (6 phase-aligned 4x12 speaker-cabinet IR
  blends, 9 cabinet IRs total), strings, horns, woodwinds, plucks, drums, percussion, and mallets.
  `catalog_render`, `lab compose`, `band`, and `bloodfall` now default to `EngineGen.Studio`, with
  `--classic` / `--engine classic` preserved for `0.1.0` A/B comparison. `jazz_grand`,
  `close_grand`, `bagpipe`, and default `music_box` stay pinned to their dedicated engines.
- **Physically modeled voice synthesis and choirs (#6, #70):** glottal source, 44-section vocal
  tract, cascade-formant singers and choirs, phoneme talker (`lab speak` / `./scripts/sounds speak`),
  and 10 `Voices` catalog instruments (`choir_soprano`, `choir_alto`, `choir_tenor`, `choir_bass`,
  `choir_satb`, `choir_cathedral`, `choir_whisper`, `solo_singer`, `throat_singer`, `vocal_tract`),
  plus `choir_and_voice` and `sfx_talker` examples.
- **Vocal repair suite, streaming repair FX, and studio vocal FX (#33, #71, #87):** expanded
  offline vocal repair (de-clip, de-crackle, de-wind, spectral gate, resonance tamer, harmonic
  de-click, smooth trailing-s adaptive de-essing), studio vocal FX (doubler, vocal rider,
  formant/pitch tools), CLI wiring, and 10 standalone streaming zero-allocation vocal and
  audio-repair effects under `pkg/sounds/dsp/fx/rt_*.blood` (de-clip, de-crackle, de-harsh, de-hum,
  de-noise, de-plosive, harmonizer, phase rotator, pitch tuner, and vocoder).
- **High-gain guitar, picked bass, tube amp, and metal drums (#3):** 8x-oversampled `Fx.Amp` with
  3 short 2048-tap speaker-cabinet IRs, `high_gain_guitar`, `lead_guitar`, and `picked_bass` catalog
  instruments, `HitTableV2` drum engine and fitter with `DrumKitStyle.Metal`, and the `bloodfall`
  and `metal_demo` example scores.
- **Close-miked grand piano (#7, thanks `@santissimoo`):** `close_grand` (`CloseGrand`), a
  seven-foot grand fitted from CC0 1.0 VCSL recordings (34 of 42 keys, parametric modal tables
<<<<<<< HEAD
  only). Playable in `Piece` and `catalog_render` (not yet in the `live/` C ABI engine).
- **Erhu:** `erhu`, the Chinese two-string fiddle from D4 up, fitted from CC0 1.0 sfzinstruments
  erhu recordings (20 of 25 keys, parametric tables only). Slurs slide, the vibrato opens after the
  onset, and each new bow stroke scratches (`exc.tongue_hard` sets how much).
- **Bagpipe:** `bagpipe` (`Bagpipe`), a bagpipe in G with a chanter and two drones on one bag. The
  sound never stops while the bag is full, velocity does nothing, and grace notes separate repeated
  notes. Fitted from the CC0 FreePats bagpipe recordings.
- **Handpan:** `handpan`, a steel handpan in D minor fitted from CC0 1.0 FreePats recordings (A3 to D5,
  parametric partial tables only). The other tone fields ring along at their own pitch whichever key
  is struck, `Pressure` lays the hand on the field, and the keys between the fields are built from
  their neighbors.
- **Studio-grade pianos, keys, organs, guitars, bass, and amps (#11):** additive engines alongside
  the existing `0.1.0` catalog defaults: `StudioFeltUpright`, `StudioModalGrand`,
  `StudioWaveguideGrand`, `FeltGrand`, opt-in `FastJazzGrand`, `TinePiano`, `ReedPiano`,
  `ConcertAccordion`, `StreetBarrelOrgan`, `ConcertPipeOrgan`, `ConcertHarpsichord`,
  `DrawbarOrgan`, `RotaryCabinet`, `AcousticGuitar` (and `AcousticStudio`), `ElectricStrings`,
  `ElectricRig`, `ElectricDrive`, `CabinetMic` (6 phase-aligned 4x12 speaker-cabinet IR blends, 9
  cabinet IRs total), `BassBiAmp`, `ElectricBus`, `ElectricBass`, and `DoubleBass`.
- **Studio bus FX, hybrid room, and stage capture (#5):** `biquad64`, `analog_tape`, `bus_dynamics`,
  `console_bus`, `master_bus`, `plate_chamber`, `spring_tank`, hybrid modal/IR room engine, and
  multi-mic stage capture presets.
- **Procedural SFX pack, catalog, and `lab sfx` CLI (#12):** 8 rate-aware `FoleyModel` synths
  (explosion, impact, shatter, liquid, footstep, cloth, mechanical, ambience; 84 presets),
  `render_ambience_loop`, `schedule_footsteps`, `schedule_bounces`, `sfx_catalog()`,
  `render_sfx_by_id()`, `./scripts/sounds sfx`, and the `sfx_pack` example.
- **Procedural fire, weather, close-mic foley, texture synths, and voice repair (#14):** rate-aware
  `FireFoley` (5 presets), `RainThunderFoley` (4 surfaces plus rolling thunder), close-mic keyboard,
  tactile, and whoosh foley engines, 18 cinema/modal/friction texture synths, harmonic de-clicker,
  adaptive spectral de-esser, and unified spoken-word voice repair chain.
- **Flatulence and body foley synths (#15):** rate-aware `FartSynth` (12 presets, 5 coupling
  surfaces, optional `target_hz`) and `BodyFoley` (10 presets plus `schedule_heartbeat`), with the
  `sfx_farts` showcase example.
- **Unified 143-preset SFX catalog:** wired `FartSynth` (12, with `FartPreset.Underwater` exposed as
  `fart_underwater` to avoid colliding with `ExplosionPreset.Underwater`), `BodyFoley` (10),
  `FireFoley` (5, loopable), and `RainThunderFoley` (4, loopable) into `sfx_catalog()`,
  `render_sfx_by_id()`, and `./scripts/sounds sfx`.
||||||| parent of d9cdba2 (wip: v0.2.0)
  only). Playable in `Piece` and `catalog_render` (not yet in the `live/` C ABI engine).
- **Erhu:** `erhu`, the Chinese two-string fiddle from D4 up, fitted from CC0 1.0 sfzinstruments
  erhu recordings (20 of 25 keys, parametric tables only). Slurs slide, the vibrato opens after the
  onset, and each new bow stroke scratches (`exc.tongue_hard` sets how much).
- **Bagpipe:** `bagpipe` (`Bagpipe`), a bagpipe in G with a chanter and two drones on one bag. The
  sound never stops while the bag is full, velocity does nothing, and grace notes separate repeated
  notes. Fitted from the CC0 FreePats bagpipe recordings.
- **Studio-grade pianos, keys, organs, guitars, bass, and amps (#11):** additive engines alongside
  the existing `0.1.0` catalog defaults: `StudioFeltUpright`, `StudioModalGrand`,
  `StudioWaveguideGrand`, `FeltGrand`, opt-in `FastJazzGrand`, `TinePiano`, `ReedPiano`,
  `ConcertAccordion`, `StreetBarrelOrgan`, `ConcertPipeOrgan`, `ConcertHarpsichord`,
  `DrawbarOrgan`, `RotaryCabinet`, `AcousticGuitar` (and `AcousticStudio`), `ElectricStrings`,
  `ElectricRig`, `ElectricDrive`, `CabinetMic` (6 phase-aligned 4x12 speaker-cabinet IR blends, 9
  cabinet IRs total), `BassBiAmp`, `ElectricBus`, `ElectricBass`, and `DoubleBass`.
- **Studio bus FX, hybrid room, and stage capture (#5):** `biquad64`, `analog_tape`, `bus_dynamics`,
  `console_bus`, `master_bus`, `plate_chamber`, `spring_tank`, hybrid modal/IR room engine, and
  multi-mic stage capture presets.
- **Procedural SFX pack, catalog, and `lab sfx` CLI (#12):** 8 rate-aware `FoleyModel` synths
  (explosion, impact, shatter, liquid, footstep, cloth, mechanical, ambience; 84 presets),
  `render_ambience_loop`, `schedule_footsteps`, `schedule_bounces`, `sfx_catalog()`,
  `render_sfx_by_id()`, `./scripts/sounds sfx`, and the `sfx_pack` example.
- **Procedural fire, weather, close-mic foley, texture synths, and voice repair (#14):** rate-aware
  `FireFoley` (5 presets), `RainThunderFoley` (4 surfaces plus rolling thunder), close-mic keyboard,
  tactile, and whoosh foley engines, 18 cinema/modal/friction texture synths, harmonic de-clicker,
  adaptive spectral de-esser, and unified spoken-word voice repair chain.
- **Flatulence and body foley synths (#15):** rate-aware `FartSynth` (12 presets, 5 coupling
  surfaces, optional `target_hz`) and `BodyFoley` (10 presets plus `schedule_heartbeat`), with the
  `sfx_farts` showcase example.
- **Unified 143-preset SFX catalog:** wired `FartSynth` (12, with `FartPreset.Underwater` exposed as
  `fart_underwater` to avoid colliding with `ExplosionPreset.Underwater`), `BodyFoley` (10),
  `FireFoley` (5, loopable), and `RainThunderFoley` (4, loopable) into `sfx_catalog()`,
  `render_sfx_by_id()`, and `./scripts/sounds sfx`.
=======
  only). Playable in `Piece`, `catalog_render`, and the `Blood Piano` DAW plugin (not yet in the
  `live/` C ABI engine).
- **Erhu (#59, thanks `@santissimoo`):** `erhu`, a two-string fiddle from D4 up, fitted from CC0 1.0
  sfzinstruments erhu recordings (20 of 25 keys, parametric tables only), with sliding slurs,
  delayed vibrato, and bow-stroke scratch control (`exc.tongue_hard`).
- **Bagpipe (#58, thanks `@santissimoo`):** `bagpipe` (`Bagpipe`), a bagpipe in G with a chanter and
  two drones on one bag, continuous sound while the bag is full, and grace notes separating
  repeated notes, fitted from CC0 1.0 FreePats bagpipe recordings.
- **Handpan (#60, thanks `@santissimoo`):** `handpan`, a steel handpan in D minor (A3 to D5) fitted
  from CC0 1.0 FreePats recordings (parametric `StruckTable` data only). Sympathetic tone fields
  keep their own pitch under any struck key and follow `tuning_cents`, `Pressure` damps the field,
  and bare-hand stroke variation (`StruckSpec.hand_db`) shapes soft-to-hard hits.
- **Procedural SFX pack, foley realism, and 143-preset catalog (#12, #14, #15, #28, #55, #64, #73, #85, #88):**
  12 rate-aware procedural engines (explosion, impact, shatter, liquid, footstep, cloth,
  mechanical, ambience, `FartSynth`, `BodyFoley`, `FireFoley`, `RainThunderFoley`) plus `TactileSynth`
  (18) and `WhooshSynth` (10) unified in `sfx_catalog()`, `render_sfx_by_id()`, and
  `./scripts/sounds sfx`, alongside close-mic foley engines, 18 cinema/modal/friction texture
  synths, `render_ambience_loop`, `schedule_footsteps`, `schedule_bounces`, `schedule_heartbeat`,
  and `sfx_pack` / `sfx_farts` examples. Calibrated explosions, impacts, shatters, mechanical SFX,
  liquids, footsteps, cloth, ambience, flatulence/body foley, underwater bubbles, fire, and thunder
  against CC0 1.0 acoustic references (zero raw PCM retained), and added standalone procedural
  combat, fauna, and vehicle SFX engines (`combat.blood`, `fauna.blood`, `vehicle.blood`).
>>>>>>> d9cdba2 (wip: v0.2.0)
- **Solo-piano repertoire (#4):** seven original solo-piano pieces under `sounds.stage` (*Latent*,
  *Tented Arch*, *Whorl*, *Undertone*, *Second Touch*, *Afterimage*, *Cold Ivory*) with hand,
  finger, and pedal cue JSON export, plus `piano_prints` and `piano_prints_v2`.
- **QA failure explanations (#13, fixes #9, thanks `@mohak34`):** `QaFailure` and
  `QaReport.failed_checks` with stable check codes in JSON and per-check limits in text tables,
  plus distinct wrap-click reporting in `lab loop-verify`.

### Performance

- **Convolver on `wasm32` (#83, thanks `@nrynss`):** replaced emulated `fma` in the convolver for
  faster WebAssembly rendering.
- **Block SIMD for `Amp` and `SympatheticBank` (#75):** sped up tube amp and piano sympathetic
  resonance inner loops with block SIMD.
- **Modal piano loops (#68):** sped up modal piano synthesis on both native and `wasm32` targets.
- **CI (#43):** parallelized the Linux check workflow.

### Fixed

- **Pre-release CI, MIDI, impact, vocal, and live-synth polish (#84):** added
  `./scripts/sounds check --skip-tests`, delegated `labs/smf.blood` parsing to `sounds.decode_midi`
  while rejecting high-bit MIDI channel data bytes, fixed a late-splinter transient click in
  `ImpactSynth` (`crate_crash`), cleared three vocal catalog-audit flags (`choir_tenor`,
  `throat_singer`, `vocal_tract`) with dedicated solo phrases in `phrases/vocal.blood`, covered
  both `EngineGen` modes in the `glockenspiel` click test, and added zero-allocation live
  `set_spec` methods to `AnalogPoly`, `FmSynth`, `WavetableSynth`, `WestCoastSynth`, and
  `AnalogDrumSynth`.
- **Even slurs and bends on solo strings (#82, thanks `@santissimoo`):** `solo_violin`, `viola`, and
  `bowed_cello` stay as loud as the notes they connect when a slur or pitch bend slides away from a
  body-resonance dip.
- **Clipper and pedal aliasing, SFX pan gain (#71):** reduced nonlinear aliasing in the soft
  clipper and pedalboard drive, and corrected SFX pan gain.
- **Struck-source onset clicks (#57):** added a 0.4 ms raised-cosine onset ramp to `StruckSource`.
- **Mixer PDC and stem flushing (#52, #67, thanks `@mohak34`):** aligned automation with delayed
  audio under PDC and flushed mixer stems that outlast the master path.
- **MIDI and transport (#39, #40, #54, #66, thanks `@mohak34`):** wrapped transport playback when a
  block crosses the entire loop, cleared active MIDI notes on CC120 and CC123, kept CC120/CC123
  stops scoped to their own channel, and preserved trailing rests across MIDI round trips.
- **Studio (#53, #65, thanks `@mohak34`):** kept sheet generation from changing synth tuning and
  rejected duplicate track IDs before importing stems.
- **CLI, SFX, and voice (#41, #42, #44, thanks `@mohak34`):** applied `voice-mod` strength to pitch
  and formant shifts, honored pan for ambience, fire, and weather presets, and escaped instrument
  name and material in `match` JSON output.
- **Examples runner (#31, #51):** read the first CLI argument as the output path and isolated the
  runner bounce test from process environment arguments.
- **Clean stdout on automatic workspace load (#10, fixes #8, thanks `@mohak34`):** routed
  `sc_ensure_loaded` output to stderr so first-run `--json` commands keep stdout clean.
- **CLI rebuilds, exit codes, piano retirement, SFX loop leveling, and docs (#28, fixes #18, #21, #23, #24, #25, #26, thanks `@coygeek`):**
  propagated exact `u8` exit codes in `sounds_ctl`, scoped freshness checks with pre-build
  fingerprints, gated `PianoCore` mode retirement on 512 elapsed frames (and added `CloseGrand` to
  `piano_contract_tests.blood`), leveled `lab sfx --loop` to `-18.0 LUFS` (capped at `-2.0 dBTP`),
  and aligned skill and reference docs.
- **Short-buffer loop check (#13, thanks `@mohak34`):** fixed a `u64` underflow in
  `stitched_wrap_clicks` on 2- and 3-frame buffers.

## [0.1.1] - 2027-01-01

### Changed

- **Drop Studio FFI and trim README (#2):** owned linear `std.os.Fd` handles in `sounds_studio`
  HTTP connections and removed `std.os.Libc` / `ffi: Ffi {}`, shared the sidecar document loader in
  `studio/web/js/doc_cache.js`, and trimmed `README.md` by moving detailed snippets into
  `live/README.md` and `skills/blood-sound/references/foley-and-voice.md`.

### Fixed

- **Xcode 16.4 build (#1):** split the `Deck` subview array build in `Blood Piano.app`.
- **Guard lexer and `AudioWorklet` timer (#2):** scanned `${...}` string interpolations in
  `tools/sounds_ctl/lex.blood` and fell back to `Date.now()` in `live/web/piano_worklet.js` when
  `globalThis.performance.now` is absent.

## [0.1.0] - 2026-12-31

Initial public release of `blood-sound`, targeting Blood `0.0.29`.

### Added

- **Core engine (`pkg/sounds`):** pure-Blood (`caps: []`, zero `unsafe`, zero C FFI) runtime with a
  strict 7-batch prefix-compiled DAG (`core < dsp < phys < synth < voice < score < tests`),
  fixed 64-frame zero-allocation DSP kernels (`@budget(max_heap_allocs: 0)`), `std.simd.f32x4`
  inner loops, and 16-bit/24-bit WAV codecs.
- **Filesystem I/O (`pkg/sounds/io`):** separate `sounds.io` package (`caps: [.Fs]`) holding the 7
  filesystem helpers moved out of `sounds` so the core engine stays `caps: []`: `read_wav`,
  `write_wav`, `write_wav_mono`, and `write_wav_i16` (from `sounds`), `render_wav` and
  `render_loop_wav` (free functions moved from `Score.render_wav` / `Score.render_loop_wav`), and
  `load_kit_dir` (moved from `KitBank.load_dir`).
- **74 procedural instruments (10 families):** 6 pianos (`JazzGrand`, `FeltUpright`, `ModalGrand`,
  `WaveguideGrand`, `RhodesMk1`, `Wurlitzer200`), 10 horns and brass (including H+N+T v4 models,
  dedicated Harmon mute, and 4-chair `brass_section`), 8 woodwinds and folk winds, 16 bowed and
  plucked strings (including 4-string `UprightBass`, `Mandolin`, and `ChamberStrings`), 6 keys,
  reeds, and organs (`Harpsichord`, `TonewheelOrgan`, `Accordion`, `BarrelOrgan`, `PipeOrgan`,
  `felt_grand`), 10 mallets and bells, 10 synths, 3 bowed hybrids, 2 brushed plates, and 3
  found-object patches. Zero bundled audio files and zero raw PCM note samples.
- **Drums and foley:** 24-voice `DrumKit` across 41 `DrumPiece`s and 9 styles with shared nonlinear
  cymbal plates and continuous 2-hand 2D wire brushes, plus `MechKeyboard`, `WhooshSynth`,
  `TactileSynth`, and deterministic `KitBank.procedural()`.
- **3D room capture:** `Room3d` with image-source early reflections, diffuse scattering, 32-line
  FDN, 4 embedded direct-stripped CC-BY measured stereo IRs (`maida_vale_5`, `st_margarets`,
  `guildhall`, `heslington`), `MicPreamp`, and `TapeMachine`.
- **Voice suite:** 8 `CleanPreset`s (de-noise, breath control, mouth de-click, de-ess, de-hum,
  de-plosive, de-reverb, tone/dynamics), 10 `ModPreset`s (including a 24-band ERB vocoder),
  melody/key/beat transcription, and prosody extraction with word alignment.
- **Composition DSLs and stage (`pkg/sounds/score`, `pkg/sounds/stage`):** `Piece` song DSL
  (`BeatClock`, `Seq`, `Motif`, `PieceParams`, typed automation rigs, `HornPlayer`, `Piece.lint`),
  `Score` cue/trailer/hybrid-rack DSL (typed specs with `.at()`, strict `parse_cell` ladder,
  `Score.lint`, seamless cyclic loop bounce), `sketch_song` across 11 moods, and 28 offline `band`
  charts (19 jazz/ensemble and 9 chamber/folk/orchestral) with dry and group-stem export.
- **Verification (`pkg/sounds/verify`):** BS.1770-4 `QaReport`, 17-axis Real-Ears perceptual
  scoring, offline table fitters, 16-axis Pareto ratchet, WAV-to-`ModeTable` `match`, and
  pure-Blood `1440x900` PNG inspect, diff, and prosody sheets.
- **CLIs, examples, and labs (`cli/`, `examples/`, `labs/`):** `lab` (with strict flag and
  finite-number validation), `band`, `ab_pack`, runnable offline examples (including
  `examples/pianos/piano_solos.blood`: *Still Glass*, *Turnstile Waltz*, and *Borrowed Light*, plus
  a felt-upright alternate and JSON event export), and offline fitting/calibration labs.
- **Live MIDI piano (`live/`):** zero-allocation, zero-`unsafe` C ABI engine (`bs_piano_*`),
  freestanding `wasm32-unknown-unknown` `AudioWorklet` (0 imports), and macOS `blood-piano` CLI
  plus `Blood Piano.app` GUI.
- **Sounds Studio (`studio/`):** local HTTP/1.1 server (`127.0.0.1:8533`), background DSP worker,
  atomic project writes, blinded `rx-ab` sets, `render-plan`, and `studio/web/`.
