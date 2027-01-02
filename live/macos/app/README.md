# Blood Piano.app

A small native Mac window around the `sounds.live` piano engine: seven pianos, nine presets, ten rooms,
sixteen voicing knobs, three pedals, and an 88-key keyboard you can play with a MIDI controller, the
mouse, or the Mac's own keys. It is AppKit and C11 over the same `DspHost` as the `blood-piano`
command-line host, with no Xcode project and no dependencies.

## Build

```sh
make -C live/macos/app            # target/live/Blood Piano.app, signed ad hoc and verified
make -C live/macos/app selftest   # the same, then the silent self-test
```

Set `BLOOD_BIN` to choose the compiler, `OUT` to build elsewhere, `TARGET` for another architecture, and
`SIGN` to sign with an identity.
`tools/sounds_ctl` can offer this as one command by running `make -C live/macos/app` with the
`BLOOD_BIN` it already resolves; the Makefile builds `libbs_piano.a` itself through `../Makefile`.

## Silence

The app opens in **Ready** and touches no output device until you play a note, start an audition, send
it MIDI, or click the audio button. The note that opens the device is heard in full, late by as long as
the device took, and so is its release.

- `BLOOD_SOUND_SILENT=1` never starts an output. Keys, knobs, and pedals still move.
- `--require-audio` exits 2 when that variable is set.
- `--selftest` runs the engine, the DSP worker, and the app's controller through simulated IO. It shows
  no window and opens no CoreAudio and no CoreMIDI.
- `--preview out.png [width height] [--all] [--fit] [--ready]` draws the window into a PNG off screen.

## Files

| File | What it does |
| --- | --- |
| `bridge.c`, `bridge.h` | Owns the engine, CoreAudio, and CoreMIDI on a control thread; the UI only calls `bp_*` and polls |
| `Piano.swift` | The controller: notes, typing, pedals, presets, saved settings |
| `Spec.swift` | Names, ranges, and exact preset values, checked against the host's tables by the self-test |
| `Deck.swift`, `Controls.swift`, `Keys.swift`, `Theme.swift` | Layout, controls, keyboard and pedals, color and type |
| `App.swift`, `main.swift` | Window, menus, 60 Hz timer, command-line switches |
| `SelfTest.swift` | `--selftest` and `--preview` |
| `Regressions.swift` | The self-test's races and lifetimes: starting, stopping, handing over notes, quitting |
| `icon/make_icon.swift` | Draws `AppIcon.icns` |

The latency shown is the IO buffer plus one buffer of DSP hand-off, at the device's own sample rate. The
app never changes that rate, and sets the buffer size only when you pick one. "0 allocs" is counted on the
DSP thread through the process's malloc hook; if another tool already holds that hook the readout says
"allocs n/a" instead.