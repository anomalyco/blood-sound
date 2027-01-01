# Procedural SFX & Foley Pack

Eight rate-aware, zero-allocation physical-modeling SFX synths in `pkg/sounds/phys/foley/`
(84 new presets, 100% procedural, `caps: []`, no sampled audio). Every synth implements `FoleyModel`,
supports `44100`, `48000`, and `96000` Hz via `prepare(rate)` and `render_*(spec, rate)`, and is
exposed through `sfx_catalog()` and `./scripts/sounds sfx` (alongside the 18 existing `tactile`
and 10 `whoosh` presets, 112 total).

## CLI (`lab sfx` / `./scripts/sounds sfx`)

```bash
./scripts/sounds sfx --list
./scripts/sounds sfx --list --category explosion --json
./scripts/sounds sfx cinematic_boom target/boom.wav --size 0.8 --dist 25 --vel 0.9 --seed 42
./scripts/sounds sfx gravel target/step.wav --shoe boot --rate 96000
./scripts/sounds sfx water_pour target/pour.wav --dur 2.5 --viscosity 0.1
./scripts/sounds sfx ocean_surf target/ocean.wav --dur 6.0 --loop --seed 7
./scripts/sounds loop-verify target/ocean.wav --lufs -18.0 --lufs-tol 4.0
```

Flags: `--vel`, `--size`, `--dist` (meters, explosions), `--dur` (seconds), `--viscosity` (0..1,
liquids), `--hardness` (0..1, impacts), `--pan` (-1..1), `--bounces` (0..6, impacts),
`--shoe sneaker|boot|heel|barefoot`, `--seed`, `--rate`, `--loop` (ambience only), `--raw`,
`--json`. Legacy `tactile` and `whoosh` presets are fixed at 48000 Hz.

## Synths and Presets (84 new)

| Synth | Category | Count | Presets |
| --- | --- | --- | --- |
| `ExplosionSynth` | `explosion` | 10 | `tight_blast`, `cinematic_boom`, `fireball`, `distant_rumble`, `metallic_breach`, `debris_collapse`, `shockwave_crack`, `underwater`, `cannon_shot`, `small_pop` |
| `ImpactSynth` | `impact` | 12 | `wood_heavy`, `wood_light`, `metal_anvil`, `metal_sheet`, `metal_pipe`, `stone_drop`, `concrete_slam`, `heavy_thud`, `door_slam`, `door_knock`, `body_fall`, `crate_crash` |
| `ShatterSynth` | `shatter` | 8 | `glass_pane`, `glass_bottle`, `ceramic_plate`, `ceramic_mug`, `ice_crack`, `lightbulb`, `mirror_crash`, `shard_scatter` |
| `LiquidSynth` | `liquid` | 10 | `single_drip`, `cave_drips`, `water_pour`, `thick_pour`, `splash_small`, `splash_heavy`, `bubbles`, `slosh`, `squirt`, `wet_splat` |
| `FootstepSynth` | `footstep` | 10 | `wood_floor`, `concrete`, `gravel`, `grass`, `snow`, `mud`, `puddle`, `metal_grate`, `carpet`, `stone_tile` |
| `ClothSynth` | `cloth` | 8 | `fabric_rustle`, `jacket_move`, `leather_creak`, `page_turn`, `zipper`, `velcro` (hook-and-loop tear), `cape_whip`, `rope_pull` |
| `MechSfxSynth` | `mech` | 16 | `metal_scrape`, `door_creak`, `pipe_groan`, `chain_rattle`, `spring_boing`, `gear_ratchet`, `steam_hiss`, `hydraulic_valve`, `servo_move`, `clock_tick`, `electric_spark`, `laser_pulse`, `power_up`, `power_down`, `alarm_beep`, `glitch_burst` |
| `AmbienceSynth` | `ambience` | 10 | `wind_breeze`, `wind_howl`, `indoor_draft`, `ocean_surf`, `stream`, `room_tone`, `hvac_hum`, `night_crickets`, `electric_hum`, `distant_city` |

## Blood API

- One-shot render at any `SampleRate`: `render_explosion`, `render_impact`, `render_shatter`,
  `render_liquid`, `render_footstep`, `render_cloth`, `render_mech_sfx`, `render_ambience`.
- Seamless cyclic ambience loop: `render_ambience_loop(preset, dur_s, seed, rate)`.
- Timeline scheduling: every preset enum exposes `.cue(at_s, vel, seed_tag)` for `SfxTimeline`.
  Use `schedule_footsteps(mut tl, FootstepWalkSpec { ... })` for multi-step walks/runs/sneaks with
  L/R alternation and `schedule_bounces(mut tl, preset, start_s, vel, first_gap_s, restitution, count, seed)`
  for gravity-restitution bounces. Render at non-48 kHz rates with `render_sfx_timeline_rate` after
  calling `synth.prepare(rate)`.
- Catalog lookup: `sfx_catalog()`, `sfx_catalog_find(id)`, `render_sfx_by_id(id, SfxRenderOptions { ... }, rate)`.
- Showcase example: `./scripts/sounds render sfx_pack target/sfx_pack.wav`, or build and run
  `./target/sfx_pack render-demos target/sfx_demos` for 18 standalone WAVs.