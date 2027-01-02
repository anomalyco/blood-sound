# Changelog

All notable changes to `blood-sound` are documented in this file.

## [Unreleased]

### Added

- **Tanpura catalog wiring and expression (#164, thanks `@nrynss`, closes #77):** wired `tanpura`
  (four-string drone with a physically modeled flat jawari bridge and cotton thread) into the main
  catalog (209 to 210 instruments, 200 playable in `Piece`) with a stage seat and an original
  two-round solo phrase. Replaced the single-pole 16 kHz rolloff with a fourth-order 15 kHz lowpass
  ahead of the body split, split the per-string model into `pkg/sounds/synth/tanpura_string.blood`,
  added `Bright`, `Pressure` (palm mute), and `Bend` (up to 2 semitones of tension glide) plus six
  automatable `tanpura.*` parameters (`sa_key`, `first`, `jawari`, `pluck_at`, `body`, `gain_db`),
  and tightened CLI argument validation in `labs/tanpura_lab.blood`.
- **Bowed double bass:** `bowed_bass` plays from C1 up on `SoloString` (`BowedKind.Bass`), fitted from CC0 1.0
  recordings (237 to 238 instruments), with a stage seat and a solo phrase. Every stroke opens and closes like one
  of a bassist, and no two on a key are alike in color, start and grip (`BowedStringSpec.hand`, `aim_c`).
  `Speed` above 0.7 plays a bow tremolo (`trem_from`). Every seed is another player (`player_var`), so several
  can share a note without phasing. All of it is off for the other strings. General MIDI program 44,
  "Contrabass", now plays `bowed_bass` instead of the plucked `upright_bass`, which stays as it was.
- **Slurs under one bow:** with `BowStrokeSpec.carry` a slurred note on the solo strings keeps the color, hair and
  weight that is sounding, also on the next string. `ease_off_s` lets the bow take its weight off at the end of a
  note. Both are off by default and on for `bowed_bass`.
- **Concert bass drum and a wooden stick on it:** `ConcertBass`, which is also the `Kick` of the
  `orchestral` kit, is refitted from seven recorded strengths, so its deep notes ring on longer, closer
  to the real drum. A `zone` above 0.55 strikes it with a wooden snare stick instead of the soft beater: a hard
  click on the head, then the same drum.
- **Orchestral pizzicato:** `pizzicato_strings` is a section now. Three to five players take every note, and each
  one plucks a measured string of their own, at their own moment and with their own touch, so a repeated note is never
  the same pluck again. The groups of a chord start a little apart, violas and violins let single fingers go just before
  the others, and the hands come down one by one. Real double basses play from E1 up to the cellos, and violas have a
  range of their own between cellos and violins. By default the pitch decides who plays; `note.channel` 1 to 4 asks for
  double basses, cellos, violas or violins. The beat falls 28 ms after the note (`PizzicatoSpec.beat_ms`), 16 ms in the
  `Blood Strings` plugin. The solo phrase is new, for all four groups. `upright_bass` is unchanged.
- **Concert snare drum and closed rolls:** `Snare`, `SnareGhost` and `Rimshot` of the `orchestral` kit
  now play a concert snare with its wires on, fitted from CC0 recordings, instead of the field drum
  `RopeSnare`, which keeps its own piece. `DrumPartBuilder.roll` and `push_closed_roll` play a closed
  roll that swells, and a held note 25 (the General MIDI 2 "Snare Roll") does in a MIDI file, with
  aftertouch for its strength. All Notes Off and All Sound Off stop it, and a note of no length is a
  single stroke.

### Changed
- **One breath over slurs and trills:** on `concert_flute`, `clarinet`, `oboe`, and `piccolo`, a
  slurred note now takes over the color and breath noise that are sounding and relaxes to its own in
  about 0.3 s (`WindProfile.breath_carry`, `breath_carry_s`), keeps the attack curve running, and
  lets the pressure follow a new velocity in 0.12 s (`breath_lag_s`). Trills no longer alternate
  between two tone colors, and no two turns are alike. Separated notes are unchanged, and so are
  the instruments built on `woodwind_profile`, which can opt in.
- **Timpani that roll:** a stroke on a `timpani` that still rings now adds to it (`ArmSkin`) instead of
  damping what came before. Two hands take turns, and every stroke is mixed from two measured takes and as
  bright as its strength asks for, so no two are alike and a growing roll brightens evenly. Rolls that swell
  come from `PartBuilder.timpani_roll`, `push_timpani_roll`, or aftertouch on a held note in a MIDI file. A
  release velocity above 0.75 stops the drum with the hand. Loud strokes on the lowest drum, 16 to 26 dB too
  dull above 300 Hz because its table ends at half strength, borrow from the next drum up. The world charts
  roll this way too. All other instruments and kits render as before.
- **Timpani, tidied up after their review (#240):** after `reset()` a `timpani` plays the same bytes again, also
  after a hand-stop, and its high partials stop at the recipe's own speed from the first roll on
  (`ArmSkin.rel_hf`). Opening it at 44.1, 48, 88.2 or 96 kHz no longer measures its takes, which was most of
  the load time of `Blood Mallets`. `MalletEngineSpec.spot_db` is held to 0 to 18 dB, `push_timpani_roll` drops
  a roll that starts before 0, an eleventh ringing drum no longer cuts one off, and a roll takes voices from
  its own drum before it takes them from others. A plain roll on one drum is unchanged.
- **Concert cymbals in the `orchestral` kit:** `Crash` is now a pair of clash cymbals, `Ride` a
  large suspended cymbal struck with a stick, and `Splash` the same cymbal with soft mallets, fitted
  from CC0 recordings. They ring on two persistent `CyPlate`s instead of one voice per hit, so a
  mallet roll swells from nothing and gets brighter as the metal moves more. The highs of a clash
  arrive 20 to 60 ms after the contact and leave first, and no two clashes are alike. The pair can
  be choked (`decay` below 0.6, or GM 52, where the note length says how long it rings): two hands
  close at their own moment and firmness, the highs stop first, and a little of the metal rings on.
  `CyPlate` gained a build-up per frequency (`CyBloom`) and those hands. `drum-jazz-lab fit-cym`
  gained a `:clash` and `:mallet` build-up, `--cut-floor`, and `--ring`, which leaves the late decay
  to the partials. All other kits render bit for bit as before.
- **Livelier `piccolo` held notes:** a breath vibrato whose depth wanders within a note, a fuller
  swell, and a softer release (52 to 85 ms).
- **`solo_violin` from close up:** it slurs under one bow (`BowStrokeSpec.carry`). The vibrato opens, quickens,
  wanders, and relaxes with the bow (`vib_hand`). At the end of a note the bow takes its weight off
  before it leaves the string (`ease_off_s`), and a note that fades to nothing frays (`fade_at`). A
  single strong partial no longer lifts a whole note out of the line (`level_hold`), the hair grips
  unevenly (`friction_db`), and slow strokes open differently (`open_var`).
- **Concert harp rings like an open harp:** `concert_harp` adds the 64 tones that the recorded harp adds
  to every note (its free strings and string ends, `plk_harp_halo.blood`, parameters only) in place of 32
  invented C major strings, lets the played pitch pulse at a speed of its own per string, and varies
  strength, tone and knock from pluck to pluck as much as two recorded plucks of one string differ, most
  on the short strings, which also fade another way each time. High strings are softer, as recorded,
  plucks take 10 ms to speak instead of 2.4, the top is lifted less, and the finger is heard more on the
  string, without the hiss of the recordings. Up to 48 strings ring at once (before: 16), so a slow
  glissando keeps its low end, and a look-ahead limiter holds hard chords at -2.5 dBFS. Full `Pressure` on
  a ringing string is a finger that lands on it: it stops at once, with a faint knock. New `PluckedSpec`
  fields `hand`, `halo`, `pulse`, `high_db`, `grain_db`, `finger`, `strings` and `peak_db` are off by
  default, and `PluckedSpec.open_harp` turns them on. All other instruments render as before.

## [0.3.0] - 2027-01-01

Targets Blood `0.0.30`. Expands the engine to 209 catalog instruments across 11 families (199
playable in `Piece` and `catalog_render`, plus 10 `Score` synths), 240 procedural SFX presets
across 27 categories, 16 drum kit styles (41 pieces), 130 `Chain` effects (119 compact 64-byte
`Fx` variants plus 11 `FxExt`-only variants), 130 DAW plugins (31 instruments and 99 audio
effects), 34 `band` charts, all 7 live MIDI/WebAssembly pianos, and 11 `CleanPreset` voice-repair
chains, with no sampled notes.

### Added

- **DAW plugin suite: 130 plugins (#101, #110, #119, #137, #149):** expanded `plugins/`
  (`sounds.plugins`, `caps: []`, zero `unsafe`, `--rt-prefix bs_plug_rt`) from 40 to 130 plugins
  (31 instruments and 99 audio effects) across CLAP, VST3, AUv2 (macOS arm64), and LV2 (Linux,
  optional macOS), keeping `BSP1` state compatibility and existing plugin indices intact. Added
  live `set_spec` wiring for poly synths and keys, new instrument bundles including `Blood World`
  (14 presets), `Blood Heritage` (7), `Blood Atlas` (7), and `Blood Luthier` (8), and grew
  `Blood Drums` to 16 kits, `Blood Bass` to 10 models, and `Blood SFX` to 24 banks (212 presets),
  plus split oversized wrapper files.
- **130 `Chain` effects (#91, #96, #99, #102, #106, #115, #123, #127, #132, #144, #147):** added
  61 new real-time, zero-allocation, sample-rate-aware studio, mastering, spectral, 3D spatial,
  modulation, creative, vocal, and audio-repair effects, and wired them alongside the 10 prior
  streaming vocal/repair effects into `Chain` (59 to 130 total: 119 compact `Fx` variants keeping
  `size_of<Fx>() == 64`, plus 11 `FxExt`-only variants across `chain_ext.blood`,
  `chain_ext_b.blood`, and `chain_wave3.blood`..`chain_wave10.blood`). The latest 10 additions
  include `SlowTime`, `BloomReverb`, `EnsembleChorus`, `SpectralPan`, `RhythmPump`,
  `PseudoStereo`, `DualFilter`, `TransformerSat`, `HarmonicFeedback`, and `AcousticBody`.
- **World, orchestral, folk, heritage, and atlas instruments (#86, #89, #100, #105, #114, #125, #126, #150, #151):**
  added five 8-instrument acoustic families (40 engines total) and wired 36 into the main catalog
  with 3D stage routing, seats, and original solo audition phrases:
  - `world/` (6 of 8): `shakuhachi`, `duduk`, `pan_flute`, `didgeridoo`, `singing_bowl`, `taiko`
    (`tabla` and `steelpan` remain standalone).
  - `orch/` (8 of 8): `tangent_clav`, `hammered_dulcimer`, `hurdy_gurdy`, `theremin`, `djembe`,
    `cajon`, `bass_clarinet`, `english_horn`.
  - `folk/` (8 of 8): `soprano_sax`, `flugelhorn`, `contrabassoon`, `alto_flute`, `harmonium`,
    `melodica`, `toy_piano`, `shamisen`.
  - `heritage/` (7 of 8): `bandoneon`, `tin_whistle`, `bansuri`, `bouzouki`, `guzheng`, `tam_tam`,
    `crotales` (`glass_armonica` remains standalone).
  - `atlas/` (7 of 8): `kora`, `pipa`, `lute`, `nyckelharpa`, `euphonium`, `bass_trombone`,
    `concertina` (`gamelan` remains standalone).
- **Luthier guitars, studio basses, and specialty keyboards (#97, #104, #116, #126, #142, #151):**
  added and wired 8 acoustic and electric `luthier/` guitars (`flamenco_guitar`, `parlor_guitar`,
  `manouche_guitar`, `twelve_string_electric`, `soapbar_guitar`, `octave_bass_guitar`,
  `surf_trem_guitar`, `doom_fuzz_guitar`), 8 `studio_keys/` basses and keyboards (`fretless_bass`,
  `slap_bass`, `five_string_bass`, `acoustic_bass_guitar`, `electric_grand`, `combo_organ`,
  `clavichord`, `tack_piano`), and promoted `single_coil_twang` into the main catalog (`banjo`
  remains standalone).
- **Modern and experimental polyphonic synths (#98, #109, #126):** added and wired 5 vintage and
  modern synth engines (`StringMachine`, `TapeKeys`, `PhaseDistSynth`, `AdditiveSynth`,
  `VectorSynth`; 16 catalog IDs) and 4 experimental synth engines (`GranularSynth`, `ChipSynth`,
  `PolyModalSynth`, `WaveguideSynth`; 16 catalog IDs), bringing playable `Piece` entries in `Synths` to 49
  (including `theremin`, alongside the 10 `Score` synths).
- **Steel drum (#94, thanks `@santissimoo`):** `steel_drum`, a hand-made C tenor pan with all 24
  notes from C4 to B5, fitted from public domain recordings (parametric partial tables only). Each
  note keeps its own octave bloom, hard strokes start sharp and settle, and repeated strokes ring
  into each other, so it can roll (`StruckSpec.adds_up`).
- **Tanpura (#107, thanks `@nrynss`):** standalone `Tanpura` four-string drone with a physically
  modeled curved jawari bridge (`pkg/sounds/synth/tanpura.blood`) and `tanpura_lab`, fitted from a
  CC0 1.0 recording (parametric scalars only). Kept outside the main catalog pending dedicated
  catalog wiring.
- **16 drum kit styles (#133, #151):** added 6 new `DrumKitStyle` voicings (`lofi_dusty`,
  `vintage_dry`, `breakbeat`, `afro_latin`, `industrial`, `dub_reggae`) across `DrumKit`, 3D stage
  routing, `lab drums`, and `Blood Drums` (10 to 16 styles, 41 pieces).
- **240 procedural SFX presets (#92, #93, #112, #120, #121, #126, #134, #138, #143, #151):** added
  everyday props (`PropFoley`), sci-fi (`SciFiFoley`), cinema (`CinemaFoley`), arcane
  (`ArcaneFoley`), workshop (`WorkshopFoley`), household (`HouseholdFoley`), earth elements
  (`ElementsFoley`), crowd (`CrowdFoley`, upgraded with a multi-voice SIMD formant engine), sports
  (`SportsFoley`), and suspense (`SuspenseFoley`) engines, and wired 97 new presets (including
  combat, fauna, vehicle, and 4 `RainThunderFoley` thunder/storm presets) into `sfx_catalog()`
  (143 to 240 across 27 categories: 212 rate-aware plus 18 tactile and 10 whoosh).
- **`CueSheet` and GM MIDI renderer (#128, #151):** added JSON-serializable `CueSheet` and
  `render_cue_sheet` (batched offline notes, drums, and SFX with pre-master stems and `SyncReport`
  JSON), a 128-program General MIDI Standard MIDI File Type 0/1 renderer (`render_midi_bytes`,
  `render_midi_file`, with 11 GM slots upgraded to newly wired instruments and CC4 hi-hat pedal
  support), and `./scripts/sounds render-midi` / `./scripts/sounds render-cues`.
- **Offline voice-repair suite, diagnosis, and 11 presets (#145):** added latency-compensated
  offline wrappers (`voice_mouth_declick`, `voice_mouth_declick_delta`, `voice_derustle`,
  `voice_debuzz`, `voice_dewhine`, `voice_spectral_deess`, `voice_azimuth_align`),
  `voice_diagnose` (`VoiceDiagnosis` JSON), tail-safe trailing-sibilance adaptive de-essing, 3 new
  `CleanPreset`s (`close_mic_dry`, `podcast_broadcast`, `field_rescue`, bringing the total from 8
  to 11), and `voice-clean` flags `--diagnose`, `--auto`, `--mouth-declick` (with
  `mouth_clicks.wav` under `--removed`), `--derustle`, `--debuzz`, `--dewhine`,
  `--spectral-deess`, and `--azimuth`.
- **6 new `band` charts (#139):** added `basalt_pass`, `iron_milonga`, `rain_on_copper`,
  `salt_vespers`, `cold_telemetry`, and `monsoon_courtyard` (28 to 34 charts total, keeping all
  prior chart IDs and reference hashes intact).
- **7th live piano model (#122):** added `close_grand` (model `6`) to `sounds.live`,
  `blood-piano`, `Blood Piano.app`, and the freestanding `wasm32` `AudioWorklet` (`bs_piano.wasm`),
  so all 7 procedural pianos run live with zero allocations.
- **Repository guards (#99, #118):** added a tracked-file git conflict-marker guard and a raw
  `f32x4.fma` guard (enforcing `ft_mul_add4`), and split `tools/sounds_ctl/guards_code.blood`.

### Changed

- **Toolchain (#108):** bumped the pinned Blood compiler from `0.0.29` to `0.0.30` (requires Apple
  Clang 17+ on macOS arm64 and Clang 18+ on Linux arm64; Clang 16+ on x86_64).
- **Solo violin with a measured bow stroke (#22, thanks `@santissimoo`):** `solo_violin` takes over
  a string that still moves. After a slow, calm stroke the upper partials return first and the
  lower ones fill in as the bow gathers speed; in quicker or vibrated playing everything returns
  together with more grain and a short lift at the end of quick strokes. Vibrato carries across
  notes, held notes move, and a slur no longer pops at a block boundary. Fitted from five notes of
  an openly licensed recording (parametric table only, 808 bytes); `BowStrokeSpec` holds the
  controls, neutral by default. `bowed_cello` and `chamber_strings` sound as before.
- **Viola with the new bow stroke (#113, thanks `@santissimoo`):** `viola` stops a string when the
  next stroke starts on it, speaks at once after a short pause, and carries vibrato from the first
  moment of a phrase, with its own bow-hair table and fuller tone around E4 and F#5. No new data.
- **Instrument, drum, and vocal voicing refinements (#97, #103, #114, #116, #124, #129, #140, #141, #150):**
  refined guitars and world plucks, non-jazz drum kits and percussion, choirs and solo voices (plus
  7 dedicated choir audition phrases), electric-guitar audition phrases and raw gain, 6 studio
  horn/wind presets (`tenor_sax`, `scream_sax`, `bari_sax`, `ocarina`, `brass_section`,
  `trombone`), texture and hybrid engines, `koto`, `tonewheel_organ`, `pedal_steel`, `tam_tam`,
  `tubular_bells`, `bass_clarinet`, `hurdy_gurdy`, `contrabassoon`, and `tabla`.
- **Agent skill links (#146, thanks `@timmo001`):** switched links in `skills/blood-sound/` pointing
  outside the skill directory to full GitHub URLs so the skill works standalone when copied out of
  the repository.
- **`inspect` default title (#151):** defaulted `lab inspect` sheet titles to the input WAV
  basename instead of its full filesystem path (explicit `--title` is preserved).

### Performance

- **Full-engine `wasm32` FMA sweep (#95, #111, #118):** replaced raw `std.simd.f32x4.fma` calls
  with `ft_mul_add4` across DSP, `live/`, and `plugins/` for faster WebAssembly rendering with zero
  native bit-diff.
- **Lossless synth and DSP speedups (#95, #111, #118, #136, #148):** accelerated choirs (including
  whisper choir), wavetable, FM, IR reverb, modern synths, combo organ, bowed strings, studio
  basses, `nyckelharpa`, horns, winds, drums, and bass bi-amp with fixed-array hot paths and SIMD
  while keeping reference renders bit-identical.
- **CI test sharding (#135, #151):** switched Linux CI to disjoint exact test shards instead of
  file shards, and updated the aggregator job condition to `!cancelled()`.

### Fixed

- **Catalog audit (209/209 OK) (#117, #131, #140):** cleared all 10 poly-synth audit flags, 15
  extended-catalog audit flags (and lifted `single_coil_twang` gain), texture/hybrid QA flags, and
  `brass_section` low-end warmth (`THIN` flag) with zero audit-threshold edits.
- **Latched per-note horn growl and sax headroom (#129):** cleared per-note `TouchAxis.Speed` growl
  on the next `NoteOn` (while keeping channel-global `Speed` sticky for DAW CC control), tamed
  growl flutter spikes, and added a zero-allocation soft-knee ceiling on studio tenor, bari, and
  scream sax.
- **SFX sub-block flush and peak headroom (#112, #134, #138):** gated sub-block flush on refined
  SFX presets and tightened peak headroom across newly refined foley and weather presets.

## [0.2.0] - 2027-01-01

Targets Blood `0.0.29`. Expands the catalog to 123 instruments across 11 families (113 playable in
`Piece` and `catalog_render`, plus 10 `Score` synths), 59 `Chain` effects (plus 10 standalone
streaming vocal and audio-repair effects), 40 DAW plugins (12 instruments and 28 audio effects),
10 drum kit styles (41 pieces), and 143 procedural SFX presets (plus 24 standalone combat, fauna,
and vehicle presets), with no sampled notes.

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
  `close_grand`, `erhu`, `bagpipe`, `handpan`, `dan_tranh`, and default `music_box` stay pinned to their dedicated engines.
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
- **Dan tranh (#78, thanks `@santissimoo`):** `dan_tranh`, a 16-string Vietnamese zither on movable
  bridges fitted from CC0 1.0 VCSL recordings (13 of 16 strings, parametric `StruckTable` data only).
  Bends and the `Place` and `Speed` lanes drive an upward-only left-hand press and shake behind the
  bridge (`StruckSpec.press_cents`), and `hit_lab struck` adds `--glide` and `--along` for sharp
  pluck-onset tracking and sympathetic ring-along modes.
- **Procedural SFX pack, foley realism, and 143-preset catalog (#12, #14, #15, #28, #55, #64, #73, #85, #88):**
  12 rate-aware procedural engines (explosion, impact, shatter, liquid, footstep, cloth,
  mechanical, ambience, `FartSynth`, `BodyFoley`, `FireFoley`, `RainThunderFoley`) plus `TactileSynth`
  (18) and `WhooshSynth` (10) unified in `sfx_catalog()`, `render_sfx_by_id()`, and
  `./scripts/sounds sfx`, alongside close-mic foley engines, 18 cinema/modal/friction texture
  synths, `render_ambience_loop`, `schedule_footsteps`, `schedule_bounces`, `schedule_heartbeat`,
  and `sfx_pack` / `sfx_farts` examples. Calibrated explosions, impacts, shatters, mechanical SFX,
  liquids, footsteps, cloth, ambience, flatulence/body foley, underwater bubbles, fire, and thunder
  against CC0 1.0 acoustic references (zero raw PCM retained), and added standalone procedural
  combat, fauna, and vehicle SFX engines (`combat.blood`, `fauna.blood`, `vehicle.blood`, 24 presets).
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
