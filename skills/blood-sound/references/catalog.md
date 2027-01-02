# Catalog

`./scripts/sounds instruments --json` prints the current list with descriptions. If this page and the
command disagree, trust the command.

## Instruments: 260 in 11 families

| Family | Count | IDs |
| --- | ---: | --- |
| Strings | 82 | `acoustic_bass_guitar` `acoustic_guitar` `appalachian_dulcimer` `balalaika` `banjo` `baritone_guitar` `bouzouki` `bowed_bass` `bowed_cello` `bridge_crunch` `celtic_harp` `chamber_strings` `charango` `chorded_zither` `cimbalom` `coil_guitar` `concert_harp` `dan_tranh` `doom_fuzz_guitar` `electric_bass` `erhu` `extended_drop_guitar` `five_string_bass` `flamenco_guitar` `folk_harp` `fretless_bass` `fuzz_bass` `guqin` `guzheng` `hammered_dulcimer` `hardanger_fiddle` `high_gain_guitar` `hollowbody_guitar` `hurdy_gurdy` `jazz_guitar` `kantele` `kora` `koto` `lead_guitar` `lute` `mandolin` `manouche_guitar` `morin_khuur` `muted_funk_electric` `neck_humbucker` `nyckelharpa` `nylon_guitar` `octave_bass_guitar` `oud` `parlor_guitar` `pedal_steel` `picked_bass` `pipa` `pizzicato_strings` `psaltery` `qanun` `resonator_guitar` `santoor` `sarangi` `sarod` `saz_baglama` `semi_hollow_electric` `shamisen` `shoegaze_glide_guitar` `short_scale_flatwound_bass` `single_coil_clean` `single_coil_quack` `single_coil_twang` `sitar` `slap_bass` `slide_guitar` `soapbar_guitar` `solo_violin` `surf_trem_guitar` `tanpura` `theorbo` `twelve_string_electric` `twelve_string_guitar` `ukulele` `upright_bass` `viola` `viola_da_gamba` |
| Synths | 59 | **`Piece` (49):** `acid_mono_bass` `add_crystal_bell` `add_ice_pad` `add_spectral_organ` `analog_drum_kit` `chip_arp_chord` `chip_pulse_lead` `chip_tri_bass` `chip_wave_bell` `dark_brass_poly` `dark_string_machine` `ensemble_brass_strings` `fm_brass_swell` `fm_glass_bell` `fm_slap_bass` `fm_tine_keys` `gran_broken_glass` `gran_cloud_pad` `gran_frozen_choir` `gran_shimmer_dust` `hollow_pwm_keys` `ks_detuned_keys` `ks_infinite_sustain` `ks_metallic_harp` `ks_obsidian_pluck` `modal_bowed_plate` `modal_dark_membrane` `modal_glass_marimba` `modal_hollow_pipe` `pd_glass_keys` `pd_hollow_pad` `pd_reso_bass` `sync_lead` `tape_brass` `tape_choir` `tape_flute` `tape_strings` `theremin` `vec_drifting_glass` `vec_hybrid_pluck` `vec_obsidian_pad` `vintage_string_ensemble` `warm_poly_pad` `wc_folded_lead` `wc_vactrol_pluck` `wide_unison_saw` `wt_evolving_pad` `wt_glass_keys` `wt_growl_bass` · **`Score` (10):** `analog_sub` `braam` `cinema_boom` `fm_pluck` `glass` `modal_glass` `modal_metal` `modal_wood` `reese` `swell` |
| Mallets | 27 | `balafon` `bongo_set` `cajon` `carillon` `celesta` `crotales` `djembe` `glockenspiel` `hand_chimes` `handbells` `handpan` `kalimba` `marimba` `mbira` `music_box` `singing_bowl` `steel_drum` `taiko` `talking_drum` `tam_tam` `timbales` `timpani` `tongue_drum` `tubular_bells` `udu_drum` `vibraphone` `xylophone` |
| Woodwinds | 23 | `alto_flute` `bagpipe` `bansuri` `bass_clarinet` `bass_flute` `bassoon` `clarinet` `concert_flute` `contrabassoon` `didgeridoo` `dizi` `duduk` `english_horn` `harmonica` `oboe` `ocarina` `pan_flute` `piccolo` `quena` `recorder` `shakuhachi` `tin_whistle` `uilleann_pipes` |
| Keys | 18 | `accordion` `bandoneon` `barrel_organ` `clavichord` `combo_organ` `concertina` `electric_grand` `felt_grand` `harmonium` `harpsichord` `melodica` `pipe_organ` `prepared_piano` `pump_organ` `tack_piano` `tangent_clav` `tonewheel_organ` `toy_piano` |
| Horns | 16 | `alphorn` `alto_sax` `bari_sax` `bass_trombone` `brass_section` `cornet` `euphonium` `flugelhorn` `french_horn` `muted_trumpet` `scream_sax` `soprano_sax` `tenor_sax` `trombone` `trumpet` `tuba` |
| Voices | 18 | `choir_alto` `choir_bass` `choir_cathedral` `choir_chamber_close` `choir_frost_drone` `choir_gregorian` `choir_hum` `choir_satb` `choir_soprano` `choir_tenor` `choir_treble` `choir_velvet_ooh` `choir_whisper` `solo_singer` `throat_khoomei` `throat_singer` `throat_sygyt` `vocal_tract` |
| Pianos | 9 | `close_grand` `felt_upright` `fortepiano` `honky_tonk_piano` `jazz_grand` `modal_grand` `rhodes_mk1` `waveguide_grand` `wurlitzer_200` |
| Hybrids | 3 | `bowed_glass` `bowed_piano` `bowed_vibes` |
| Found Objects | 3 | `mug_bowed` `mug_kit` `mug_struck` |
| Plates & Texture | 2 | `brushed_bronze` `brushed_piano` |

