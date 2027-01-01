# Changelog

All notable changes to `blood-sound` are documented in this file.

## [Unreleased]

Targets Blood `0.0.29`. Expands the catalog to 92 instruments across 11 families (82 in `Piece` and
10 `Score` synths), 10 drum kit styles (41 pieces), and 143 procedural SFX presets, with no sampled
notes.

### Added

- **Physically modeled voice synthesis and choirs (#6):** glottal source, vocal tract, phoneme
  talker (`lab speak` / `./scripts/sounds speak`), and 10 new `Voices` catalog instruments
  (`choir_soprano`, `choir_alto`, `choir_tenor`, `choir_bass`, `choir_satb`, `choir_cathedral`,
  `choir_whisper`, `solo_singer`, `throat_singer`, `vocal_tract`), plus `choir_and_voice` and
  `sfx_talker` examples.
- **High-gain guitar, picked bass, tube amp, and metal drums (#3):** 8x-oversampled `Fx.Amp` with
  3 short 2048-tap speaker-cabinet IRs, `high_gain_guitar`, `lead_guitar`, and `picked_bass` catalog
  instruments, `HitTableV2` drum engine and fitter with `DrumKitStyle.Metal`, and the `bloodfall`
  and `metal_demo` example scores.
- **Close-miked grand piano (#7, thanks `@santissimoo`):** `close_grand` (`CloseGrand`), a
  seven-foot grand fitted from CC0 1.0 VCSL recordings (34 of 42 keys, parametric modal tables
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
- **Dan tranh:** `dan_tranh`, the Vietnamese zither with 16 steel strings on movable bridges, fitted
  from CC0 1.0 recordings (13 of 16 strings, parametric tables only). Bends and the `Place` and
  `Speed` lanes are its left hand, which presses the ringing string behind the bridge, so the shake
  only ever raises the pitch (`StruckSpec.press_cents`). `hit_lab struck` can follow strings that
  start far too sharp (`--glide`) and keep the other strings that ring along (`--along`).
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
- **Solo-piano repertoire (#4):** seven original solo-piano pieces under `sounds.stage` (*Latent*,
  *Tented Arch*, *Whorl*, *Undertone*, *Second Touch*, *Afterimage*, *Cold Ivory*) with hand,
  finger, and pedal cue JSON export, plus `piano_prints` and `piano_prints_v2`.
- **QA failure explanations (#13, fixes #9, thanks `@mohak34`):** `QaFailure` and
  `QaReport.failed_checks` with stable check codes in JSON and per-check limits in text tables,
  plus distinct wrap-click reporting in `lab loop-verify`.

### Fixed

- **Even slurs and bends on solo strings:** `solo_violin`, `viola`, and `bowed_cello` no longer burst
  when a slur or pitch bend slides away from a note that sits in a dip of the body.
- **Clean stdout on automatic workspace load (#10, fixes #8, thanks `@mohak34`):** routed
  `sc_ensure_loaded` output to stderr so first-run `--json` commands keep stdout clean.
- **Exact exit-code propagation in `sounds_ctl`:** `sc_cmd_studio` and `sc_build_if_needed*` now
  return and propagate the exact `u8` exit code from `sc_ensure_loaded` and `blood build`.
- **No repeated rebuilds after unrelated edits (fixes #18, thanks `@coygeek`):** scoped
  `sounds_ctl` freshness checks to `workspace.blood`, `pkg/`, and the target's own leaf directory,
  recorded a pre-build source fingerprint in `target/<bin>.stamp` so cached no-op builds settle, and
  touched `target/sounds-ctl` after rebuilding it in `scripts/sounds`.
- **Sub-block piano mode retirement:** gated `PianoCore`'s `pv_rest` on 512 elapsed frames
  (`8 * QUANTUM`) instead of `pg_render` call count (keeping 64-frame renders bit-identical), and
  added `CloseGrand` to all `piano_contract_tests.blood` checks.
- **SFX loop loudness leveling (fixes #21, thanks `@coygeek`):** `lab sfx --loop` now levels loops
  to `-18.0 LUFS` (capped at `-2.0 dBTP`) via uniform gain instead of `-18.5 dBFS` RMS, keeping wrap
  seams intact so `loop-verify --lufs -18.0 --lufs-tol 4.0` passes consistently.
- **Skill and reference docs (fixes #23, #24, #25, #26, thanks `@coygeek`):** aligned `SKILL.md`
  step 6 `spec` with `--lufs -16.5` (noting `inspect`/`spec`'s `-18.0 LUFS` default), linked
  `sfx-pack.md` and updated foley engine counts across `SKILL.md`, `foley-and-voice.md`, and
  `catalog.md`, clarified that `voice-clean --removed` writes only `breaths.wav`, `clicks.wav`, and
  `ess.wav`, and noted that `THIRD-PARTY-NOTICES.md` must accompany redistributed builds embedding
  fitted instrument tables (such as `jazz_grand`), speaker-cabinet IRs, or measured rooms.
- **Short-buffer loop check (#13):** fixed a `u64` underflow in `stitched_wrap_clicks` on 2- and
  3-frame buffers.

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
