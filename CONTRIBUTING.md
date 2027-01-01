# Contributing to blood-sound

## Running the Gate

Install Blood `0.0.29` (pinned in `workspace.blood`) and run the workspace checks before opening a
pull request:

```sh
./scripts/sounds check
```

Useful targeted commands while iterating:

```sh
./scripts/sounds load
./scripts/sounds lint
./scripts/sounds dag
./scripts/sounds test --only <pattern>
./scripts/sounds pkg-smoke
./scripts/sounds live-wasm && node live/web/piano_worklet_test.mjs target/live/bs_piano.wasm
```

## Issues, Pull Requests, and Review

- Open an issue to report a bug, ask a question, or discuss a larger change before writing code.
  Report security vulnerabilities privately as described in [SECURITY.md](SECURITY.md).
- Keep pull requests focused on one change, include the relevant gate output, and note any
  intentional audio change with a `QaReport` or diff sheet.
- Follow [docs/style.md](docs/style.md) for code conventions and [docs/GLOSSARY.md](docs/GLOSSARY.md)
  for shared terminology. Expect review on design, invariants, and licensing before merge.

## Hard Invariants

- **Pure Blood libraries.** `pkg/sounds`, `pkg/sounds/verify`, and `live/` keep `caps: []` and zero
  `std.sys`/`std.tasks` references. `pkg/sounds/io` keeps `caps: [.Fs]` and `pkg/sounds/stage` keeps
  `caps: [.Fs, .Stdio, .Env, .Scheduler]`. All four `pkg/` libraries keep zero C FFI, zero `unsafe`,
  and zero live host `provide` blocks; `live/` keeps zero `unsafe` and zero live host `provide` (only
  its `@export` list in `live/package.blood` uses `ffi:`). Zero Python anywhere in the repository.
- **Strict DAG (six layers plus tests).** `pkg/sounds` compiles in prefix order:
  `core < dsp < phys < synth < voice < score < tests`, tests included. Lower batches never import
  higher batches. `./scripts/sounds dag` verifies both edges and isolated prefix compilation.
- **Zero-allocation audio kernel.** Control updates run on fixed `QUANTUM = 64`-frame boundaries.
  `Studio.render_block`, `Stream.process`, `Stream.process_from`, and DSP inner loops carry
  `@budget(max_heap_allocs: 0)`. Allocate in `prepare` or `Studio.set_events`, never in the kernel.
  Gate once-per-quantum updates on `ctx.lo == 0` and end-of-quantum updates on `ctx.hi == QUANTUM`
  to preserve sub-block bit-identity.
- **Silence on host machines.** Never play audio on speakers in tests, scripts, or examples. Render
  offline to deterministic WAV files and verify through `sounds.verify.QaReport` and `1440x900` PNG
  sheets. `live/macos/` is the sole interactive host and honors `BLOOD_SOUND_SILENT=1`.
- **File-size budget.** Keep every `.blood` file at or below 750 non-test lines and 800 total lines.
- **Explicit visibility and `priv` prefixes.** Write explicit `pub` or `priv` on every top-level
  item. Because `pkg/sounds` shares one flat `namespace sounds`, give new file-local helpers a
  unique `priv` prefix and register it in [AGENTS.md](AGENTS.md). Use free `priv fn` across sibling
  files.
- **Rate-aware synthesis.** New modules accept `SampleRate` in `Module.prepare(spec)` and use
  `pkg/sounds/dsp/cells.blood` instead of hardcoding `48000`. Fixed-rate 48 kHz engines adapt via
  `Resampled<P>`.
- **Style.** Use US spelling, plain prose, and no em dashes in comments, docs, or CLI output. Never
  commit `studio-data/` or real voice recordings.

## Generated Tables and Licensing (`data/`)

- Do not hand-edit files under `pkg/sounds/{dsp,phys,synth}/data/`.
- Breath rows and trumpet EQ in the horn tables were tuned after fitting; do not regenerate them
  from raw fits.
- Fit parametric tables only from CC0, CC-BY (credited in
  [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md)), or unrestricted sources, and store fitted
  parameters only (never raw PCM note samples).
- Name the exact dataset source URL, license, and any processing or modifications in the pull
  request and in [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) whenever adding or updating a table.
- Fit strictly on `train` splits and tune against `val`. A `holdout` split is opened once and then
  marked `spent`.

## Licensing

By submitting a contribution, you agree that your work is licensed under the repository's
[MIT License](LICENSE).
