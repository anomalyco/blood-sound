# Optional Voice Packs (`BSVP` v1)

`blood-sound` provides two offline speech-synthesis paths through `./scripts/sounds speak` (and `lab speak`):

1. **Built-in parametric speech (default, no download):** Physically modeled speech with 16 built-in personas (`--persona`, `--speed`, `--pitch`). Always available out of the box with no external files.
2. **Optional user-converted `BSVP` v1 voice packs (`--pack`):** A pure-Blood, MIT-licensed inference runtime (`caps: []`, no FFI, no Python) for continuous-latent CALM-style TTS packs (SentencePiece unigram tokenizer, FlowLM causal GQA transformer, and Mimi/SEANet decoder). **No model weights, tokenizers, or voice embeddings are shipped in this repository.**

The runtime has **no voice-cloning capability**. It only accepts precomputed FlowLM KV-cache voice states embedded in a `.bsvp` file, and `./scripts/sounds voice-pack pack` strips all 45 encoder and speaker-projection tensors during conversion (`mimi.encoder.*`, `mimi.encoder_transformer.*`, `mimi.downsample.*`, `flow_lm.speaker_proj_weight`, and `flow_lm.bos_before_voice`).

## Licensing and Exclusions

Review the upstream license and terms **before** downloading or using any weights. This repository does not redistribute them.