Of the 59 `Synths`, 49 are playable `Piece` entries (including `theremin` and GM-mapped
`analog_drum_kit`, notes 36 to 51) and 10 belong to `Score` (render those 10 with `Score` methods
or `render_instrument_notes`). All 250 non-`Score` entries work in `Piece`, `catalog_render` and
`catalog_params` (with live `SetParam`/`RampParam` automation on all 250/250 under `EngineGen.Studio`,
plus opt-in comb `music_box` when `use_comb_music_box: true`; use `catalog_params_for_spec(id, spec)`
to match a specific `engine` and `dry` setting, or pass `engine: .Classic` for classic descriptors).
Sixteen additional instrument engines stay outside the main catalog as standalone modules: 13 held
(`tabla` and `steelpan` in `world_catalog()`, `glass_armonica` in `heritage_entries()`, `gamelan` in
`atlas_entries()`, `musical_saw` in `horizon_catalog_entries()`, `jaw_harp` and `berimbau` in
`solstice_catalog_entries()`, `angklung` and `cuica` in `meridian_catalog_entries()`, `ney` in
`equinox_catalog_entries()`, `pandeiro` and `flexatone` in `cadence_catalog_entries()`, and
`solo_mezzo` via `vocal_pack_all_ids()` / `render_vocal_pack()`), and 3 percussion engines in
`pkg/sounds/synth/percussion/` (`Blackwater`, `Fault`, `Shear`, plus the
shared `Chassis` resonator; see
[docs/blackwater.md](https://github.com/anomalyco/blood-sound/blob/main/docs/blackwater.md)).

`./scripts/sounds compose <id>` renders a short phrase for any of the 260 (defaulting to
`EngineGen.Studio`). Add `--classic` for `0.1.0` engines, `--dyn` for soft, medium and loud, or
`--dry` to remove the room. `Chain` provides 200 rate-aware effects (189 compact 64-byte `Fx`
variants plus 11 `FxExt`-only variants, alongside 10 standalone Wave-17 stereo effects) and 36
curated `FxRackPreset`s (`./scripts/sounds fx`), and `plugins/` packages 217 DAW plugins (38
instruments, 179 effects; see
[plugins/README.md](https://github.com/anomalyco/blood-sound/blob/main/plugins/README.md)).

Organ channels: on `pipe_organ`, channel 0 is Great, 1 is Swell and 2 is Pedal. On `accordion`, channel
1 is the bass side. On `bagpipe`, channel 1 holds the drones, and so do keys below C4 on any channel.

`timpani` rings on under new strokes, and two hands take turns when they come fast. Roll with
`PartBuilder.timpani_roll` in a `Piece`, `push_timpani_roll` on a `Timeline`, or aftertouch on a held note in
a MIDI file (the harder the key is pressed, the louder the roll). The roll stops right before its end, so put a
stroke there. A note ends with a hand on the skin if its release velocity is above 0.75, `Pressure` rests a hand
there at any time, and `Bend` is the pedal.

`tanpura` has four open strings and no frets. Channels 1 to 4 pluck the first string (Pa), the two Sa
strings and the low Sa. On any other channel a key plucks the string nearest to it. Set the pitch of Sa
with the `tanpura.sa_key` parameter, and write the usual pattern with `tanpura_drone`.

## Drum kits: 26 styles, 41 pieces

Styles: `studio_tight` `jazz_brush` `jazz_stick` `punchy_funk` `electronic` `cinematic` `hyper_tight`
`orchestral` `chamber_folk` `metal` `lofi_dusty` `vintage_dry` `breakbeat` `afro_latin` `industrial`
`dub_reggae` `boom_bap` `sub_trap` `neo_soul` `synthwave` `garage_rock` `bossa_brush` `post_rock` `trip_hop` `minimal_techno` `uk_garage`

Pieces, written as `DrumPiece` variants:

- **Kit:** `Kick` `KickSub` `Snare` `SnareGhost` `Rimshot` `CrossStick` `TomHigh` `TomMid` `TomLow`
  `HatClosed` `HatPedal` `HatOpen` `HatHalf` `Ride` `RideBell` `Crash` `Splash` `Clap` `Shaker`
  `Cowbell` `BrushTap` `BrushSweep`
- **Orchestral and folk:** `FrameDrum` `Darbuka` `Conga` `Bongo` `Tambourine` `TambourineShake`
  `TriangleOpen` `TriangleMuted` `Woodblock` `Claves` `SleighBells` `Ratchet` `MarkTree` `BellTree`
  `FingerCymbal` `Gong` `Anvil` `ConcertBass` `RopeSnare`

`ConcertBass` (and `Kick` in `orchestral`) is struck with a soft beater, or with a wooden snare stick
when the hit sets `zone` above 0.55.

`Snare` in `orchestral` is a concert snare drum, made for rolls: see `roll` in
[first-piece.md](first-piece.md#write-a-drum-roll). `RopeSnare` is a field drum.

The `orchestral` kit has concert cymbals: `Crash` is a clash pair (GM 49 and 57, choked when `decay`
is below 0.6, see `clash_choke_decay`, or with GM 52, where a note of 0.15 s or more sets the ring),
`Ride` is a large suspended cymbal with a stick (GM 51 and 59), and `Splash` is the same cymbal with
soft mallets (GM 55). Repeat `Splash` 12 to 14 times a second with rising velocity, or use
`push_drum_roll`, for a roll that swells from nothing.

```sh
./scripts/sounds drums --style jazz_brush --out target/brushes.wav
```

## Foley and SFX: 337 catalog presets + `MechKeyboard`

Run `./scripts/sounds sfx --list` (or `--json`) to list all 337 named presets in `sfx_catalog`
across 44 categories: 309 rate-aware presets from 42 engines plus the 18 `tactile` and 10 `whoosh`
48 kHz presets. See [sfx-pack.md](sfx-pack.md) for every rate-aware preset ID and CLI flag.

- **`SwitchPreset` (10, `MechKeyboard`):** `BlackInk` `Cream` `HolyPanda` `BoxNavy` `Topre` `MxBrown` `Alpaca` `MxBlue`
  `SfxKit` `LaptopScissor`
- **`TactilePreset` (18):** `UiClick` `Detent` `ToggleOn` `ToggleOff` `LockLatch` `Shutter` `PopBubble`
  `PopIn` `PopOut` `WoodTap` `GlassTap` `MetalTap` `SoftThud` `PaperSlide` `SubDrop` `MicroRiser`
  `BgrepThock` `TabSwitch`
- **`WhooshPreset` (10):** `Whoosh` `Swish` `Zip` `Swipe` `ReverseWhoosh` `BgrepMotion` `SilkCloth`
  `WhipSnap` `DeepSubPass` `GlassSweep`

## `Score` sounds

- **`Rack` starting points:** `braun_kit` (drums), `warm_analog_sub` (bass), `glass_fm_pluck` (plucks
  and chords), `hardware_foley` (foley cues), `tension_riser` (risers)
- **`Rack` macros, 0 to 1:** `tight` `warm` `grit` `room` `punch` `bright`
- **One-shot specs:** `BoomSpec` `BraamSpec` `ReeseSpec` `GlassSpec` `SwellCue` `DrumSpec` `ModalSpec`

## Rooms

- **`Room3dSpec`:** `studio_30th` `vanguard_club` `dry_booth` `maida_vale`
- **`MeasuredIr`:** `maida_vale_5` `st_margarets` `guildhall` `heslington` `york_minster` `lady_chapel` `dixon_studio` `hamilton_mausoleum`
- **`MicModel`:** `Flat` `LargeTubeCondenser` `TubeCondenser` `VintageRibbon` `FigureEightRibbon`
  `SmallCondenser`
- **`TapeSpec`:** `ampex_300_15ips` `ampex_350_15ips_club` `clean_30ips` `bypass`

`maida_vale` is a modeled room. `maida_vale_5` is the recorded impulse response. The live piano calls
that same impulse response `maida_vale`.

Many fitted instrument tables (including `jazz_grand`), speaker-cabinet IRs and all eight measured
rooms carry CC BY attribution requirements. Ship
[THIRD-PARTY-NOTICES.md](https://github.com/anomalyco/blood-sound/blob/main/THIRD-PARTY-NOTICES.md) whenever you redistribute the WebAssembly
module, the piano app or anything else that embeds these tables, cabinet IRs or measured rooms.

## Charts: 50

- **Jazz and ensemble (19):** `quintet` `nonet` `clown` `trio` `tenor_ballad` `tenor_bop` `swing_drums`
  `brushes` `amber_lamp` `cedar_mode` `vanguard_waltz` `amber_lamp_w10` `cedar_mode_w10`
  `vanguard_waltz_w10` `late_rain` `blue_reed` `still_brass` `glass_alto` `tenor_bop_w10`
- **Chamber, folk and orchestral (9):** `salt_and_tradewind` `sunken_reliquary` `cinnabar_canyon`
  `highland_vigil` `belfry_of_ash` `millwright_waltz` `lanterns_in_the_hollow` `clocktower_lullaby`
  `night_trestle`
- **Dark miniatures (22):** `basalt_pass` `iron_milonga` `rain_on_copper` `salt_vespers`
  `cold_telemetry` `monsoon_courtyard` `cinder_fandango` `black_tarmac` `obsidian_monolith`
  `amber_caravan` `jade_harbor` `sunken_vault` `tallow_tombeau` `velvet_cistern` `slate_archive`
  `ochre_meridian` `thorn_causeway` `lichen_ossuary` `alkali_motel` `moth_and_flax` `slag_viaduct` `verdigris_ledger`

```sh
./scripts/sounds band highland_vigil target/vigil.wav
./scripts/sounds band highland_vigil target/vigil.wav --group-stems target/vigil_stems
./scripts/sounds band sections highland_vigil
```

## Live piano models

| Model | ID | | Room | ID |
| ---: | --- | --- | ---: | --- |
| 0 | `jazz_grand` | | 0 | `dry` |
| 1 | `felt_upright` | | 1 | `builtin` |
| 2 | `modal_grand` | | 2 | `maida_vale` |
| 3 | `waveguide_grand` | | 3 | `st_margarets` |
| 4 | `rhodes_mk1` | | 4 | `guildhall` |
| 5 | `wurlitzer_200` | | 5 | `heslington` |
| 6 | `close_grand` | | | |
