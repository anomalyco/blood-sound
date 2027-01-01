# Security Policy

> [!WARNING]
> **blood-sound is early (`0.x`).** Sounds Studio is a local, single-user tool. Do not expose it to a
> network you do not control.

## Report a vulnerability

Report it privately through
[GitHub Security Advisories](https://github.com/anomalyco/blood-sound/security/advisories/new).
Please do not open a public issue. Include:

- The component and version or commit.
- Your operating system and architecture.
- The smallest reproducer that shows the problem, and its impact.
- A synthetic WAV or JSON file if input is involved. Do not attach private recordings.

We will acknowledge your report, work on a fix with you and coordinate disclosure. Only the latest
release and `main` receive fixes.

## Trust boundaries

### Libraries

`pkg/sounds` and `pkg/sounds/verify` declare `caps: []` and contain no `unsafe`, no C FFI and no
references to `std.sys` or `std.tasks`. `pkg/sounds/io` declares `caps: [.Fs]` for WAV and
kit-directory helpers (`sounds.io.read_wav`, `sounds.io.write_wav`), and `pkg/sounds/stage` declares
`caps: [.Fs, .Stdio, .Env, .Scheduler]` for shared offline stage and harness code. None of the four
`pkg/` libraries contain `unsafe`, C FFI or live host `provide` blocks, so your program decides what
capabilities to wire and what paths they can reach.

`live/` also declares `caps: []` and has no `unsafe`. It exports a C ABI. A C or JavaScript host must
pass valid pointers and lengths, create and destroy handles off the audio thread, and use one handle
from one audio thread.

### Sounds Studio

The Studio server trusts the local user and nothing else.

- **Loopback only.** It listens on `127.0.0.1`, port `8533` by default. It has no accounts, passwords or TLS.
- **Host check.** Requests must carry a loopback `Host`, or one you added with `--allow-host`. This
  blocks DNS rebinding.
- **Cross-site requests.** `POST`, `PUT`, `PATCH` and `DELETE` need a matching `Origin`,
  `Sec-Fetch-Site: same-origin` or the `X-Sounds-Studio: 1` header. A foreign origin is refused even
  when the header is present.
- **Browser policy.** Pages are sent with a Content Security Policy that limits scripts, media and
  connections to the same origin, and with `X-Content-Type-Options: nosniff`. Both `script-src` and
  `style-src` are locked to `'self'` with no `'unsafe-inline'`; still treat any injection into the
  page as a vulnerability.
- **Limits.** Request headers are capped at 16 KiB, JSON at 64 KiB and WAV uploads at 128 MiB. Media
  paths accept a short list of extensions and reject traversal.

Any program running as your user can call the server. That is outside this boundary. If you proxy or
tunnel the port, or add `--allow-host`, you are responsible for authentication. Studio stores
recordings and transcripts unencrypted in `studio-data/`, which Git ignores.

Studio can start external tools for its optional speech recognition and comparison jobs. They run
with your user permissions.

### Untrusted input

WAV, JSON, TSV and patch files may be hostile. A crash, unbounded allocation, out-of-range read or
path escape while parsing one is a vulnerability. Until `1.0`, run batches of untrusted files in a
container or a separate user account with memory and time limits.

Blood files are programs. Building or running an example, patch or chart from someone else executes
their code with your permissions. Delete any `.blood/` or `target/` directory that came with an
untrusted copy of the repository.

## In scope

- Memory safety or capability escapes in the libraries and the live engine.
- Request forgery, path traversal, script injection or data loss in Sounds Studio.
- Parser failures on WAV and JSON input.
- Build and release workflows that could expose credentials or change a published artifact.

Reports that need a modified compiler or an already compromised user account are out of scope.