- **Runtime and converter code:** Clean pure-Blood reimplementation referencing [kyutai-labs/pocket-tts](https://github.com/kyutai-labs/pocket-tts) (commit `04646ed`, MIT; `SimpleMLPAdaLN` cites `LTH14/mar` `diffloss.py`, MIT).
- **Upstream weights and tokenizer:** [kyutai/pocket-tts-without-voice-cloning](https://huggingface.co/kyutai/pocket-tts-without-voice-cloning/blob/0fc18535ef60b43603130f82832a2b6dbbe6b04b/README.md) (pinned revision `0fc18535ef60b43603130f82832a2b6dbbe6b04b`), by Manu Orsini, Simon Rouard, Gabriel De Marmiesse, Vaclav Volhejn, Neil Zeghidour, and Alexandre Defossez (Kyutai, arXiv:2509.06926).
  - Tagged `CC BY 4.0` on Hugging Face (`gated: false`).
  - **Prohibited use clause:** The upstream `README.md` includes a `Prohibited use` section forbidding illegal, harmful, deceptive, fraudulent, or unauthorized uses, including voice impersonation or cloning without explicit and lawful consent, misinformation or presenting generated content as genuine recordings of real people or events, and unlawful, abusive, harassing, discriminatory, hateful, or privacy-invasive content. Read the full clause in the upstream `README.md` linked above before downloading or using the weights.
  - **Training-data note:** While the weights are tagged `CC BY 4.0`, upstream reports training on an approximately 88k-hour public speech mix that includes NC/ND datasets (such as Emilia, GigaSpeech, and TED-LIUM). Evaluate whether that fits your own use case.

### Recommended 6-Voice English Cast (CC0 / CC BY)

All six entries below are precomputed FlowLM KV-cache states from `kyutai/pocket-tts-without-voice-cloning` (no raw audio):

| Voice | Source (`kyutai/tts-voices`) | Dataset / Creator | License |
|---|---|---|---|
| `alba` | `alba-mackenna/casual.wav` | Alba MacKenna | CC BY 4.0 |
| `eve` | `vctk/p361_023_enhanced.wav` | CSTR VCTK Corpus (Yamagishi et al., 2019; ai-coustics enhanced) | CC BY 4.0 |
| `caro_davy` | `voice-zero/caro_davy.wav` | Voice-Zero (curated LibriVox, OwenTyme) | CC0 1.0 |
| `michael` | `vctk/p360_023_enhanced.wav` | CSTR VCTK Corpus (Yamagishi et al., 2019; ai-coustics enhanced) | CC BY 4.0 |
| `george` | `vctk/p315_023_enhanced.wav` | CSTR VCTK Corpus (Yamagishi et al., 2019; ai-coustics enhanced) | CC BY 4.0 |
| `bill_boerst` | `voice-zero/bill_boerst.wav` | Voice-Zero (curated LibriVox, OwenTyme) | CC0 1.0 |

### Excluded Voices

- `cosette` (Expresso, `CC BY-NC 4.0`) and `jean` (EARS, `CC BY-NC 4.0`) are intentionally omitted from the commands below because their source corpora are non-commercial.

## 1. Download Pinned Upstream Files

Choose `english_2m_refl_2026-10` (smaller and faster, 1,919,214 kept parameters) and/or `english_7m_refl_2026-10` (higher quality, 6,855,250 kept parameters). Store downloads and `.bsvp` packs outside the git repository (or in an ignored directory):

```bash
set -euo pipefail
REV="0fc18535ef60b43603130f82832a2b6dbbe6b04b"
BASE="https://huggingface.co/kyutai/pocket-tts-without-voice-cloning/resolve/${REV}/languages"
WORK="$HOME/.cache/blood-sound-voice-packs"
VOICES=(alba eve caro_davy michael george bill_boerst)

for MODEL in english_2m_refl_2026-10 english_7m_refl_2026-10; do
  mkdir -p "${WORK}/${MODEL}/embeddings"
  curl -fL "${BASE}/${MODEL}/model.safetensors" -o "${WORK}/${MODEL}/model.safetensors"
  curl -fL "${BASE}/${MODEL}/tokenizer.model" -o "${WORK}/${MODEL}/tokenizer.model"
  for V in "${VOICES[@]}"; do
    curl -fL "${BASE}/${MODEL}/embeddings/${V}.safetensors" \
      -o "${WORK}/${MODEL}/embeddings/${V}.safetensors"
  done
done
```

## 2. Write the Pack Config JSON

`voice-pack pack` reads a small JSON config matching the upstream Pocket TTS architecture. Write the config for `english_2m_refl_2026-10`:

```bash
cat > "${WORK}/config-2m.json" <<'EOF'
{
  "sample_rate": 24000,
  "latent_dim": 32,
  "vocab_size": 4000,
  "lut_rank": 32,
  "lm_d_model": 112,
  "lm_layers": 8,
  "lm_heads": 3,
  "lm_kv_heads": 1,
  "lm_attn_dim": 192,
  "lm_ff_dim": 96,
  "lm_z_dim": 64,
  "flow_type": "pointwise",
  "flow_depth": 4,
  "flow_dim": 64,
  "dec_outer_dim": 128,
  "dec_upsample_stride": 16,
  "dec_d_model": 128,
  "dec_layers": 4,
  "dec_heads": 4,
  "dec_ff_dim": 384,
  "dec_context": 50,
  "sea_n_filters": 24,
  "sea_n_res": 1,
  "sea_compress": 2,
  "sea_kernel": 3,
  "sea_res_kernel": 3,
  "sea_last_kernel": 3,
  "sea_dilation_base": 2,
  "ratios": [6, 5, 4],
  "frame_rate": 12.5,
  "lm_max_period": 10000.0,
  "dec_max_period": 10000.0,
  "default_temp": 0.3,
  "default_eos_threshold": -1.0,
  "rec_frames_after_eos": -1.0,
  "append_terminal_punctuation": true,
  "capitalize_first_letter": true,
  "remove_semicolons": false,
  "pad_with_spaces_for_short_inputs": false,
  "add_dummy_prefix": true,
  "replace_from": ["\u2013", "\u2014", "\u2019", "\u2018"],
  "replace_to": [",", ",", "'", "'"]
}
EOF
```

And for `english_7m_refl_2026-10`:

```bash
cat > "${WORK}/config-7m.json" <<'EOF'
{
  "sample_rate": 24000,
  "latent_dim": 32,
  "vocab_size": 4000,
  "lut_rank": 64,
  "lm_d_model": 224,
  "lm_layers": 8,
  "lm_heads": 8,
  "lm_kv_heads": 2,
  "lm_attn_dim": 512,
  "lm_ff_dim": 224,
  "lm_z_dim": 64,
  "flow_type": "drifting",
  "flow_depth": 4,
  "flow_dim": 192,
  "dec_outer_dim": 128,
  "dec_upsample_stride": 16,
  "dec_d_model": 128,
  "dec_layers": 12,
  "dec_heads": 4,
  "dec_ff_dim": 384,
  "dec_context": 50,
  "sea_n_filters": 32,
  "sea_n_res": 1,
  "sea_compress": 2,
  "sea_kernel": 3,
  "sea_res_kernel": 3,
  "sea_last_kernel": 3,
  "sea_dilation_base": 2,
  "ratios": [6, 5, 4],
  "frame_rate": 12.5,
  "lm_max_period": 10000.0,
  "dec_max_period": 10000.0,
  "default_temp": 0.3,
  "default_eos_threshold": -1.0,
  "rec_frames_after_eos": -1.0,
  "append_terminal_punctuation": true,
  "capitalize_first_letter": true,
  "remove_semicolons": false,
  "pad_with_spaces_for_short_inputs": false,
  "add_dummy_prefix": true,
  "replace_from": ["\u2013", "\u2014", "\u2019", "\u2018"],
  "replace_to": [",", ",", "'", "'"]
}
EOF
```

## 3. Pack Locally into `.bsvp`

Run `./scripts/sounds voice-pack pack` from the repository root. Using `--quant i8 --voice-quant i8` quantizes large weight matrices and per-row voice KV caches to `int8`, strips the 45 encoder/cloning tensors, and validates the resulting `BSVP` v1 archive before writing it:

```bash
# 2M pack (~3 MiB; 2.95 MiB with 6 i8 voices)
M2="${WORK}/english_2m_refl_2026-10"
./scripts/sounds voice-pack pack \
  --model "${M2}/model.safetensors" \
  --tokenizer "${M2}/tokenizer.model" \
  --config "${WORK}/config-2m.json" \
  --quant i8 --voice-quant i8 \
  --name pocket-tts-2m-refl-6v-i8 --license CC-BY-4.0 --lang en \
  --voice "alba=${M2}/embeddings/alba.safetensors:CC-BY-4.0" \
  --voice "eve=${M2}/embeddings/eve.safetensors:CC-BY-4.0" \
  --voice "caro_davy=${M2}/embeddings/caro_davy.safetensors:CC0-1.0" \
  --voice "michael=${M2}/embeddings/michael.safetensors:CC-BY-4.0" \
  --voice "george=${M2}/embeddings/george.safetensors:CC-BY-4.0" \
  --voice "bill_boerst=${M2}/embeddings/bill_boerst.safetensors:CC0-1.0" \
  --out "${WORK}/pocket-tts-en-2m-refl-2026-10-6v-i8.bsvp"

# 7M pack (~8.6 MiB with 6 i8 voices)
M7="${WORK}/english_7m_refl_2026-10"
./scripts/sounds voice-pack pack \
  --model "${M7}/model.safetensors" \
  --tokenizer "${M7}/tokenizer.model" \
  --config "${WORK}/config-7m.json" \
  --quant i8 --voice-quant i8 \
  --name pocket-tts-7m-refl-6v-i8 --license CC-BY-4.0 --lang en \
  --voice "alba=${M7}/embeddings/alba.safetensors:CC-BY-4.0" \
  --voice "eve=${M7}/embeddings/eve.safetensors:CC-BY-4.0" \
  --voice "caro_davy=${M7}/embeddings/caro_davy.safetensors:CC0-1.0" \
  --voice "michael=${M7}/embeddings/michael.safetensors:CC-BY-4.0" \
  --voice "george=${M7}/embeddings/george.safetensors:CC-BY-4.0" \
  --voice "bill_boerst=${M7}/embeddings/bill_boerst.safetensors:CC0-1.0" \
  --out "${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp"
```

| Pack | Kept params | Stripped params | Approx. size (6 `i8` voices) |
|---|---:|---:|---:|
| `english_2m_refl_2026-10` | 1,919,214 | 9,752,720 (45 tensors) | ~3.0 MiB (2.95 MiB) |
| `english_7m_refl_2026-10` | 6,855,250 | 9,756,416 (45 tensors) | ~8.6 MiB (8.60 MiB) |

Pass `--keep-f16 mimi.` if you want `f16` Mimi decoder weights at the cost of a slightly larger file, or `--quant f16` / `--quant f32` for unquantized weights. Once packed, you can delete the raw `.safetensors` and `tokenizer.model` downloads.

## 4. Inspect a Pack

List pack metadata and available voices (add `--json` for structured output):

```bash
./scripts/sounds speak --pack "${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp" --list-voices
./scripts/sounds speak --pack "${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp" --list-voices --json
```

You can also inspect, tokenize, or batch-render a TSV directly via the packer tool:

```bash
./scripts/sounds voice-pack info "${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp"
./scripts/sounds voice-pack tokenize "${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp" --text "Hello world."
```

## 5. Synthesize Speech

Pass `"<text>"` and `<out.wav>` before `--pack`:

```bash
PACK="${WORK}/pocket-tts-en-7m-refl-2026-10-6v-i8.bsvp"

# Default voice (first voice in the pack), 48 kHz mono WAV, -16.1 LUFS / -2.0 dBTP
./scripts/sounds speak "Hello from Blood Sound." out.wav --pack "${PACK}"

# Select a specific voice, seed, and sample rate
./scripts/sounds speak "The total is \$42.50 at 48 kHz." out_caro.wav \
  --pack "${PACK}" --voice caro_davy --seed 7 --rate 48000

# Raw model output (no English text normalization, no loudness normalization)
./scripts/sounds speak "Hello from Blood Sound." out_raw.wav \
  --pack "${PACK}" --voice bill_boerst --raw --rate 24000
```

### `speak --pack` Flags

| Flag | Default | Description |
|---|---|---|
| `--pack <file.bsvp>` | required | Path to a `BSVP` v1 voice pack (cannot equal `<out.wav>`). |
| `--list-voices` | off | Print pack metadata and voices without `<text>` or `<out.wav>`. |
| `--voice <name>` | first in pack | Voice prompt name stored in the pack. |
| `--temp <0..4>` | pack default (`0.3`) | Sampling temperature (`0.0` disables sampling noise). |
| `--seed <u64>` | `42` | Deterministic RNG seed. |
| `--rate <hz>` | `48000` | Output sample rate (24 kHz native; 48 kHz uses a 31-tap half-band 2x upsampler, 96 kHz uses a cascaded 4x half-band, and 44.1 kHz or other rates use a mono-first rational polyphase 32-tap sinc resampler). |
| `--lufs <f\|none>` | `-16.1` | Dual-mono BS.1770-4 target loudness (`-60.0` to `-0.1`), or `none`. |
| `--ceiling <f>` | `-2.0` | True-peak ceiling in dBTP (`-24.0` to `-0.1`) when loudness normalization is active. |
| `--eos <f>` | pack default (`-1.0`) | EOS logit threshold override (`-50.0` to `50.0`). |
| `--max-frames <0..4096>` | `0` (auto) | Maximum latent frames per sentence chunk. |
| `--steps <1..64>` | `1` | Decode steps for `lsd` and `flow_matching` heads (ignored by 1-step heads). |
| `--frames-after-eos <0..64>` | auto | Trailing latent frames after EOS. |
| `--no-norm` | off | Disable English number, currency, time, unit, and abbreviation expansion. |
| `--raw` | off | Disable both text normalization and loudness normalization (incompatible with `--lufs` and `--ceiling`). |
| `--json` | off | Emit JSON summary instead of a single status line. |

`--persona`, `--speed`, and `--pitch` apply only to built-in parametric speech and are rejected when `--pack` is supplied. Output is written as a mono WAV; when read back by `lab qa`, mono WAVs are measured as dual-mono BS.1770-4 LUFS (`-16.1 LUFS` default, matching `VoiceLoudness`).

### Streaming, `Score`, and `CueSheet`

- **Chunked streaming:** call `VoicePack.stream` to obtain a `VoicePackStream` (`remaining`, `next_chunk`) with 12-frame warmup-latent continuity and reused decoder scratch buffers.
- **`Score` and `CueSheet`:** use `Score.speak_pack` or `render_cue_sheet_with_voice_pack` (with optional per-cue `Cue.voice`) in Blood, or pass `--voice-pack <pack.bsvp> [--voice <name>]` to `./scripts/sounds render-cues` so `speak` cues render through a local pack.
