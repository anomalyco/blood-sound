# Style

This repository follows [Blood's style guide](https://github.com/anomalyco/blood/blob/dev/docs/style.md).
Read that first. This page covers only what is specific to blood-sound. Names come from the
[glossary](GLOSSARY.md).

`./scripts/sounds check` enforces the rules marked **checked**.

## Names

- Use the word a musician or engineer would use: `lid`, `felt`, `growl`, `drawbars`.
- Put the unit in the name: `_s`, `_ms`, `_ns`, `_hz`, `_db`, `_lufs`, `_dbtp`, `_cents`, `_st`,
  `_m`, `_beats`. A value from 0 to 1 needs no unit.
- Pick one time unit per API. `Piece` uses beats, `Timeline` uses seconds and `Score` uses
  nanoseconds. New ramps on a seconds API take `over_s`.
- Name a constructor for what it makes: `Rack.warm_analog_sub()`, `SpringSpec.gentle()`.
- Accept enums, not numeric codes or string IDs. Parse strings once, where they enter the program.
- Do not use an enum variant called `None`. Name the case, or return an `Option`.
- Do not use `-1` for "unset". Use `Option`.

## Functions

- After three arguments, or two of the same type, take a `Spec` struct with defaults.
- Fail with an error the caller can match. If input can be dropped or clamped, say so in the doc
  comment.
- `render_*` allocates and returns a buffer. `*_into` writes to the caller's buffer.
- Give every public item a one-line `///` comment that says what it does, with its units and range.

## Visibility

- Write `pub` or `priv` on every top-level item. **Checked.**
- `pub` is a promise to callers. In Blood `0.0.29` a `priv fn Type.method` is visible only in its own
  file, so a type used across files sometimes needs `pub` methods. Prefer a free `priv fn` when
  sibling files are the only callers.
- When an item is `pub` only for that reason, start its doc comment with `Internal:`.
- All of `pkg/sounds` shares `namespace sounds`. Give free private helpers the file's short prefix,
  such as `r3_` in `room3d.blood`, and list new prefixes in [AGENTS.md](../AGENTS.md).

## Layers

```text
core < dsp < phys < synth < voice < score < tests
```

A layer may use only the ones to its left. **Checked.** Put shared code in the lowest layer that needs
it. Command-line parsing belongs in `cli/`, `examples/` and `labs/`.

## Audio code

- **No allocation while rendering.** Mark render paths `@budget(max_heap_allocs: 0)` and allocate in
  `prepare`. The compiler enforces the budget, and the gate **checks** that every `Effect.process` has
  one.
- **Same output for any split.** Update controls when `ctx.lo == 0`, and finish a quantum when
  `ctx.hi == QUANTUM`. Rendering 64 frames at once or in pieces must match bit for bit.
- **Any sample rate.** Take a `SampleRate` in `prepare`. Use the filters in
  `pkg/sounds/dsp/cells.blood`, not constants for 48 kHz.
- **No denormals.** Add the `1.0e-18` bias in feedback paths. Use `fast_exp` for per-sample decays.
- **Finite in, finite out.** Replace NaN and infinity at the edge of the API.
- **Seed everything.** Take a seed as an argument. Never read a clock or a global random source.

## Silence

- Tests, scripts and examples never open an audio device. **Checked.** `live/macos/` is the only
  code that plays sound.
- Render to a WAV, then check the `QaReport` and a PNG sheet.
- Set `BLOOD_SOUND_SILENT=1` in automation. The live piano then refuses to start audio.

## Purity

- `pkg/sounds`, `pkg/sounds/verify` and `live/` keep `caps: []` and zero `std.sys`/`std.tasks`
  references; `pkg/sounds/io` keeps `caps: [.Fs]` and `pkg/sounds/stage` keeps
  `caps: [.Fs, .Stdio, .Env, .Scheduler]`. All of `pkg/` and `live/` forbid `unsafe` and live host
  `provide` blocks, and only `live/package.blood` declares `ffi`, for its exports. **Checked.**
- Do not commit audio, voice recordings or `studio-data/`.
- Do not edit generated files under `data/`. Record each new source, its license and what changed in
  [THIRD-PARTY-NOTICES.md](../THIRD-PARTY-NOTICES.md) in the same pull request.

## Files and prose

- Keep a `.blood` file to 750 lines without its tests, and 800 in total. **Checked.**
- Use US spelling and plain sentences. Do not use em dashes. **Checked.**
- State numbers you can reproduce, and give the command that produces them.
