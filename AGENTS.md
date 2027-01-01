# blood-sound: rules for agents

Deterministic studio sound-design, physical-modeling synthesis, hybrid drum/synth racks, voice
repair, and beat-synced score engine in pure Blood (`0.0.29`, pinned in `workspace.blood`).

- **Commands:** `./scripts/sounds help`, `check [--release|--debug] [--skip-tests]` (defaults to `--release`),
  `pkg-smoke`, `load`, `lint`, `dag`, `test [--only PAT]`, `list`, `build <name>`, `render <example> [out.wav]`,
  `compose <patch>`, `inspect <wav> [--out <png>]`, `diff <ref.wav> <syn.wav> <out.png>`,
  `ratchet <score|judge>`, `match <wav> [--out <patch.blood>]`, `qa <wav>`, `loop-verify <wav>`,
  `spec <wav> <png>`, `voice-clean <in> <out>`, `voice-mod <in> <out>`, `speak "<text>" <out>`, `transcribe <in>`,
  `prosody <in>`, `drums [--list|--style ...]`, `instruments`, `sfx [--list|<id> <out>]`, `audit [flags]`, `patch-fit`,
  `drum-fit`, `tone-lab`, `hit-lab`, `ear-lab`, `horn-lab`, `bass-lab`, `drum-jazz-lab`,
  `band <list|chart out.wav|ir ...>`, `ab-pack`, `audition <out_dir>`,
  `studio [--rebuild] [serve|init|prosody|words|render-plan|...]`, `live-build`,
  `live-wasm [out.wasm]`, `plugins-build [flags]`, `plugins-install [--dry-run] [--dest <dir>]`.
  `scripts/sounds` is a 15-line bootstrap shim over `tools/sounds_ctl/` (`namespace sounds_ctl`,
  `priv` prefix `sc_`, zero dependency on `sounds`).
- **Language:** Blood `0.0.29`. Use `@std.Json(...)` (not `@std.json.Attrs(...)`) on
  `@derive(std.Json)` fields, and omit `default: true` when a field already has an `= ...`
  initializer. Write explicit `pub`/`priv` on every top-level item, `.len()` (not `.len`), brace
  closures `{ x => ... }`, and no trailing `;` on trait method declarations.

## Workspace layout

