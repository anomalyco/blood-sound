<div align="center">
  <h1>blood-sound</h1>

**A code-first sound studio written in [Blood](https://github.com/anomalyco/blood).**

[Quick start](#1-render-from-the-command-line) · [Library](#2-write-music-in-blood) · [Live piano](#5-play-it-live) · [Agent skill](skills/blood-sound/SKILL.md) · [Glossary](docs/GLOSSARY.md)

</div>

> [!WARNING]
> **blood-sound is early (`0.1.0`) and will change a lot, with no backward compatibility before `1.0`.**
> It targets Blood `0.0.29`.

Write music, foley and room sound in code. blood-sound has 74 instruments, 9 drum kits,
mechanical keyboards, interface clicks and whooshes, 3D rooms with microphones and tape, and a voice
suite that repairs speech and reads its melody. It also runs as a playable MIDI piano, on macOS or in
a 1.93 MB WebAssembly module. The repository ships no audio files and no raw PCM note samples: every
note is synthesized. The same source and seed render the same WAV offline, and built-in checks
measure the result and draw it as a PNG, so you can verify a sound without playing it.

## What's inside

- **Instruments.** 6 pianos, 16 strings, 10 horns, 8 woodwinds, 10 mallets, 6 keys and organs,
  10 synths and 8 hybrids, plates and found objects. Drums cover 41 pieces in 9 styles.
- **Foley.** `MechKeyboard` types text at human cadence on 10 switch presets. `TactileSynth` has
  18 clicks, taps and latches. `WhooshSynth` has 10 whooshes that can follow a spring animation.
- **Rooms.** `Room3d` places sources and microphones in a 3D room, with early reflections, a
  32-line reverb, 4 measured impulse responses, preamps and tape.
- **Voice.** 8 repair presets, 10 voice effects, melody and beat transcription, and prosody
  extraction with word alignment.
- **Composition.** `Piece` arranges songs in beats. `Score` lays out cues, loops and trailers.
  28 finished charts show what they can do.
- **Checks.** Loudness, true peak, clicks, stereo and loop seams in one `QaReport`, plus
  `1440x900` PNG sheets.

## Requirements

- **Blood `0.0.29`**, from the
  [release page](https://github.com/anomalyco/blood/releases/tag/v0.0.29). `workspace.blood` pins it.
- **Clang 16+ and `lld`**. The WebAssembly build also needs `wasm-ld`.
- **macOS on Apple Silicon** for `blood-piano` and `Blood Piano.app`. Everything else also runs on
  Linux x86_64.

`scripts/sounds` finds the compiler through `BLOOD_BIN`, then `PATH`, then `~/.local/bin/blood`.

## Five ways to use it

### 1. Render from the command line

```sh
git clone https://github.com/anomalyco/blood-sound.git
cd blood-sound
./scripts/sounds render dsl_demo target/combo.wav
./scripts/sounds spec target/combo.wav target/combo.png
```

The first command compiles a short jazz combo piece and writes a 24-bit WAV. The second draws its waveform,
spectrum and loudness. Neither one opens an audio device.

```sh
./scripts/sounds instruments                                     # all 74 instruments and 9 kits
./scripts/sounds compose bowed_cello --out target/cello.wav --sheet target/cello.png
./scripts/sounds drums --list                                    # 41 pieces, 9 styles
./scripts/sounds band list                                       # 28 charts
./scripts/sounds band still_brass target/still_brass.wav
./scripts/sounds render bgrep_groove target/groove.wav
./scripts/sounds qa target/groove.wav --lufs -16.5 --json
```

### 2. Write music in Blood

`sounds` itself declares zero capabilities (`caps: []`). Add `sounds.io` with `caps: [.Fs]` for
the seven filesystem helpers (`read_wav`, `write_wav`, `write_wav_mono`, `write_wav_i16`,
`render_wav`, `render_loop_wav`, and `load_kit_dir`), or omit it and pass
`sounds.encode_wav_i24(buf)` to `std.sys.Fs.write` yourself.

```blood
Package {
    name: "app"
    entry: "app.main"
    caps: [.Fs, .Stdio]
    deps: [
        Dep {
            name: "sounds"
            source: .Git {
                url: "https://github.com/anomalyco/blood-sound.git"
                tag: "v0.1.0"
                path: "pkg/sounds"
            }
        }
        Dep {
            name: "sounds.io"
            source: .Git {
                url: "https://github.com/anomalyco/blood-sound.git"
                tag: "v0.1.0"
                path: "pkg/sounds/io"
            }
            caps: [.Fs]
        }
    ]
}
```

A `Piece` holds a tempo map and named parts. Positions and lengths are in beats.

```blood
pub fn render_sketch(out_path: str) needs { std.sys.Fs } fails { sounds.SoundError } {
    let clock = sounds.BeatClock.new(92.0, 2)
    let piano = sounds.PartBuilder.new("piano", "jazz_grand")
    piano.motif(0.0, sounds.Motif.chord([50u8, 57u8, 60u8, 64u8, 65u8], 3.6, 0.56))
    piano.motif(4.0, sounds.Motif.chord([55u8, 59u8, 64u8, 65u8, 69u8], 3.6, 0.52))

    let piece = sounds.Piece.new("sketch", move clock)
    piece.tail_s = 1.2
    piece.add_part(move piano)
    let buf = piece.render(sounds.SampleRate.studio())?
    sounds.io.write_wav(out_path, buf)?
}
```

Without `sounds.io` (keeping the `sounds` dependency at zero `caps`), encode the WAV bytes in memory:

```blood
pub fn render_sketch_pure(out_path: str) needs { std.sys.Fs } fails { sounds.SoundError, std.sys.IoError } {
    let clock = sounds.BeatClock.new(92.0, 1)
    let piano = sounds.PartBuilder.new("piano", "jazz_grand")
    piano.motif(0.0, sounds.Motif.chord([50u8, 57u8, 60u8, 64u8, 65u8], 3.6, 0.56))
    let piece = sounds.Piece.new("sketch", move clock)
    piece.add_part(move piano)
    let buf = piece.render(sounds.SampleRate.studio())?
    std.sys.Fs.write(out_path, sounds.encode_wav_i24(buf))?
}
```

[dsl_demo.blood](examples/scores/dsl_demo.blood) builds a full arrangement with tempo changes,
pedaling and brushes. [piano_solos.blood](examples/pianos/piano_solos.blood) contains three
original solo pieces.

### 3. Make keyboard and interface sounds

```blood
pub fn render_typing(out_path: str) needs { std.sys.Fs } fails { sounds.SoundError } {
    let tl = sounds.SfxTimeline.new(3.0)
    let switches = sounds.SwitchPreset.Cream.to_u16()
    sounds.schedule_typing(mut tl, "hello, world\n", 0.05, 96.0, switches, 7, 0.16)
    tl.sort()

    let keyboard = sounds.MechKeyboard.new()
    let raw = sounds.render_sfx_timeline(mut keyboard, tl, 7)
    sounds.io.write_wav(out_path, sounds.normalize_sfx_peak_rms(raw, -22.0, -3.0))?
}
```

This types at 96 words per minute, with key releases, uneven timing and stereo placement across the
keyboard. `TactilePreset.LockLatch.cue(0.5, 0.8)` makes a single interface sound for a
`TactileSynth`. `WhooshSynth.from_spring` times a whoosh to a spring's stiffness, damping and mass.

### 4. Repair a voice and read its melody

```sh
./scripts/sounds voice-clean take.wav target/clean.wav --preset narrator
./scripts/sounds prosody target/clean.wav --text "the words you said" --sheet target/prosody.png
```

The same steps in Blood:

```blood
pub fn clean_and_read(take_path: str, out_path: str, words: str) -> str
needs { std.sys.Fs } fails { sounds.SoundError, sounds.VoiceError } {
    let take = sounds.io.read_wav(take_path)?
    let cleaned = sounds.clean_voice(take, sounds.CleanPreset.Narrator.spec())?
    sounds.io.write_wav_mono(out_path, cleaned.audio)?

    let mono = sounds.voice_mono_input(cleaned.audio)
    let rate = sounds.voice_rate(cleaned.audio)
    let pitch = sounds.track_pitch(mono.view_of(), rate, sounds.PitchSpec {})
    let prosody = sounds.extract_prosody(mono.view_of(), rate, pitch, sounds.ProsodySpec {})
    sounds.align_transcript_text(mut prosody, words)
    sounds.prosody_summary_table(prosody)
}
```

The result lists phrases, syllables, stress, key and tempo. `sketch_song` can turn them into an
accompaniment.

### 5. Play it live

All 6 pianos share one allocation-free engine with a C ABI.

```sh
./scripts/sounds live-wasm           # target/live/bs_piano.wasm (+ LICENSE, THIRD-PARTY-NOTICES.md)
node live/web/piano_worklet_test.mjs target/live/bs_piano.wasm
./scripts/sounds live-build          # static library and header, plus blood-piano on macOS
make -C live/macos/app               # target/live/Blood Piano.app
```

In the browser, serve `bs_piano.wasm` beside [piano_worklet.js](live/web/piano_worklet.js) and start
it from a click or key press:

```js
const ctx = new AudioContext();
await ctx.audioWorklet.addModule("piano_worklet.js");
const piano = new AudioWorkletNode(ctx, "blood-piano-processor", {
  numberOfInputs: 0,
  outputChannelCount: [2],
});
piano.connect(ctx.destination);

piano.port.onmessage = ({ data }) => {
  // kind 1 is note on, data1 is the MIDI key, data2 is the velocity
  if (data.type === "ready") piano.port.postMessage({ type: "event", kind: 1, data1: 60, data2: 96 });
};
const wasmBytes = await (await fetch("bs_piano.wasm")).arrayBuffer();
piano.port.postMessage({ type: "init", wasmBytes, model: 0 }); // model 0 is jazz_grand
```

[live/README.md](live/README.md) covers the C ABI, MIDI map, knobs and measured latency.

**Sounds Studio** is a local web app for recording and cleaning a voice, comparing takes blind and
building arrangements. Run `./scripts/sounds studio serve` and open `http://127.0.0.1:8533`.

**Working with an agent?** Point it at [skills/blood-sound](skills/blood-sound/SKILL.md). The skill
covers the commands, the composition APIs and how to check a render without playing it.

## How this relates to `pkg/audio`

Blood ships its own [`audio`](https://github.com/anomalyco/blood/tree/dev/pkg/audio) package. Use it
for buffers, resampling, filters, a compact synth rack, voice activity detection and loudness checks
inside an app. Use blood-sound for modeled acoustic instruments, drum kits, foley, 3D rooms, voice
repair and long arrangements. The two overlap in WAV handling, filters and the `Score` API, but
neither depends on the other and their types are not interchangeable.

## Workspace

| Path | Package | Role |
| --- | --- | --- |
| `pkg/sounds/` | `sounds` | Instruments, foley, rooms, voice, composition and pure WAV codecs (`caps: []`) |
| `pkg/sounds/io/` | `sounds.io` | Filesystem WAV read/write, score bounce-to-WAV and kit loading (`caps: [.Fs]`) |
| `pkg/sounds/verify/` | `sounds.verify` | Loudness checks, perceptual scoring, fitting and PNG sheets |
| `pkg/sounds/stage/` | `sounds.stage` | The 28 charts, stage setups and phrases |
| `cli/` | `sounds_cli` | `lab`, `band` and `ab_pack` |
| `examples/` | `sounds_examples` | Runnable scores, pianos and foley |
| `labs/` | `sounds_labs` | Fitting and calibration tools |
| `live/` | `sounds.live` | C ABI piano engine, macOS host and WebAssembly |
| `studio/` | `sounds_studio` | Sounds Studio server and web app |
| `tools/sounds_ctl/` | `sounds_ctl` | The runner behind `scripts/sounds` |

All 10 workspace members are listed in `workspace.blood`. The four `pkg/` libraries contain no
`unsafe`, no C FFI and no live host `provide`: `sounds` and `sounds.verify` (plus `sounds.live`) are
strictly `caps: []`, `sounds.io` declares `caps: [.Fs]`, and `sounds.stage` declares
`caps: [.Fs, .Stdio, .Env, .Scheduler]`.

## Verification and docs

`./scripts/sounds check` is the main gate: it compiles, lints, tests and checks the rules below.
`./scripts/sounds pkg-smoke` additionally builds and runs standalone external `.Git` consumers
(zero-cap `sounds` and the full four-package stack) against `HEAD`.

- [ARCHITECTURE.md](ARCHITECTURE.md): layers, the 64-frame audio kernel and the synthesis model
- [docs/GLOSSARY.md](docs/GLOSSARY.md) and [docs/style.md](docs/style.md): names and code conventions
- [CONTRIBUTING.md](CONTRIBUTING.md): setup, rules for generated tables and licensing
- [SECURITY.md](SECURITY.md): trust boundaries and how to report a vulnerability
- [CHANGELOG.md](CHANGELOG.md): release notes

## Credits

The instrument tables were fitted from openly licensed recordings. The recordings themselves are not
included. Thanks to the University of Iowa Electronic Music Studios, Alexander Holm (Salamander
Grand), Jeff Learman (jRhodes3d), Greg Sullivan, Versilian Studios, Karoryfer Samples, the TinySOL
authors and IRCAM, the Music Technology Group at Universitat Pompeu Fabra, Virtuosity Drums, FreePats,
Meta Open Sound and Neil Bickford. The measured rooms come from the BBC Maida Vale dataset and OpenAIR
at the University of York.

[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) lists every source, license and change. If you
redistribute the WebAssembly module, the piano app or anything else that embeds these tables or
rooms, ship those notices with it.

## License

[MIT](LICENSE). Fitted data and measured rooms carry the attributions in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
