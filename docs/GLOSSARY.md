# Glossary

The words blood-sound uses, and the one meaning each has. Use these in code, command names, docs and
issues. [Blood's style guide](https://github.com/anomalyco/blood/blob/dev/docs/style.md) covers the
language itself, and [style.md](style.md) covers the conventions of this repository.

One concept gets one word. If a name needs a note saying what it is not, change the name.

## Sound and time

| Term | Meaning |
| --- | --- |
| `AudioBuffer` | Interleaved stereo `f32` samples and a sample rate. Two samples make one frame. |
| Frame | One left and right sample pair. Buffer lengths and event positions are counted in frames. |
| `SampleRate` | A validated rate from 8,000 to 768,000 Hz. `SampleRate.studio()` is 48 kHz. |
| `QUANTUM` | 64 frames. Controls update once per quantum, and audio blocks may split inside one. |
| `Norm` | A control value from 0 to 1. |
| Seed | The number that fixes all random variation. The same source, seed and rate give the same render. |
| Tail | Sound that continues after the last note: release, reverb or tape. |
| Taps | Optional measurements taken inside a render. They do not change its output. |

## Instruments

| Term | Meaning |
| --- | --- |
| Catalog | The 260 named instruments. 250 are playable through `Piece` and `catalog_render`. The other 10 are `Score` synths. |
| Instrument ID | The stable name of a catalog entry, such as `jazz_grand`. Saved projects depend on it. |
| Family | One of the 11 catalog groups, such as Strings, Mallets or Voices. |
| `Patch` | A recipe for a composed instrument: exciter, resonator, body and effects. It is data, not a running instrument. |
| `Engine` | The running instrument built from a `Patch`. |
| `EngineGen` | Synthesis generation in `CatalogRenderSpec`: `.Studio` (default, promoted engines) or `.Classic` (`0.1.0` engines, `--classic` in `lab compose`). |
| `Chain` | Typed-pool stereo effect rack holding 200 rate-aware processors (189 compact 64-byte `Fx` variants plus 11 `FxExt`-only variants) with per-stage mix, bypass and taps. |
| `Playable` | The trait for anything that turns gestures into audio. `Engine`, the pianos, the organs and other dedicated instruments implement it. |
| `Stream` | A `Playable` with a sample rate, a seed and optional taps, ready to render or run live. |
| Exciter, resonator, body | What starts the vibration, what vibrates, and what radiates it. |
| `KeyedInstrument` | The interface shared by the seven `phys/` pianos (also exposed by `sounds.live`). |
| `PhysKnobs` | The 16 physical controls of a piano, including felt, lid and hammer hardness. |
| `DrumKit` | A kit with one of 26 `DrumKitStyle` voicings and 41 `DrumPiece` sounds. |

## Playing

| Term | Meaning |
| --- | --- |
| `Gesture` | One thing a player does: a note, touch, bend, pedal or parameter change. |
| `Timeline` | Gestures at onset times in seconds (`over_s` in seconds for `touch`, `bend` and `pad`; `over_ms` in milliseconds for `ramp_param`, `ramp_key` and `recall`). It is the lowest-level input to an instrument. |
| `TouchAxis` | A continuous touch control: `Pressure`, `Speed`, `Place` or `Bright`. |
| Touch lane | One `TouchAxis` over time. Its meaning depends on the instrument. See [Touch lanes](../skills/blood-sound/SKILL.md#touch-lanes). |
| `ParamLane` | A named instrument parameter over time, such as `exc.growl`. |
| Rig | A set of lanes named for an instrument, such as `PianoRig` or `HornRig`. |
| `HornPlayer` | Turns written phrases into breaths, articulation and vibrato. |

## Composition

| Term | Meaning |
| --- | --- |
| `Piece` | A song: a `BeatClock`, parts and drums. Positions are in beats. |
| `BeatClock` | The tempo and meter map. It converts bars and beats to seconds. |
| `Motif` | Notes that can be transposed, inverted, repeated and placed in a part. |
| `PartBuilder` | One named instrument part in a `Piece`. |
| `Score` | A cue, trailer or loop built from step patterns and exact nanosecond hits. |
| `Rack` | A `Score` sound with six macros: tight, warm, grit, room, punch and bright. |
| `KitBank` | The 13 foley clips a `Score` can trigger. `KitBank.procedural()` synthesizes them. |
| `CueSheet` | A JSON-serializable timeline of instrument notes, drums, SFX and `speak` cues rendered offline to WAV, stems and a `SyncReport` via `render_cue_sheet`, `render_cue_sheet_with_voice_pack` or `render-cues`. |
| `Chart` | A finished arrangement for the `band` command. There are 50, with stable IDs. |
| Sketch | An accompaniment generated from a voice recording by `sketch_song`. |

Use `Piece` for music with parts and `Score` for sound tied to picture or a step grid. "Song" and
"cue" are fine in prose, but "score" should always mean a `Score`.

## Foley

| Term | Meaning |
| --- | --- |
| `FoleyModel` | The trait shared by the cue-triggered procedural foley engines. |
| `sfx_catalog` | The 337 named procedural SFX presets across 44 categories, rendered by ID via `render_sfx_by_id` or `lab sfx`. |
| `MechKeyboard` | Key presses and releases, with 10 `SwitchPreset` values. |
| `TactileSynth` | Small interface sounds, with 18 `TactilePreset` values. |
| `WhooshSynth` | Air movement, with 10 `WhooshPreset` values. |
| `SfxCue` | One foley event at a frame. |
| `SfxTimeline` | A list of cues with a fixed length. Rendering orders unsorted cues automatically; call `sort()` first for large lists. |

## Rooms and capture

| Term | Meaning |
| --- | --- |
| `Room3d` | A room with placed sources and microphones, measured in meters. |
| `StageSource`, `StageMic` | One sound source and one microphone inside a `Room3d`. |
| Dry, wet | Sound without the room, and sound with it. |
| Bleed | A source reaching a microphone meant for another. |
| `MeasuredIr` | One of 8 impulse responses recorded in real rooms (4 are exposed by `sounds.live`). |
| `BFP16` | Block floating-point 16-bit: 128-frame blocks of `i16` samples that share an exponent. It is how a `MeasuredIr` is stored. |
| `MicPreamp`, `TapeMachine` | Models of a microphone input and a tape recorder. |

## Voice

| Term | Meaning |
| --- | --- |
| Take | One recording. In code, `Take` is a rendered result with its measurements, so call a recording a voice take in docs. |
| `CleanPreset` | One of 16 repair chains for a voice, such as `Narrator`, `CloseMicDry`, `PodcastBroadcast`, `FieldRescue`, `ArchivalTape`, `LiveStageMic`, `CrispNarration`, `DryRoomDialogue` or `FieldDialogue`. |
| `ModPreset` | One of 20 voice effects, such as `HarmonyThird`, `ChoirStack` or `VelvetDouble`. |
| `BSVP` | Optional, user-converted binary voice-pack format (v1) loaded by `VoicePack`, `speak --pack` and `render-cues --voice-pack`. No weights are bundled. |
| `PitchTrack` | Pitch and confidence over time. |
| `ProsodyMap` | The phrases, syllables, stress, pauses, key and tempo found in speech. |
| P-center | The moment a syllable is heard to land. It is often later than its first sound. |

## Checking

| Term | Meaning |
| --- | --- |
| `QaReport` | Signal checks on one render: loudness, true peak, clicks, stereo, silence and loop seam. |
| `EarReport` | A perceptual comparison of a render with a reference recording, on up to 17 axes. |
| Sheet | A `1440x900` PNG that shows a render's waveform, spectrum and measurements. |
| Seam | The jump between the last and first frame of a loop. |
| `LUFS` | Integrated loudness, measured to BS.1770-4. A mono file is measured as two equal channels unless you ask for one. |
| `dBTP` | True peak level, including peaks between samples. |
| Train, val, holdout | Recordings used to fit a model, to tune it, and to test it once. |
| Ratchet | A comparison that rejects a change if any measured axis gets worse. |

## Names to avoid

| Instead of | Write | Why |
| --- | --- | --- |
| sample (for an instrument) | instrument, or note | A sample is one number in a buffer. The instruments contain no recorded notes. |
| preset (for an instrument) | instrument ID | A `Preset` stores parameter values. |
| kit (for foley) | `KitBank` | A kit is a `DrumKit`. |
| block (for 64 frames) | quantum | Hosts choose block sizes. The quantum is fixed. |
| legacy (in new API names) | the real difference | "Legacy" does not tell a caller what will change. |
