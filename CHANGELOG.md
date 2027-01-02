# Changelog

All notable changes to `blood-sound` are documented in this file.

## [Unreleased]

## [0.5.0] - 2027-01-02

Targets Blood `0.0.30`. Expands the engine to 260 catalog instruments across 11 families (250
playable in `Piece` and `catalog_render`, all 250/250 with live `.Studio` parameter automation, plus
10 `Score` synths), 337 procedural SFX presets across 44 categories (309 rate-aware across 42 foley
engines plus 18 `tactile` and 10 `whoosh`, 46 loopable), 26 drum kit styles (41 pieces), 200
`Chain` effects (189 compact 64-byte `Fx` variants plus 11 `FxExt`-only variants, alongside 10
standalone Wave-17 stereo effects) with 36 curated `FxRackPreset`s, 217 DAW plugins (38 instruments
and 179 stereo audio effects in CLAP, VST3, AUv2, and LV2), 8 embedded measured room impulse
responses (4 in `sounds.live`), 50 `band` charts, 16 `CleanPreset`s and 20 `ModPreset`s,
fitted-bank parametric `StudioChoir`, `StudioSinger`, `StudioWhisper`, and `StudioThroat` vocal
engines, a pure-Blood WORLD + hybrid CART/MLPG/PML parametric speech and `sing_text` engine, and an
optional pure-Blood `BSVP` v1 voice-pack runtime (with no bundled weights), with no sampled notes.

### Added

