# Blackwater, FAULT, SHEAR and Chassis

```sh
./scripts/sounds render blackwater target/blackwater.wav
./scripts/sounds qa target/blackwater.wav --lufs -17 --json
```

The [20-second example](../examples/scores/blackwater.blood) opens with two drum
strikes at the same velocity and nominal pitch. The second drum has eight times
the area. Listen for the time between the first head and the last, then the
longer release. Bronze enters at 3.44 s, the first horn at 6.25 s, the gong at
9.38 s and the press at 11.88 s. Only the gong and press drive Chassis.

## Playing the instruments

`Blackwater`, `Fault` and `Shear` implement `Playable`. Construct with a
`SampleRate`, then use `prepare` to change the stream rate or seed. Call
`set_spec` to change controls while preserving vibrations. Send `NoteOn`
or call `hit(key, velocity)` with velocity in (0, 1]. A second strike adds to
the sound. `NoteOff` leaves it ringing. Strike the key 48 notes higher to
damp that body while reflections continue. `AllNotesOff` clears everything.

| Instrument | MIDI | In ascending key order |
|---|---|---|
| Blackwater | 36 to 38 | Skins, bronze, horn |
| FAULT | 36 to 43 | Colossus (drum), Eclipse (gong), Continental (plates), Leviathan (hull), Goliath (bell), Atlas (concrete), Monument (cable), Extinction (rockfall) |
| FAULT | 48 to 55 | Mantle (kick), Hammer (press), Hide, Shard, Valve, Ratchet, Cable, Rubble |
| SHEAR | 36 to 43 | Ram, Split, Tank, Pawl, Vent, Drive, Beam, Roof |

These are standalone library instruments. The catalog, GM map and drum kit
styles are unchanged.

### Blackwater

```blood
let drum = sounds.Blackwater.new(sounds.SampleRate.studio())
drum.set_spec(sounds.BlackwaterSpec { skin_size: 4.0, skin_st: 12.0, distance: 0.0 })
drum.hit(36, 0.9)
let block = sounds.StereoBlock {}
drum.run(sounds.ProcessContext {}, mut block)
```

Four wavefronts cross the skins. A separate pressure pulse follows. Bronze
couples the flex of the center to the upper wash. The horn uses eleven reeds
with different pressure curves. Each body has 208 modes. Size scales travel
time and decay by its square root and lowers pitch by the same factor.
A fourfold increase in area and a 12-semitone pitch lift keep the reference
frequency fixed while the upper partials move. The dimensions here and in
FAULT describe perceived scale.

Use `BlackwaterSpec.clone_spec()` to edit a copy of the controls. `tail_s()`
reserves at least 46 seconds and extends the estimate for long plate or horn
decays and their reflections.

### FAULT and SHEAR

Use `sounds.Fault` for the instrument and `sounds.verify.Fault` for a
Pareto comparison failure when both packages are in scope.

Each FAULT strike starts two sets of modes in opposition. One dies away
faster, so the lower resonances can swell after the mallet has gone. Use
`Fault.pad(key)` and `set_pad(key, pad)` for individual size, tuning, strike
position, hardness, decay, level and frame coupling. `FaultSpec` controls the
whole bank. A hit transfers energy to one partner and the shared frame.

SHEAR alternates two mallets per pad. Ram and Drive damp the previous hit,
and Pawl closes Vent. `ShearSpec.brake` cuts the direct signal while the
hall continues. The example sequences the strikes directly.

## Chassis

This example processes the drum block from above. Prepare the effect once,
then call `process` for each block.

```blood
let fx = sounds.Chassis.new(sounds.ChassisSpec {
    material: .FloodedSteel, drive: 0.56, ring: 1.12, mix: 1.0,
})
fx.prepare(sounds.StreamSpec {})
let key = sounds.StereoBlock {}
let meter = sounds.Meter {}
fx.process(sounds.ProcessContext {}, key, mut block, mut meter)
```

`Chassis` implements `Module` and `Effect`. The stereo input in `block`
excites eight modes. The sidechain `key` is unused. With `mix: 1.0`, the
output contains only the vibrating frame. Keep feeding zero blocks after
the input stops to hear it decay.

| Material | Reference frequency | Nominal decay at `ring: 1` |
|---|---:|---:|
| CastIron | 54.75 Hz | 3.9 s |
| Concrete | 45.6 Hz | 1.7 s |
| Timber | 91.8 Hz | 1.08 s |
| Titanium | 109.7 Hz | 5.1 s |
| FloodedSteel | 36.72 Hz | 4.5 s |

Set `material: .Vacuum` to disconnect the structure. Use `reset` to clear stored energy.