Eleven workspace members: four `main`-free library packages and seven strict leaf members (a member listed in
another member's `deps` cannot `provide { std.sys.Host }` in `main`):

- `pkg/sounds/` (`sounds`, `namespace sounds`, `caps: []`): `core/`, `dsp/` (`fx/`, `room/`,
  `data/`), `phys/` (`piano/`, `electric/`, `foley/`, `data/`), `synth/` (`exciter/`, `horn/`,
  `drum/`, `bass/`, `bowed/`, `guitar/`, `keys/`, `mallet/`, `pluck/`, `poly/`, `reeds/`, `texture/`, `vocal/`, `wind/`, `data/`), `voice/`, `score/` (`speech/`), `tests/`.
- `pkg/sounds/io/` (`sounds.io`, `namespace sounds.io`, `caps: [.Fs]`): `io.blood` (`read_wav`,
  `write_wav`, `write_wav_mono`, `write_wav_i16`, `render_wav`, `render_loop_wav`, `load_kit_dir`).
- `pkg/sounds/verify/` (`sounds.verify`, `namespace sounds.verify`, `caps: []`): QA, `ear/`,
  `fit/`, `sheet/`, Pareto ratchet, `match`, and `tests/`.
- `pkg/sounds/stage/` (`sounds.stage`, `namespace sounds.stage.*`,
  `caps: [.Fs, .Stdio, .Env, .Scheduler]`): `io.blood`,
  `melody.blood`, `stage.blood`, `patches.blood`, `phrases/`, `charts/`, `harness/`.
- `cli/` (`sounds_cli`): `lab/` (`sounds_cli.lab.main`), `band/` (`sounds_cli.band.main`),
  `ab_pack.blood` (`sounds_cli.ab_pack.main`).
- `examples/` (`sounds_examples`): `runner.blood`, `scores/` (including `iron_vesper/`),
  `pianos/`, `sfx/`. Every file with `pub fn main` is listed by `./scripts/sounds list`.
- `labs/` (`sounds_labs`): `ear_lab`, `tone_lab`, `hit_lab`, `horn_lab`, `bass_lab`,
  `drum_jazz_lab`, `tanpura_lab`, `drum_harness`, `smf`, `phrase_drive`, `patch/`, `piano/`,
  `sfx/`.
- `live/` (`sounds.live`, `namespace sounds.live`, `caps: []`): zero-alloc, zero-`unsafe` C ABI
  live MIDI piano engine (`ffi:` `@export` list in `live/package.blood` only), macOS C11 host
  `blood-piano` (`live/macos/`), and freestanding `wasm32` `AudioWorklet`
  (`live/web/piano_worklet.js`, silent test `live/web/piano_worklet_test.mjs`).
- `plugins/` (`sounds.plugins`, `namespace sounds.plugins`, `caps: []`): zero-alloc, zero-`unsafe`
  C ABI multi-plugin DAW suite (40 plugins: 12 instruments, 28 effects; `ffi:` `@export` list in
  `plugins/package.blood` only, compiled with `--rt-prefix bs_plug_rt`), with C/C++/CMake wrappers
  for CLAP, VST3, AUv2, and LV2.
- `studio/` (`sounds_studio`, `sounds_studio.main`): keep at `studio/` and `studio/web/`. Never
  commit `studio-data/` or real voice recordings. Keep `std.sys.Env` out of `od_*` `needs` rows
  (`ops_dsp.blood` runs inside a forked worker).
- `tools/sounds_ctl/` (`sounds_ctl`, `sounds_ctl.main`): `main`, `host`, `dag`, `examples`,
  `guards`, `guards_tests`, `pkg_smoke`.

## Hard invariants (`./scripts/sounds check`)

- **Pure Blood libraries.** `pkg/sounds`, `pkg/sounds/verify`, `live/`, and `plugins/` keep `caps: []` and zero
  `std.sys`/`std.tasks` references. `pkg/sounds/io` keeps `caps: [.Fs]`, and `pkg/sounds/stage` keeps
  `caps: [.Fs, .Stdio, .Env, .Scheduler]`. All of `pkg/` keeps zero C FFI, zero `unsafe`, and zero
  live host `provide` blocks. `live/` and `plugins/` keep zero `unsafe`/`std.Unsafe` and zero live host `provide`
  (only `ffi:` in `live/package.blood` and `plugins/package.blood` for `@export`). Zero Python across the repo. See
  [docs/style.md](docs/style.md) and [docs/GLOSSARY.md](docs/GLOSSARY.md).
- **Explicit visibility.** Zero bare top-level items (`^(fn|struct|enum|const|trait) `), enforced
  by `guards.blood`. Use free `priv fn` across sibling files because `priv fn Type.method` is
  file-local in Blood `0.0.29` (and dot-calls on a `priv struct` are also file-local).
- **Strict prefix-compile DAG.** `core < dsp < phys < synth < voice < score < tests`, tests
  included. Lower batches never import higher batches. `Batch "tests"` carries
  `marks: [.Test, .Leaf]`.
- **Zero-allocation audio kernel.** Fixed `QUANTUM = 64`-frame control quantums (`SR = 48000`).
  `Studio.render_block` (`pkg/sounds/dsp/kernel.blood`), `Stream.process`, `Stream.process_from`,
  and every DSP inner loop carry `@budget(max_heap_allocs: 0)`. Allocate before the kernel
  (`Studio.set_events` / `prepare`), never inside it. Gate once-per-quantum updates on
  `ctx.lo == 0` and end-of-quantum updates on `ctx.hi == QUANTUM` for sub-block bit-identity.
- **SIMD & denormal discipline.** `std.simd.f32x4` with `+1.0e-18` denormal bias. Every per-sample
  `exp(-1/N)` goes through `fast_exp`.
- **File budgets.** Every `.blood` file stays `<= 750` non-test lines (`<= 800` total).
- **Silence on host machines.** Never play audio on speakers in tests, scripts, or examples. Every
  bounce runs offline to deterministic WAV and validates through `sounds.verify.QaReport` and
  `1440x900` PNG sheets. (`live/macos/` is the sole interactive audio/MIDI host; `live/*.blood` and `live/web/` stay inside
  the offline silence guard, and `BLOOD_SOUND_SILENT=1` makes `blood-piano` refuse live playback.)
- **Generated tables.** Do not hand-edit files in `pkg/sounds/{dsp,phys,synth}/data/`. Breath rows
  and trumpet EQ in the horn tables were adjusted after fitting, so do not regenerate them from
  raw fits. Fit only from CC0, CC-BY (credited in `THIRD-PARTY-NOTICES.md`), or unrestricted
  sources, on `train` splits only; a holdout is opened once.
- **Stable IDs.** Keep `rhodes_mk1`, `wurlitzer_200`, and all 28 `band` chart IDs (the 19
  original jazz/ensemble charts including `amber_lamp`, `cedar_mode`, `vanguard_waltz`, and the
  `*_w10` charts, plus the 9 chamber/folk/orchestral charts) intact for saved Studio projects and
  A/B continuity.

## Key conventions

- **Rate-aware synthesis.** New modules take `SampleRate` in `Module.prepare(spec)` and use
  `pkg/sounds/dsp/cells.blood` instead of hardcoding `48000`. Recipes are enums (`Patch`), state is
  typed storage (`Any*`, `Chain`, no `dyn Trait`). Fixed-rate 48 kHz engines adapt via
  `Resampled<P>`.
- **Dual-mono loudness.** `decode_wav` duplicates mono WAVs into L+R, so `measure_lufs` and
  `dual_mono_lufs` report dual-mono LUFS (`-16.1 LUFS` default for `VoiceLoudness`). Use
  `mono_lufs` (or `single_channel: true`) for strict 1-channel BS.1770-4 (`3.01 LU` lower).
- **Score DSL.** Prefer typed specs in `pkg/sounds/score/specs.blood` (`BoomSpec`, `BraamSpec`,
  `ReeseSpec`, `GlassSpec`, `SwellCue`, `DrumSpec`, `ModalSpec`) and the single strict cell ladder
  `parse_cell()` (plus `KitBank.procedural()` for the deterministic 13-slot foley bank). Examples
  share `examples/runner.blood` (`BLOOD_SOUND_OUT` -> `argv(1)` ->
  default `target/<name>.wav`).
- **Touch lanes.** `Bright` is tilt everywhere. Horns, cello, rubbed/brushed bodies: `Pressure` is
  loudness (starts at 0; set at note start before ramping), `Place` is vibrato depth, `Speed` is
  hand speed or horn growl above 0.5. Plucked strings: `Pressure` is palm mute. `dan_tranh`: `Place` is the depth of the left-hand shake (0..300 cents, only upward, 0 until set), `Speed` its speed (4.1..9.7 Hz, 6.9 until set). High-gain guitars (`high_gain_guitar`, `lead_guitar`): `Pressure` is palm mute (blending into the measured palm-mute DI layer), `Place` is vibrato depth (0..38 cents), `Speed > 0.60` engages pinch harmonics (`0.60..0.70` 3rd, `0.70..0.80` 4th, `0.80..0.90` 5th, `0.90..1.00` 6th partial); `dry: true` omits room/delay while `MetalGuitarSpec.di_only` (and `PickedBassSpec.di_only`) bypasses the shared `Amp` for clean DI reuse. `picked_bass`: `Pressure` is palm mute, `Place` is vibrato depth. Organ: ch 0 upper,
  other lower, sustain/`Speed` switches rotary, `Pressure` is swell, `Bright > 0.5` adds upper
  drawbars. Voices (`choir_*`, `solo_singer`, `throat_singer`, `vocal_tract`): `Pressure` is
  loudness/swell (defaults to velocity when omitted), `Bright` is vocal effort and singer's
  formant, `Place` morphs vowels `Ah -> Eh -> Ee -> Oh -> Oo -> Mm` (or sweeps the overtone
  harmonic on `throat_singer`), `Speed` is vibrato depth (plus vocal-fry growl above 0.7 on
  `vocal_tract`).
- **`priv` prefixes** (keep unique within each namespace):
  - `pkg/sounds/core/`: `rt_`, `bk_`, `ev_`, `pr_`, `ps_`, `ft_`, `cr_`, `wav_`, `trp_` (`TRP_`), `mid_` (`MID_`)
  - `pkg/sounds/dsp/`: `cl_`, `sl_`, `ch_`, `chx_` (`Chx*`), `ch3_`, `fc_`, `fe_`, `fs_`, `mm_`, `ry_`, `fg_`, `cn_`, `r3_`, `rf_`, `rsc_`, `rir_`, `mk_`, `tm_`, `csl_`, `fa_` (`FA_`), `arr_` (`ARR_`), `ared_` (`ARED_`, `ARE_CAB_` in `data/`), `peq_` (`PEQ_`), `lpe_` (`LPE_`), `ccp_` (`CCP_`), `mbc_` (`MBC_`), `mbs_` (`MBS_`), `gex_` (`GEX_`), `tsh_` (`TSH_`), `scl_` (`SCL_`), `sti_` (`STI_`), `cde_` (`CDE_`), `lfc_` (`LFC_`), `fmd_` (`FMD_`), `fpp_` (`FPP_`), `ffq_` (`FFQ_`), `fdl_` (`FDL_`), `fdm_` (`FDM_`), `fcv_` (`FCV_`), `fbf_` (`FBF_`), `fpd_` (`FPD_`), `fpb_` (`FPB_`), `mxg_` (`MXG_`), `mrt_` (`MRT_`), `tst_` (`TST_`), `deq_` (`DEQ_`), `ffm_` (`FFM_`), `sbh_` (`SBH_`), `fps_` (`FPS_`), `mfx_` (`MFX_`), `tlq_` (`TLQ_`), `bcr_` (`BCR_`), `mrs_` (`MRS_`), `irv_` (`IRV_`), `rdc_` (`RDC_`), `rdh_` (`RDH_`), `rdk_` (`RDK_`), `rdn_` (`RDN_`), `rdp_` (`RDP_`), `rds_` (`RDS_`), `rhm_` (`RHM_`), `rpr_` (`RPR_`), `rpt_` (`RPT_`), `rvc_` (`RVC_`)
  - `pkg/sounds/phys/`: `wg_`, `pq_`, `pv_`, `pg_`, `pj_`, `ec_`, `sb_`, `sy_`, `fp_`, `op_`, `pd_`, `sx_`, `sm_`, `sh_`, `kb_`, `wh_`, `tc_`, `pn_`, `pb_`, `ps2_`, `pa2_`, `arkp_` (`ARKP_`, `ARK_TINE_`/`ARK_REED_`/`ARK_STN_` in `data/`), `xp_` (`XP_`), `im_` (`IM_`), `sht_` (`SHT_`), `lq_` (`LQ_`), `fst_` (`FST_`), `clt_` (`CLT_`), `msx_` (`MSX_`), `amb_` (`AMB_`), `sfxc_`, `arxf_` (`ARXF_`), `frt_` (`FRT_`), `bdf_` (`BDF_`), `cmb_` (`CMB_`), `fna_` (`FNA_`), `vhc_` (`VHC_`)
  - `pkg/sounds/synth/`: `pl_`, `bo_`, `ml_`, `ns_`, `tr_`, `ew_`, `hb_`, `hn_`, `mt_`, `mb_`, `ss_`, `pk_`, `bd_`, `cp_`, `po_`, `st_`, `rs_`, `pt_`, `en_`, `lg_`, `cat_`, `dp_`, `dpm_`, `dpl_`, `dv_`, `dcy_`, `dbk_`, `dba_`, `dk_`, `eh_`, `ht_`, `ks_`, `sk_`, `ru_`, `wb_`, `fr_`, `sn_`, `my_`, `og_`, `hv_`, `hv2_` (`HV2_`), `mrg_` (`MRG_`), `HD_`, `HD2_`, `SD_`, `h2_`, `ht2_`, `hm_`, `hr_`, `h4_`, `h4i_`, `h5_`, `ub_`, `ubd_`, `ubs_`, `ub3_`, `ub4_` (`UB4_`), `su_`, `cy_`, `cy3_`, `br_`, `br2_`, `sw_`, `dj_`, `hc_`, `hm3_`, `bl_`, `bld_` (`BLD_`), `mbx_` (`MBX_`), `dbp_`, `ddm_`, `ww_`, `wwd_`, `rd_`, `acc_`, `bro_`, `ppo_`, `mnd_`, `bw_`, `bwd_` (`BWD_`), `chs_` (`CHS_`), `plk_`, `pld_` (`PLD_`), `lb_`, `lbd_` (`LBD_`), `brs_` (`BRS_`), `wp_`, `mg_` (`MG_`), `pba_` (`PBA_`), `vgl_` (`VGL_`), `vtr_` (`VTR_`), `g2p_`, `vtl_`, `chd_` (`CHD_`), `chr_` (`CHR_`), `ara_` (`ARA_`), `are_` (`ARE_`), `areb_`, `ark_` (`ARK_`, `ARK_ACC_` in `data/`), `aru_` (`ARU_`), `arx_` (`ARX_`), `bgp_` (`BGP_`), `hap_` (`HAP_`), `ard_` (`ARD_`), `arm_` (`ARM_`), `armp_` (`ARMP_`), `arh_` (`ARH_`), `ars_` (`ARS_`), `arw_` (`ARW_`), `anp_` (`ANP_`), `fm6_` (`FM6_`), `wvt_` (`WVT_`), `wco_` (`WCO_`), `ads_` (`ADS_`), `arp_` (`ARP_`), `psc_`, `gpk_` (`GPK_`), `gam_` (`GAM_`), `gep_`, `gel_` (`GEL_`), `gac_` (`GAC_`), `gwl_` (`GWL_`), `gst_` (`GST_`), `gct_`, `cats_`, `vfm_` (`VFM_`), `bws_` (`BWS_`), `tnp_` (`TNP_`)
  - `pkg/sounds/voice/`: `vs_`, `vy_`, `vr_`, `vx_`, `vd_`, `vk_`, `ve_`, `vc_`, `vp_`, `vo_`, `vf_`, `vt_`, `py_`, `pw_`, `arxv_` (`ARXV_`), `arxv5_` (`ARXV5_`), `vdc_` (`VDC_`), `vcr_`, `vwd_` (`VWD_`), `vsg_` (`VSG_`), `vrs_` (`VRS_`), `vpr_` (`VPR_`), `vfx2_` (`VFX2_`), `vtb_` (`VTB_`), `vcl_` (`VCL_`)
  - `pkg/sounds/score/`: `sp_`, `sa_`, `scr_`, `smx_` (`SMX_`, `mix.blood`), `skt_` (`sketch.blood`), `sq_`, `syr_`, `sgv_`, `sgh_`, `sghn_`, `ck_`, `mf_`, `rg_`, `rk_` (`RK_`), `pc_`, `shp_`, `shs_`
  - `pkg/sounds/tests/`: `lw_`, `ct_`, `p3_`, `p4_`, `hq_`, `hq2_`, `kt_`, `rq_`, `oq_`, `tg_`, `rt3_`, `rt4_`, `rt10_`, `uq_`, `ub10_`, `dq_`, `mx9_`, `dl9_`, `dl9e_`, `dr9_`, `dr10_`, `hn9_`, `hn10_`, `hb10_`, `hr10_`, `hpt_`, `blt_`, `dr11_`, `dr12_`, `wwt_`, `rdt_`, `gtt_`, `bwt_`, `plt_`, `syrt_`, `lbt_`, `mtt_`, `arrt_`, `arrt7_`, `vct_`, `arat_`, `arat7_`, `aret_`, `arkt_`, `ark7_`, `arut_`, `sfxt_`, `arxt_`, `frtt_`, `ardt_`, `armt_`, `arm7t_`, `arht_`, `arht7_`, `arst_`, `arst7_`, `arwt_`, `arwt7_`, `plkt_`, `dfxt_`, `dfxt2_`, `cfxt_`, `cfx2_`, `dawt_`, `psyt_`, `gft_`, `vrt2_`, `vst2_`, `chnt_`, `gckt_`, `soht_`, `fxat_` (`FXAT_`), `shht_`, `aspt_`, `fx3t_`, `bfwt_`, `rvft_`, `rvrt_`, `snat_`, `tnpt_`
  - `pkg/sounds/io/`: `sio_` (`SIO_`)
  - `pkg/sounds/verify/`: `cv_`, `pa_`, `lr_`, `sg_`, `ax_`, `cs_`, `in_`, `mc_`, `psh_`, `dm_`, `tk_`, `tn_`, `tb_`, `hf_`, `hf2_` (`HF2_`), `hf4_`, `hf4i_`, `hf5_`, `hj_`, `sf_`, `sf_ub_`, `dy_`, `ea_`, `ez_`, `eo_`, `et_`, `es_`, `er_`, `epy_`, `hx_`, `eq_`, `ew10_`, `qi_`, `qa_`, `sgt_`
  - `pkg/sounds/stage/`: `sg_`, `sgs_`, `sgc_`, `ws_`, `gtr_`, `wse_`, `wrl_`, `wcn_`, `wvg_` (`WVG_`), `wbf_` (`WBF_`), `wml_` (`WML_`), `whl_` (`WHL_`), `wck_` (`WCK_`), `wnt_` (`WNT_`), `psl_` (`PSL_`), `ppr_` (`PPR_`), `pp2_` (`PP2_`), `sgm_`, `sgmt_`, `sgp_` (`SGP_`), `pvc_`, `ppy_`, `pgt_`
  - `live/`: `lv_` (`LV_`), `lt_`
  - `plugins/`: `plg_` (`PLG_`, `Plg*`), `plgt_`
  - `labs/`: `fxb3_` (`fx_bench_wave3.blood`)
  - `studio/`: `md_`, `mi_`, `mp_`, `hp_`, `hs_`, `jb_`, `om_`, `oa_`, `op_`, `jq_`, `od_`, `rx_`, `ro_`, `cx_`
  - `tools/sounds_ctl/`: `sc_`