- **DAW plugin suite: 217 plugins (#272, #273, #284, #287, #304, #305):** expanded `plugins/`
  (`sounds.plugins`, `caps: []`, zero `unsafe`, `--rt-prefix bs_plug_rt`) from 185 to 217 plugins
  (38 instruments and 179 stereo audio effects) across CLAP, VST3, AUv2 (macOS arm64), and LV2
  (Linux, optional macOS), strictly append-only with `BSP1` state compatibility and all prior
  plugin indices, IDs, and AU subtypes preserved.
  - Added `Blood Nocturne` (`BsNc`, 8 presets: 7 in #272 plus `Handbells` appended at index 7 in
    #304) and `Blood Cadence` (`BsCa`, 6 presets: Semi-Hollow Electric, Muted Funk Electric,
    Shoegaze Glide Guitar, Short-Scale Flatwound Bass, Honky-Tonk Piano, and Bongo Set; #304).
  - Wrapped 30 zero-latency stereo audio effects (4 factory presets each): 10 Wave-14 effects in
    #272 (`Blood Vocal Throw Delay`, `Blood Ducked Reverb`, `Blood Slapback Tape`,
    `Blood Vocal Halo`, `Blood Parallel Crush`, `Blood Boxiness Tamer`, `Blood Sibilance Shaper`,
    `Blood Proximity Control`, `Blood Consonant Shaper`, `Blood Transition Wash`), 10 Wave-15
    effects in #304 (`Blood Pick Attack Shaper`, `Blood Envelope Phaser`, `Blood Pickup Morph`,
    `Blood Dynamic Tremolo`, `Blood Dynamic Air Shelf`, `Blood Expressive Vibrato`,
    `Blood Slew Shaper`, `Blood Texture Bed`, `Blood Stereo Guard`, `Blood Center Focus`), and 10
    Wave-16 effects in #304 (`Blood Dynamic Saturation`, `Blood Harmonic Sculptor`,
    `Blood Loudness Contour EQ`, `Blood Dynamics Restore`, `Blood Dynamic Width`,
    `Blood Transient Panner`, `Blood Ambience Extractor`, `Blood Cab Air Bloom`,
    `Blood Bounce Delay`, `Blood Cross-Mod Ring`).
  - Expanded `Blood IR Reverb` (`BsIr`) from 4 to 8 pre-prepared measured room IRs with
    zero-allocation switching, grew `Blood Drums` from 22 to 26 kits (#287), grew `Blood SFX` from
    33 banks (264 presets) to 41 banks (309 presets; #273, #284, #305), and raised the LV2
    `lv2:scalePoint` enumeration span cap from 32 to 64 so all `Blood SFX` bank labels are emitted.
- **200 `Chain` effects, 36 FX racks, and 10 standalone Wave-17 effects (#259, #266, #270, #275, #276, #297, #300):**
  added and wired 30 new real-time, zero-latency, zero-allocation, sample-rate-aware stereo effects
  into `Chain` and `fx_kind_catalog()` (170 to 200 total: 189 compact `Fx` variants keeping
  `size_of<Fx>() == 64`, plus 11 `FxExt`-only variants across
  `chain_wave3.blood`..`chain_wave17.blood`):
  - Wave 14 (#259, #266): `VocalThrowDelay`, `DuckedReverb`, `SlapbackTape`, `VocalHalo`,
    `ParallelCrush`, `BoxinessTamer`, `SibilanceShaper`, `ProximityControl`, `ConsonantShaper`, and
    `TransitionWash`.
  - Wave 15 (#270, #275): `PickAttackShaper`, `EnvelopePhaser`, `PickupMorph`, `DynamicTremolo`,
    `DynamicAirShelf`, `ExpressiveVibrato`, `SlewShaper`, `TextureBed`, `StereoGuard`, and
    `CenterFocus`.
  - Wave 16 (#276, #297): `DynamicSaturation`, `HarmonicSculptor`, `LoudnessContourEq`,
    `DynamicsRestore`, `DynamicWidth`, `TransientPanner`, `AmbienceExtractor`, `CabAirBloom`,
    `BounceDelay`, and `CrossModRing`.
  - Appended 12 curated `FxRackPreset`s (24 to 36): `vocal_throw_lead`, `close_mic_clarity`,
    `ambient_vocal_halo`, `transition_wash_riser`, `expressive_lead_guitar`, `funk_touch_guitar`,
    `silky_vocal_sheen`, `stereo_focus_guard`, `open_mix_revival`, `live_combo_room`,
    `kinetic_percussion`, and `gravity_echo_prism`.
  - Added 10 standalone, zero-latency Wave-17 stereo `Module + Effect` processors in
    `pkg/sounds/dsp/fx/` (210 total effect pool, ready for future `Chain` wiring; #300):
    `PowerSag`, `EmphasisDrive`, `MidSideTransient`, `MidSideGate`, `RtDeThump`, `RtCodecSmooth`,
    `EuclideanGate`, `TransientPitch`, `LcrFilterDelay`, and `ChordEcho`.
- **260 catalog instruments and new `cadence/` and vocal-pack families (#257, #281, #290, #307):**
  expanded the main catalog from 238 to 260 instruments across 11 canonical families (250 playable
  in `Piece` and `catalog_render`, plus 10 `Score` synths; 260/260 stage-mapped with dedicated 3D
  seats and original solo audition phrases):
  - Wired all 8 `nocturne/` instruments: `sarangi`, `appalachian_dulcimer`, `fortepiano`,
    `carillon`, `tongue_drum`, `alphorn`, and `quena` (#257), plus `handbells` (#307).
  - Added 8 `cadence/` instruments (#281) and wired 6 into the main catalog (#307):
    `semi_hollow_electric`, `muted_funk_electric`, `shoegaze_glide_guitar`, and
    `short_scale_flatwound_bass` (Strings), `honky_tonk_piano` (Pianos), and `bongo_set` (Mallets,
    normalized from `Percussion`). `pandeiro` and `flexatone` remain standalone.
  - Added 9 `VocalPackVoice` presets (#290) and wired 8 into `Voices` (#307): `choir_hum`,
    `choir_gregorian`, `choir_treble`, `choir_chamber_close`, `choir_frost_drone`,
    `choir_velvet_ooh`, `throat_khoomei`, and `throat_sygyt`. `solo_mezzo` remains standalone
    (16 standalone instrument engines total outside the main catalog, excluding `Chassis`).
- **Fitted-bank parametric vocal engines (#245, #265, #268, #294, #307, #310):** added
  zero-allocation, rate-aware `StudioWhisper` (6 depth-staged unvoiced whisperers for
  `choir_whisper` under `EngineGen.Studio`), `StudioChoir` and `StudioSinger` (wired under
  `EngineGen.Studio` and `stage_map.blood` for `choir_satb`, `choir_cathedral`, `choir_soprano`,
  `choir_alto`, `choir_tenor`, `choir_bass`, and `solo_singer`), and `StudioThroat` for biphonic
  overtone throat singing (Kargyraa, Khoomei, and Sygyt), routing `.Studio` `throat_singer` to
  `StudioThroat(.Kargyraa)` (#307, keeping `stage_map.blood` pinned so `salt_vespers` and
  `obsidian_monolith` stay bit-identical). Refined `solo_singer`, `choir_tenor`, and `choir_bass`
  voicing, breath, dynamics, and room blends (#294), and added vowel-safe F2/F3 valley EQ, a
  3-mode breathy-phonation fallback, `StudioSingerSpec.singer = 3` (lyric soprano), curated
  standalone `choir_alto` and `choir_soprano` rosters (with `choir_treble` rebalanced), and a
  strictly male 10-tenor + 10-bass `choir_gregorian` split (#310). All `EngineGen.Classic` renders
  remain unchanged.
- **Parametric speech and singing synthesis (#238, #261, #285, #295, #303, #308):** added a
  clean-room pure-Blood WORLD vocoder (`WorldVocoder`) and two-anchor parametric diphone tables
  (`SP6D`, fitted offline on CMU ARCTIC `train` splits with no raw PCM or neural weights), upgraded
  `speak_text` (`clarity > 0.15`) to a hybrid 5-state context-dependent CART (`SP7C`) + diphone +
  banded-Cholesky MLPG + GV/MS pipeline with PML noise-masked phase, and refined broadband phase
  masking, noise shaping, and F0 centering across male and female anchors (#285). Added
  word-boundary and function-word juncture flags on `PhonemeEvent.flags`, softer coda stop
  releases, unaspirated `/s/`-stop onsets, `sourdough` and `beige` pronunciation entries, and an
  optional zero-allocation `SP8G` residual GBDT trailer on refitted `sp_voice_{m,f}_cart.blood`
  tables (#303). Upgraded `sing_text` (`clarity > 0.15`) to a dry hybrid parametric singing engine
  combining `SP7C`/`SP6D` speech tables with fitted `VocBank` singing tables, maximal-onset
  syllabification, pre-beat consonant anticipation, coda-deferred melisma, and phrase breaths
  (#295), then refined it with unified PML/BAP noise accounting, analytic LF `Rd` glottal phase,
  a 63-tap Kaiser 24-to-48 kHz upsampler with anti-imaging taper, formant-warped vowel blending,
  improved consonant-to-vowel and `s+stop` articulation, `_`/`~` melisma hold tokens, expressive
  F0 transitions, and an internal per-chair synthesis seam (#308).
- **Optional `BSVP` v1 voice-pack runtime, CLI, streaming, and `CueSheet`/`Score` wiring (#239, #252, #263, #296):**
  added an optional, MIT-licensed, pure-Blood (`caps: []`, zero FFI, zero `unsafe`) `BSVP` v1
  inference runtime and offline converter (`./scripts/sounds voice-pack`,
  `labs/voice_pack_lab.blood`), plus `./scripts/sounds speak --pack <file.bsvp>` (`--list-voices`,
  `--voice`, `--temp`, `--rate`, `--lufs`, `--ceiling`, `--eos`, `--max-frames`, `--steps`,
  `--frames-after-eos`, `--no-norm`, `--raw`, `--json`), English text normalization,
  loudness/true-peak ceiling, SIMD acceleration, overwrite guards, and the user-conversion guide in
  `docs/voice-packs.md`. Added `VoicePackStream` (`VoicePack.stream`, `remaining`, `next_chunk`)
  with 12-frame warmup-latent continuity and reused decoder scratch buffers, cascaded 4x half-band
  (96 kHz) and mono-first rational polyphase 32-tap sinc resampling (44.1 kHz and arbitrary rates),
  chunked wide `q15` `i8` matvec, `Score.speak_pack`, `render_cue_sheet_with_voice_pack`,
  `Cue.voice`, and `render-cues --voice-pack` / `--voice`. **No model weights, tokenizers, voice
  embeddings, audio, or voice-cloning encoder code are bundled in this repository or release.**
- **String section tremolo and long high violins (#258, #286, thanks `@santissimoo`):** on
  `chamber_strings`, `Speed` above 0.6 turns a held note into bow tremolo (full at 1) with
  per-player stroke speeds, fresh string starts, and back desks joining in (11 violins, 7 violas,
  6 cellos); in MIDI files, CC92 (Tremolo Depth) and 0-based GM program 44 (Tremolo Strings) play
  it, and notes without tremolo sound as before (#258). On 0-based `note.channel` 4 (G3 to G7,
  with all 12 `chairs` and `back_desks`), `chamber_strings` plays its 11 violins alone, dividing
  held chords evenly with staggered bow turns, per-stroke arm weight, and staggered lifts so high
  chords between C5 and G6 can be held for a minute, while leaving all other channels unchanged
  (#286).
- **337 procedural SFX presets across 44 categories (#273, #274, #284, #291, #305):** added 8
  rate-aware `FoleyModel` engines (56 presets total): `DemolitionFoley`, `ClockworkFoley`,
  `StationeryFoley`, and `ElectricalFoley` (#274), plus `TabletopFoley`, `SignalsFoley`,
  `LaboratoryFoley`, and `SteamWorksFoley` (#291). Wired 45 new presets into `sfx_catalog()` (292
  to 337 across 44 categories: 309 rate-aware across 42 engines plus 18 `tactile` and 10 `whoosh`,
  46 loopable): 5 rescued presets (`cat_purr`, `whale_song`, `scuba_breath`, `buoy_bell`,
  `shadow_breath`; #273), 19 from demolition/clockwork/stationery/electrical (#284, including
  loopable `pocket_watch_tick`, `grandfather_pendulum`, `transformer_hum`, and `neon_buzz`), and 21
  from tabletop/signals/laboratory/steam works plus rescued `metronome_wood` and `paper_crumple`
  (#305, including loopable `metronome_wood`, `chemical_fizz`, `vacuum_pump_hum`, and
  `boiler_simmer`). The remaining 16 held presets stay directly callable on their standalone
  renderers.
- **4 new drum kit styles: 22 to 26 (#287):** added `post_rock`, `trip_hop`, `minimal_techno`, and
  `uk_garage` to `DrumKitStyle`, `Blood Drums`, and `stage_map.blood` `kit_route` (41 pieces; all
  22 prior kits unchanged).
- **4 new measured room and cathedral IRs: 4 to 8 (#242):** added `york_minster` (York Minster),
  `lady_chapel` (Lady Chapel, St Albans Cathedral), `dixon_studio` (Dixon Studio Theatre,
  University of York), and `hamilton_mausoleum` (Hamilton Mausoleum) from OpenAIR (CC BY 4.0,
  direct-stripped BFP16 stereo at 48 kHz, credited in `THIRD-PARTY-NOTICES.md`) to `MeasuredIr`
  and `band ir`. (`sounds.live` continues to expose the original 4 measured rooms.)
- **5 new `band` charts: 45 to 50 (#283):** added `lichen_ossuary`, `alkali_motel`,
  `moth_and_flax`, `slag_viaduct`, and `verdigris_ledger`, showcasing the `nocturne/` instruments
  and the 4 new OpenAIR measured room IRs.
- **Offline voice repair and vocal FX presets: 16 `CleanPreset`s, 20 `ModPreset`s (#262, #277):**
  added opt-in, default-off, zero-lag offline `natural_deess` and `wet_mouth_declick` (#262), plus
  `dialogue_dereverb` (two-stage STFT delayed complex linear prediction + 6-band RT60 late-reverb
  estimator), `adaptive_dehum` (auto-detecting fractional-Hz 50/60 Hz mains tracker with coherent
  subtraction and residual-gated notches up to 48 harmonics), and `room_tone_fill` (stationary
  ambient envelope extraction and deterministic gap fill), each with delta/residual output (#277).
  Added 3 `CleanPreset`s (13 to 16: `crisp_narration`, `dry_room_dialogue`, `field_dialogue`) and
  4 stereo `ModPreset`s (16 to 20: `velvet_double`, `cathedral_vox`, `tape_crooner`,
  `ghost_harmony`). All prior presets stay bit-identical.
- **CI lab-binary coverage:** added `voice_pack_lab`, `speech_lab`, and `vocal_lab` release builds
  to the `bins-labs` job in `.github/workflows/check.yml` (raising its timeout from 20 to 25
  minutes).

### Changed

- **Expressive `trumpet` player model and continuous control (#267, thanks `@santissimoo`):**
  added `HornConfig.player` (`0.0` by default, `1.0` on catalog `trumpet`) with breath-puff onsets,
  lip pitch settling, arched held-note brightness above 1 kHz, stepped slurs, clean re-tonguing,
  varied gaps and endings, subtle intonation offset, phrase-rest inhales, per-seed player identity,
  and one-third built-in room level (removing the 5 dB A5 resonance lift). Active `Pressure`,
  `Bright`, and `Bend` lanes (CC2/CC11, CC74, and pitch wheel in MIDI) take over directly from the
  built-in player with 1 dB/dB brightness coupling above 1.7 kHz, +/-9 dB `Bright` range leaving
  partials below 700 Hz untouched, and sub-20 ms response. Fitted tables, all other horns, saxes,
  and `brass_section` remain bit-identical.
- **Catalog and standalone instrument refinements (#249, #269, #271, #279, #292, #298, #302):**
  refined 27 catalog instruments across five passes: `oud`, `wc_folded_lead`, `gran_frozen_choir`,
  `euphonium`, and `bass_trombone` (#249); `high_gain_guitar`, `pedal_steel`, `surf_trem_guitar`,
  and `braam` (#269); `hollowbody_guitar`, `lead_guitar`, `acid_mono_bass`, `tonewheel_organ`,
  `tack_piano`, and `tape_strings` (#279); `slap_bass`, `vibraphone`, `toy_piano`,
  `twelve_string_guitar`, `djembe`, and `slide_guitar` (#292); and `soapbar_guitar`,
  `doom_fuzz_guitar`, `bridge_crunch`, `dark_brass_poly`, `tape_choir`, and `tape_flute` (#302).
  Also refined 11 standalone instruments: `handbells` (subsequently wired in #307), `gamelan`,
  `tabla`, `ney`, `glass_armonica`, `musical_saw`, and `angklung` (#271), plus `steelpan`, `cuica`,
  `jaw_harp`, and `berimbau` (#298).
- **Procedural SFX refinements (#250, #264, #278, #288, #293, #301, #309):** refined 42 catalog SFX
  presets across five passes: `debris_collapse`, `tight_blast`, `demolition_charge`, `cough`,
  `hiccup`, `sigh`, `carpet`, `hvac_hum`, and `wind_howl` (#264); `fire_campfire`, `fire_inferno`,
  `thunder_close`, `waterfall_roar`, `leaves_rustle`, `crate_crash`, `glass_bottle`,
  `train_tracks`, and `typewriter_key` (#278); `sword_clash`, `frying_sizzle`, `water_pour`,
  `power_drill`, `hammer_nail`, `train_whistle`, `deadbolt_lock`, `bowling_strike`, and
  `blender_whir` (#288); `cannon_shot`, `firework_burst`, `gravel`, `snow`, `reef_wave_crash`, and
  `cat_meow` (#301); and `cicadas`, `rain_roof`, `fabric_rustle`, `helicopter_rotor`, `door_slam`,
  `war_horn`, `transformer_hum`, `glass_pane`, and `keys_jingle` (#309). Also refined 15 standalone
  SFX presets: `crowd_laugh`, `crowd_shush`, `shadow_breath`, `scuba_breath`, `buoy_bell`,
  `horse_gallop`, `whale_song`, and `cat_purr` (#250, 5 wired in #273), plus `rubble_cascade`,
  `stopwatch_click`, `metronome_wood`, `paper_crumple`, `paper_tear`, `envelope_open`, and
  `short_circuit_pop` (#293, 2 wired in #305).

### Performance

- **Drum, cymbal, brush, and pluck hot loops (#244):** sped up `JazzDrums` / `Hv2Voice`, cymbal,
  wire-brush, and plucked-string hot loops (plus shared 4-wide `ft_fast_exp2_x4`) with strictly
  bit-identical output and zero public API changes.
- **Polyphase IR resampling and warm reuse (#282):** replaced per-frame trig calls in
  `rir_resample_sinc32` with exact rational polyphase 32-tap Blackman-Harris tables and added warm
  same-rate reuse in `IrReverb.prepare` and CLAP `plg_deactivate`/`plg_activate`.

### Fixed

- **100% live `catalog_params` parity and `.Studio` automation (#289, #299, #311, fixes #280, thanks `@lifeiscontent` for reporting):**
  matched `catalog_params` / `catalog_params_for` (plus new `catalog_params_for_spec(id, spec)`)
  and `Piece.lint()` to the actual rendering engine and `dry` flag, eliminating all completely
  deaf parameter lists, stripping inactive room sends when `dry: true`, and fixing stale
  `upright_bass` and piano/EP descriptors (#289). Wired zero-allocation live `SetParam`/`RampParam`
  automation across extended catalog instruments (#289, #307), 35 `.Studio` engines (#299), and the
  final 15 `.Studio` bowed (6) and mallet (9) engines plus opt-in comb `music_box` (#311),
  reaching **250/250** (100%) live `.Studio` catalog instruments with 0 empty lists. Expanded
  `HornEngine` (9 solo horns plus `brass_section`) from 2 keys to 30 (all 29 `HornRig` `exc.*`
  controls plus `out.gain_db`; 29 on `french_horn`, omitting `exc.bright_db`), expanded
  `harpsichord` and `choir_whisper`, and cleared all 34 remaining known-inactive extended-catalog
  keys (#311).
- **Timpani reset, load time, and voice stealing (#260, thanks `@santissimoo`):** made `timpani`
  replay bit-identically after `reset()` (including after a hand-stop), honored `ArmSkin.rel_hf`
  from the first roll, precomputed take brightness at 44.1/48/88.2/96 kHz to cut `Blood Mallets`
  load time, clamped `MalletEngineSpec.spot_db` to `0..18 dB`, dropped `push_timpani_roll` calls
  starting before 0, faded out stolen skins, and preferred stealing older voices from the same
  drum.
- **`CueSheet` grouping and MIDI note-off accuracy (#251, #253, #255, thanks `@mohak34`):** kept
  drums and notes in their normal groups when a cue effect wet mix is zero so pedal closes still
  choke open hi-hats (#251, closes #246), held overlapping same-pitch MIDI notes until their last
  release while preserving later All Notes Off events (#253, closes #247), and released zero-length
  melodic MIDI notes on their own tick in file order (#255, closes #248).
- **SFX click safety and sub-block bit-identity (#278, #288, #293):** tapered upper ratchet-wheel
  modes on `gear_train_wind` so auto-leveled renders stay click-free across 44.1/48/96 kHz (#293),
  and gated per-quantum control updates and denormal flushes on 64-frame boundaries across
  `ShatterSynth`, `VehicleSynth`, `ImpactSynth`, and the 7 foley engines touched in #288.
- **Voice-pack safety and stage drum-kit routing:** kept alphanumeric tokens such as `p360`,
  `h264`, `A100`, `mp3`, and `f32x4` intact in `vpk_normalize_text` instead of expanding trailing
  digits; checked every element per 1024-column block for non-finite (`NaN`/`Inf`) values in
  `vpk_matvec_i8_q15` (with zero heap allocations); required at least one `--voice` in
  `voice_pack_lab pack` (exit code 2 when omitted); and added `post_rock`, `trip_hop`,
  `minimal_techno`, and `uk_garage` to `stage_map.blood` `kit_route` (22 to 26 kits).

## [0.4.0] - 2027-01-02

Targets Blood `0.0.30`. Expands the engine to 238 catalog instruments across 11 families (228
playable in `Piece` and `catalog_render`, plus 10 `Score` synths), 292 procedural SFX presets
across 36 categories (264 rate-aware across 34 foley engines plus 18 `tactile` and 10 `whoosh`),
22 drum kit styles (41 pieces), 170 `Chain` effects (159 compact 64-byte `Fx` variants plus 11
`FxExt`-only variants) with 24 curated `FxRackPreset`s and the offline `fx` CLI, 185 DAW plugins
(36 instruments and 149 stereo audio effects in CLAP, VST3, AUv2, and LV2), 45 `band` charts,
13 `CleanPreset`s and 16 `ModPreset`s, a 36,000-word English speech G2P frontend with 16
`VoicePersona` presets, 7 fitted parametric vocal banks (2,880 rows), and `CueSheet` FX, bus
mixing, sidechain ducking, and `speak` cues, with no sampled notes.

### Added

- **DAW plugin suite: 185 plugins (#173, #183, #218, #237):** expanded `plugins/` (`sounds.plugins`,
  `caps: []`, zero `unsafe`, `--rt-prefix bs_plug_rt`) from 130 to 185 plugins (36 instruments and
  149 stereo audio effects) across CLAP, VST3, AUv2 (macOS arm64), and LV2 (Linux, optional macOS),
  strictly append-only with `BSP1` state compatibility and all prior plugin indices, IDs, and AU
  subtypes preserved. Added `Blood Horizon` (7 presets), `Blood Solstice` (6), `Blood Meridian` (6),
  `Blood Tanpura` (6), and `Blood Equinox` (7); appended Five-String Banjo to `Blood Guitar`, Bass
  Clarinet and Contrabassoon to `Blood Winds`, and Hurdy-Gurdy to `Blood World`; synced
  `Blood Bass` fingered and fuzz bass voicings; grew `Blood Drums` from 16 to 22 kits and
  `Blood SFX` from 24 banks (212 presets) to 33 banks (264 presets); and wrapped 50 new stereo
  audio effects (4 factory presets each, accurate PDC across 44.1/48/96 kHz, and default-silent
  `-160 dBFS` noise floors on tape/delay/codec effects).
- **170 `Chain` effects, 24 FX racks, and `fx` CLI (#154, #163, #165, #170, #176, #179, #184, #203, #223):**
  added and wired 40 new real-time, zero-allocation, sample-rate-aware stereo effects into `Chain`
  and `fx_kind_catalog()` (130 to 170 total: 159 compact `Fx` variants keeping
  `size_of<Fx>() == 64`, plus 11 `FxExt`-only variants across `chain_wave3.blood`..`chain_wave14.blood`):
  `BassEnhancer`, `CassetteDeck`, `EarlyReflections`, `OctaveFuzz`, `PolyOctaver`,
  `SpectralContrast`, `MidSideLimiter`, `LiveDeBleed`, `Barberpole`, `FormantShifter`,
  `SpectralDuck`, `SpectralMorph`, `MatchEq`, `TonalNoiseSplit`, `VocalEnsemble`, `MidSideDelay`,
  `DrumBus`, `AirBandEq`, `LiveDeSqueak`, `LiveDeWow`, `FetComp`, `OptoComp`, `VariMuComp`,
  `BbdDelay`, `DiffusionDelay`, `DrumEcho`, `StringResonator`, `RadioCodec`, `ResonanceTamer`,
  `LiveDeDropout`, `DiodeBridgeComp`, `MultibandClipper`, `AnalogLadder`, `FixedFilterBank`,
  `ShelfToneEq`, `StereoDetuner`, `AiryDouble`, `ReversePitchDelay`, `DistancePanner`, and
  `BandwidthRestore`. Added latency-compensated offline `apply_chain` / `apply_chain_mix`,
  `chain_push_by_name`, `parse_fx_chain`, 24 gain-staged `FxRackPreset`s across 6 categories, and
  `./scripts/sounds fx` (and split `tools/sounds_ctl/help.blood` out of `main.blood`).
- **Horizon, solstice, meridian, equinox, and nocturne instruments (#155, #158, #159, #188, #210, #236):**
  added five 8-instrument acoustic, historical, and world families (40 engines total), wired 26 of
  them plus `banjo` (and mapped GM program 105 to `banjo`) into the main catalog with 3D stage
  routing, seats, and original solo audition phrases:
  - `horizon/` (7 of 8 wired): `balalaika`, `charango`, `guqin`, `cimbalom`, `balafon`,
    `talking_drum`, `udu_drum` (`musical_saw` remains standalone).
  - `solstice/` (6 of 8 wired): `celtic_harp`, `chorded_zither`, `prepared_piano`, `pump_organ`,
    `sarod`, `bass_flute` (`jaw_harp` and `berimbau` remain standalone).
  - `meridian/` (6 of 8 wired): `santoor`, `uilleann_pipes`, `morin_khuur`, `cornet`, `mbira`,
    `timbales` (`angklung` and `cuica` remain standalone).
  - `equinox/` (7 of 8 wired): `viola_da_gamba`, `theorbo`, `hardanger_fiddle`, `saz_baglama`,
    `qanun`, `kantele`, `dizi` (`ney` remains standalone).
  - `nocturne/` (8 standalone, ready for a future wiring pass): `sarangi`, `appalachian_dulcimer`,
    `fortepiano`, `carillon`, `handbells` (held for a second voicing pass), `tongue_drum`,
    `alphorn`, and `quena` via `nocturne_catalog_entries()` and `render_nocturne`.
- **Blackwater, FAULT, SHEAR, and Chassis (#186, thanks `@gsimone`):** added three standalone
  playable percussion engines (`Blackwater`, `Fault`, and `Shear`) and a shared eight-mode
  sympathetic resonator effect (`Chassis`) under `pkg/sounds/synth/percussion/`, along with
  `docs/blackwater.md` and `examples/scores/blackwater.blood`.
- **Tanpura catalog wiring and expression (#164, #168, thanks `@nrynss`, closes #77):** wired
  `tanpura` (four-string drone with a physically modeled flat jawari bridge and cotton thread) into
  the main catalog with a stage seat and an original two-round solo phrase. Replaced the
  single-pole 16 kHz rolloff with a fourth-order 15 kHz lowpass ahead of the body split, split the
  per-string model into `pkg/sounds/synth/tanpura_string.blood`, added `Bright`, `Pressure` (palm
  mute), and `Bend` (up to 2 semitones of tension glide) plus six automatable `tanpura.*`
  parameters (`sa_key`, `first`, `jawari`, `pluck_at`, `body`, `gain_db`), and tightened CLI
  argument validation in `labs/tanpura_lab.blood`.
- **Bowed double bass and slurs under one bow (#231, thanks `@santissimoo`):** `bowed_bass` plays
  from C1 up on `SoloString` (`BowedKind.Bass`), fitted from CC0 1.0 recordings, with a stage seat
  and a solo phrase. Every stroke opens and closes naturally with per-stroke variation in color,
  start, and grip (`BowedStringSpec.hand`, `aim_c`), `Speed` above 0.7 plays a bow tremolo
  (`trem_from`), and every seed is another player (`player_var`). General MIDI program 44
  ("Contrabass") now plays `bowed_bass` instead of plucked `upright_bass`, which stays unchanged.
  Added `BowStrokeSpec.carry` (keeping sounding color, hair, and weight across slurs, including
  string crossings) and `ease_off_s` (lifting bow weight at note end), both off by default and on
  for `bowed_bass`.
- **Orchestral pizzicato section (#216, thanks `@santissimoo`):** `pizzicato_strings` is now a
  section where three to five players take every note, each plucking a measured string of their own
  with independent timing and touch. Double basses play from E1 up to the cellos, and violas have
  their own range between cellos and violins; pitch picks the group by default, or `note.channel` 1
  to 4 selects double basses, cellos, violas, or violins. The beat falls 28 ms after the note
  (`PizzicatoSpec.beat_ms`), or 16 ms in the `Blood Strings` plugin, with a new solo phrase for all
  four groups. `upright_bass` is
  unchanged.
- **Concert snare drum and closed rolls (#180, #221, thanks `@santissimoo`):** `Snare`,
  `SnareGhost`, and `Rimshot` in the `orchestral` kit now play a concert snare with wires on,
  fitted from CC0 recordings, instead of the field drum `RopeSnare` (which keeps its own piece).
  `DrumPartBuilder.roll` and `push_closed_roll` play a swelling closed roll, and held MIDI note 25
  (General MIDI 2 "Snare Roll") does the same in a MIDI file with aftertouch for strength. All
  Notes Off and All Sound Off stop it, and a zero-length note plays a single stroke.
- **Concert bass drum and wooden stick stroke (#181, thanks `@santissimoo`):** refitted
  `ConcertBass` (and `Kick` in the `orchestral` kit) from seven CC0 velocity layers so deep notes
  ring longer, and added an opt-in wooden snare stick stroke when `DrumHit.zone` is above 0.55.
- **22 drum kit styles (#173, #210):** added 6 new `DrumKitStyle` voicings (`boom_bap`, `sub_trap`,
  `neo_soul`, `synthwave`, `garage_rock`, `bossa_brush`) covering all 41 pieces across `DrumKit`,
  `StyleDrums`, 3D stage routing, `lab drums`, and `Blood Drums` (16 to 22 styles).
- **292 procedural SFX presets (#153, #166, #202, #210, #229):** added 9 new rate-aware foley
  engines (`RetroTechFoley`, `TransitFoley`, `PyroFoley`, `MedievalFoley`, `WinterIceFoley`,
  `WildlifeFoley`, `KitchenFoley`, `OceanFoley`, `CreatureFoley`) and wired 52 new presets
  (including refined `engine_idle`) into `sfx_catalog()` and `render_sfx_by_id()` (240 to 292
  across 36 categories: 264 rate-aware across 34 engines plus 18 `tactile` and 10 `whoosh`, with 5
  new seamless loopable presets including `underwater_bed`).
- **Speech G2P (36,000 words), prosody, and 4 new personas (#201, #233):** added a dedicated
  speech-only glottal source, balanced consonant bursts, two-stage damped formant transitions,
  non-uniform tract scaling, and 4 new `VoicePersona` presets (`narrator`, `alto`, `elder`,
  `announcer`; 16 total). Expanded the English frontend to a packed 36,000-word CMUdict lexicon
  (BSD 2-Clause, zero-allocation binary search) with a 26-letter CART letter-to-sound fallback,
  text normalization (numbers, ordinals, years, currency, percentages, times, abbreviations, units,
  acronyms), 76 context-aware homographs, weak forms, alveolar flaps, Klatt syllable durations, and
  continuous Fujisaki/ToBI pitch contours.
- **Parametric vocal table codec, offline fitter, and 7 fitted banks (#235):** added
  `pkg/sounds/synth/vocal/voc_table.blood` (576-byte `VocRow` codec, 128-bin hybrid envelope grid,
  formant-warped blending), offline `sounds.verify` fitters (`vocal_env.blood`, `vocal_sms.blood`),
  `labs/vocal_lab.blood`, and 7 `train`-only fitted parametric banks (`voc_soprano`, `voc_alto`,
  `voc_tenor`, `voc_bass`, `voc_solo_f`, `voc_solo_m`, `voc_throat`; 2,880 rows total, no sampled
  audio, credited in `THIRD-PARTY-NOTICES.md` section 1.6).
- **Offline voice repair and vocal layering v3 (#169):** added 9 latency-compensated offline
  wrappers, 2 new `CleanPreset`s (`archival_tape`, `live_stage_mic`; 11 to 13 total), wow and
  squeak detection in `voice-clean --diagnose` / `--auto`, 8 new `voice-clean` flags (`--debleed`,
  `--bleed-key`, `--desqueak` with `squeaks.wav` under `--removed`, `--dewow`, `--match-eq`,
  `--tonal-db`, `--noise-db`, `--air-db`), 6 new `ModPreset`s (`choir_stack`, `formant_dark`,
  `formant_bright`, `cassette_demo`, `octave_shimmer`, `intimate_air`; 10 to 16 total), and
  `voice-mod --list [--json]`.
- **`CueSheet` FX, bus mixing, sidechain ducking, and `speak` cues (#197):** added optional
  per-cue, bus, and master FX racks/chains (lag-0 latency-compensated), `speed` touch lane,
  raised-cosine fades, `kind: "speak"` cues, bus `gain_db`/`pan`/`mute`/`solo` and rate-aware
  sidechain ducking, `SyncReport.stems` metrics, and `render-cues` flags `--lufs`, `--master-fx`,
  `--stems-pre-fx`, and `--json`, keeping version-1 cue sheets bit-identical when omitted.
- **11 new `band` charts (#160, #232):** added `cinder_fandango`, `black_tarmac`,
  `obsidian_monolith`, `amber_caravan`, `jade_harbor`, `sunken_vault`, `tallow_tombeau`,
  `velvet_cistern`, `slate_archive`, `ochre_meridian`, and `thorn_causeway` (34 to 45 charts total,
  preserving all prior chart IDs and pinned reference hashes).

### Changed

- **One breath over slurs and trills (#178, thanks `@santissimoo`):** on `concert_flute`,
  `clarinet`, `oboe`, and `piccolo`, a slurred note now takes over the sounding color and breath
  noise and relaxes to its own in about 0.3 s (`WindProfile.breath_carry`, `breath_carry_s`), keeps
  the attack curve running, and lets pressure follow a new velocity in 0.12 s (`breath_lag_s`).
  Trills no longer alternate between two tone colors, and no two turns are alike. Separated notes
  are unchanged on `concert_flute`, `clarinet`, and `oboe` (while `piccolo` held and separated
  notes changed as noted below), and instruments built on `woodwind_profile` stay unchanged unless
  they opt in.
- **Livelier `piccolo` held notes (#178, thanks `@santissimoo`):** added a breath vibrato whose
  depth wanders within a note, a fuller swell, and a softer release (52 to 85 ms).
- **Timpani that roll (#240, thanks `@santissimoo`):** a stroke on a ringing `timpani` now adds to
  it (`ArmSkin`) instead of damping what came before, with two alternating hands, two-take mixing,
  and even brightening on crescendos. Swelling rolls work via `PartBuilder.timpani_roll`,
  `push_timpani_roll`, or aftertouch on a held MIDI note; release velocity above 0.75 stops the
  drum with the hand; loud strokes on the lowest drum borrow upper energy from the next drum up;
  and MIDI roll handling is split into `pkg/sounds/score/midi_roll.blood`.
- **`solo_violin` from close up (#241, thanks `@santissimoo`):** enabled slurs under one bow
  (`BowStrokeSpec.carry`), vibrato that opens, quickens, wanders, and relaxes with the bow
  (`vib_hand`), bow-weight release before leaving the string (`ease_off_s`), fraying quiet endings
  (`fade_at`), single-partial level balance (`level_hold`), uneven hair grip (`friction_db`), and
  varied slow-stroke openings (`open_var`).
- **Concert cymbals in the `orchestral` kit (#189, thanks `@santissimoo`):** `Crash` is now a pair
  of clash cymbals (chokeable with `decay` below 0.6 or GM 52 note length), `Ride` is a large
  suspended cymbal struck with a stick, and `Splash` is the same cymbal with soft mallets, fitted
  from CC0 recordings and ringing on two persistent `CyPlate`s with `CyBloom` and two-hand choking.
  `drum-jazz-lab fit-cym` gained `:clash`/`:mallet`, `--cut-floor`, and `--ring`. All other kits
  stay bit-identical.
- **Concert harp open ring and finger damping (#177, #213, thanks `@santissimoo`):** `concert_harp`
  now uses a 64-mode fitted parametric halo (`plk_harp_halo.blood`), per-string fundamental
  pulsing, pluck-to-pluck variation (strongest on short strings), softer high strings, a 10 ms
  attack with more finger contact, up to 48 ringing strings (up from 16), a `-2.5 dBFS` look-ahead
  limiter, and immediate finger damping with a faint knock at full `Pressure`. Exposed via opt-in
  `PluckedSpec` fields and `PluckedSpec.open_harp`; all other instruments render as before.
- **Instrument, drum, vocal, and SFX voicing refinements (#161, #167, #172, #174, #175, #182, #187, #191, #192, #193, #217, #222, #232):**
  upgraded `banjo`, `sitar`, `electric_bass`, `picked_bass`, `high_gain_guitar`, `tuba`,
  `harmonica`, `oboe`, `accordion`, `choir_soprano`, `choir_bass`, `vocal_tract`, 8 procedural SFX
  presets, 8 world/orchestral/folk instruments, electric pianos and studio basses,
  `doom_fuzz_guitar`, `bridge_crunch`, `single_coil_quack`, `octave_bass_guitar`, `fuzz_bass`,
  `jazz_guitar`, string-machine presets, `modal_bowed_plate`, `brushed_bronze`, 4 drum kits
  (`breakbeat`, `studio_tight`, `hyper_tight`, `cinematic`), 6 atlas/heritage instruments
  (`bass_trombone`, `bandoneon`, `bansuri`, `tam_tam`, `gamelan`, `glass_armonica`),
  `felt_upright`, `bass_clarinet`, `bassoon`, `contrabassoon`, `harmonium`, `melodica`,
  `soprano_sax`, `brass_section`, `singing_bowl`, `combo_organ`, and `hurdy_gurdy`. Trimmed
  `cold_telemetry` `capture_lufs` by 1.0 dB (`-16.2` to `-17.2`) for `-2.09 dBTP` headroom.

### Performance

- **Lossless engine-wide speedups (#152, #162, #171, #190):** reduced CPU with bit-identical audio
  output across plucked strings, choirs, vocal tract, FFT, spectral effects, convolver, 3D/hybrid
  rooms, stage capture, FDN and spring reverbs, acoustic luthier guitars, waveguide pianos,
  sympathetic strings, electric guitars, amps, linear-phase EQ, mic preamp, analog tape, 4x
  true-peak metering/limiting, and fractional delay.

### Fixed

- **Pizzicato and bowed-string follow-ups (#243, #254, thanks `@santissimoo`):** gave pizzicato
  double bass its own fingerboard-buzz scale and cello body curve, canceled delayed pizzicato
  players on `AllNotesOff`, replaced non-finite `PizzicatoSpec` fields with defaults and clamped
  timing/tuning bounds, and tightened live `Blood Strings` pizzicato timing (`beat_ms = 16`,
  `group_ms = 10`) without changing offline renders or plugin state; fixed mid-block cross-string
  slurs and same-frame `Pressure` touches on `bowed_bass` and `solo_violin` so every slur carries
  the preceding note's weight regardless of block offset, isolated `hardanger_fiddle` via
  `ars_plain_violin_spec()`, clamped `ease_off_s`, `trem_hz`, `aim_c`, and fray bounds, and reset
  vibrato hand state cleanly.
- **MIDI rendering accuracy (#207, #208, #214, #221, #230, thanks `@mohak34` and `@santissimoo`):**
  applied MIDI automation through the render tail, kept same-tick program changes in note order,
  honored the soft pedal before the first note, stopped MIDI snare rolls on All Notes Off / All
  Sound Off and zero-length notes, and rendered held MIDI notes through the final channel stop.
- **`Blood Piano` plugin MIDI controllers (#200, #209, thanks `@mohak34`):** kept CC7 volume and
  CC11 expression independent, and released restruck piano keys when sostenuto lifts.
- **CLI overwrite safety and validation (#198, #199, #215, #220, #228, thanks `@mohak34`):**
  prevented `voice-clean` residuals from overwriting recordings, rejected `voice-clean` output
  paths used as the residual directory, kept stem exports from overwriting the mix, prevented
  render reports from overwriting source files and mixes, and rejected unsupported sample rates in
  `voice-mod` studio effects.
- **Studio recording recovery (#227, thanks `@mohak34`):** stopped Studio from silently saving
  incomplete recovered recordings.
- **Blackwater timing and tail (#234, thanks `@gsimone`):** scaled frame pickup timing by sample
  rate and accounted for long `Blackwater` tails.
- **`breakbeat` true-peak headroom (#192):** eliminated `breakbeat` true-peak overshoot so it stays
  below `-1.0 dBTP` across sample rates and seeds.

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
