# Changelog

All notable changes to `blood-sound` are documented in this file.

## [Unreleased]

### Added

- **`close_grand` (`CloseGrand`):** a seven-foot grand measured from right above its strings, for
  quiet playing and for pianos that are filtered or muffled afterwards. Fitted from the CC0 Steinway
  B of the Versilian Community Sample Library. It plays in `Piece` and `catalog_render`, but not yet
  in the live engine.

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
