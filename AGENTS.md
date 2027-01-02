# blood-sound: rules for agents

Deterministic studio sound-design, physical-modeling synthesis, hybrid drum/synth racks, voice
repair, and beat-synced score engine in pure Blood (`0.0.30`, pinned in `workspace.blood`).

- **Commands:** `./scripts/sounds help`, `check [--release|--debug] [--skip-tests]` (defaults to `--release`),
  `pkg-smoke`, `load`, `lint`, `dag`, `test [--only PAT]`, `list`, `build <name>`, `render <example> [out.wav]`,
  `compose <patch>`, `render-midi <in.mid> <out.wav> [flags]`, `render-cues <cues.json> <out.wav> [flags]`,
  `inspect <wav> [--out <png>]`, `diff <ref.wav> <syn.wav> <out.png>`,
  `ratchet <score|judge>`, `match <wav> [--out <patch.blood>]`, `qa <wav>`, `loop-verify <wav>`,
  `spec <wav> <png>`, `voice-clean <in> [<out>] [--diagnose] [--auto] [flags]`, `voice-mod <in> <out>`, `speak "<text>" <out> [--pack <file.bsvp>]`, `voice-pack <args...>`, `transcribe <in>`,
  `prosody <in>`, `drums [--list|--style ...]`, `instruments`, `sfx [--list|<id> <out>]`, `fx [--list|--effects|...]`, `audit [flags]`, `patch-fit`,
  `drum-fit`, `tone-lab`, `hit-lab`, `ear-lab`, `horn-lab`, `bass-lab`, `drum-jazz-lab`,
  `band <list|chart out.wav|ir ...>`, `ab-pack`, `audition <out_dir>`,
  `studio [--rebuild] [serve|init|prosody|words|render-plan|...]`, `live-build`,
  `live-wasm [out.wasm]`, `plugins-build [flags]`, `plugins-install [--dry-run] [--dest <dir>]`.
  `scripts/sounds` is a 15-line bootstrap shim over `tools/sounds_ctl/` (`namespace sounds_ctl`,
  `priv` prefix `sc_`, zero dependency on `sounds`).
- **Language:** Blood `0.0.30`. Use `@std.Json(...)` (not `@std.json.Attrs(...)`) on
  `@derive(std.Json)` fields, and omit `default: true` when a field already has an `= ...`
  initializer. Write explicit `pub`/`priv` on every top-level item, `.len()` (not `.len`), brace
  closures `{ x => ... }`, and no trailing `;` on trait method declarations.

## Workspace layout

Eleven workspace members: four `main`-free library packages and seven strict leaf members (a member listed in
another member's `deps` cannot `provide { std.sys.Host }` in `main`):

- `pkg/sounds/` (`sounds`, `namespace sounds`, `caps: []`): `core/`, `dsp/` (`fx/`, `room/`,
  `data/`; 200 `Chain` FX, 36 `FxRackPreset`s, plus 10 standalone Wave-17 FX), `phys/` (`piano/`, `electric/`, `foley/` with 337 `sfx_catalog` presets, `data/`), `synth/` (`atlas/`, `bass/`, `bowed/`, `cadence/`, `drum/` with 26 kits / 41 pieces, `equinox/`, `exciter/`, `experimental/`, `folk/`, `guitar/`, `heritage/`, `horizon/`, `horn/`, `keys/`, `luthier/`, `mallet/`, `meridian/`, `modern/`, `nocturne/`, `orch/`, `percussion/`, `pluck/`, `poly/`, `reeds/`, `solstice/`, `studio_keys/`, `texture/`, `vocal/`, `wind/`, `world/`, `data/`; 260 catalog instruments), `voice/` (16 `CleanPreset`s, 20 `ModPreset`s), `score/` (`speech/`, `CueSheet`, GM MIDI renderer), `tests/`.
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
  `drum_jazz_lab`, `tanpura_lab`, `vocal_lab`, `speech_lab`, `voice_pack_lab`, `drum_harness`, `smf`, `phrase_drive`, `patch/`, `piano/`,
  `sfx/`.
- `live/` (`sounds.live`, `namespace sounds.live`, `caps: []`): zero-alloc, zero-`unsafe` C ABI
  live MIDI piano engine (all 7 `KeyedInstrument` pianos, incl. `close_grand`; `ffi:` `@export` list in `live/package.blood` only), macOS C11 host
  `blood-piano` (`live/macos/`), and freestanding `wasm32` `AudioWorklet`
  (`live/web/piano_worklet.js`, silent test `live/web/piano_worklet_test.mjs`).
- `plugins/` (`sounds.plugins`, `namespace sounds.plugins`, `caps: []`): zero-alloc, zero-`unsafe`
  C ABI multi-plugin DAW suite (217 plugins: 38 instruments, 179 effects; `ffi:` `@export` list in
  `plugins/package.blood` only, compiled with `--rt-prefix bs_plug_rt`), with C/C++/CMake wrappers
  for CLAP, VST3, AUv2, and LV2.
- `studio/` (`sounds_studio`, `sounds_studio.main`): keep at `studio/` and `studio/web/`. Never
  commit `studio-data/` or real voice recordings. Keep `std.sys.Env` out of `od_*` `needs` rows
  (`ops_dsp.blood` runs inside a forked worker).
- `tools/sounds_ctl/` (`sounds_ctl`, `sounds_ctl.main`): `main`, `help`, `host`, `dag`, `examples`,
  `guards`, `guards_code`, `guards_tests`, `lex`, `pkg_smoke`.

## Hard invariants (`./scripts/sounds check`)

- **Pure Blood libraries.** `pkg/sounds`, `pkg/sounds/verify`, `live/`, and `plugins/` keep `caps: []` and zero
  `std.sys`/`std.tasks` references. `pkg/sounds/io` keeps `caps: [.Fs]`, and `pkg/sounds/stage` keeps
  `caps: [.Fs, .Stdio, .Env, .Scheduler]`. All of `pkg/` keeps zero C FFI, zero `unsafe`, and zero
  live host `provide` blocks. `live/` and `plugins/` keep zero `unsafe`/`std.Unsafe` and zero live host `provide`
  (only `ffi:` in `live/package.blood` and `plugins/package.blood` for `@export`). Zero Python across the repo. See
  [docs/style.md](docs/style.md) and [docs/GLOSSARY.md](docs/GLOSSARY.md).
- **Explicit visibility.** Zero bare top-level items (`^(fn|struct|enum|const|trait) `), enforced
  by `guards.blood` / `guards_code.blood`. Use free `priv fn` across sibling files because `priv fn Type.method` is
  file-local in Blood `0.0.30` (and dot-calls on a `priv struct` are also file-local).
- **Strict prefix-compile DAG.** `core < dsp < phys < synth < voice < score < tests`, tests
  included. Lower batches never import higher batches. `Batch "tests"` carries
  `marks: [.Test, .Leaf]`.
- **Zero-allocation audio kernel.** Fixed `QUANTUM = 64`-frame control quantums (`SR = 48000`).
  `Studio.render_block` (`pkg/sounds/dsp/kernel.blood`), `Stream.process`, `Stream.process_from`,
  and every DSP inner loop carry `@budget(max_heap_allocs: 0)`. Allocate before the kernel
  (`Studio.set_events` / `prepare`), never inside it. Gate once-per-quantum updates on
  `ctx.lo == 0` and end-of-quantum updates on `ctx.hi == QUANTUM` for sub-block bit-identity.
- **SIMD & denormal discipline.** `std.simd.f32x4` with `+1.0e-18` denormal bias. Use `ft_mul_add4`
  instead of raw `std.simd.f32x4.fma` (enforced by guards for `wasm32` speed with zero native
  bit-diff). Every per-sample `exp(-1/N)` goes through `fast_exp`.
- **File budgets.** Every `.blood` file stays `<= 750` non-test lines (`<= 800` total).
- **Silence on host machines.** Never play audio on speakers in tests, scripts, or examples. Every
  bounce runs offline to deterministic WAV and validates through `sounds.verify.QaReport` and
  `1440x900` PNG sheets. (`live/macos/` is the sole interactive audio/MIDI host; `live/*.blood` and `live/web/` stay inside
  the offline silence guard, and `BLOOD_SOUND_SILENT=1` makes `blood-piano` refuse live playback.)
- **Generated tables.** Do not hand-edit files in `pkg/sounds/{dsp,phys,synth}/data/`. Breath rows
  and trumpet EQ in the horn tables were adjusted after fitting, so do not regenerate them from
  raw fits. Fit only from CC0, CC-BY (credited in `THIRD-PARTY-NOTICES.md`), or unrestricted
  sources, on `train` splits only; a holdout is opened once.
- **Stable IDs.** Keep `rhodes_mk1`, `wurlitzer_200`, and all 50 `band` chart IDs (the 19
  original jazz/ensemble charts including `amber_lamp`, `cedar_mode`, `vanguard_waltz`, and the
  `*_w10` charts, the 9 chamber/folk/orchestral charts, and the 22 dark miniature/ensemble charts
  `basalt_pass`, `iron_milonga`, `rain_on_copper`, `salt_vespers`, `cold_telemetry`,
  `monsoon_courtyard`, `cinder_fandango`, `black_tarmac`, `obsidian_monolith`, `amber_caravan`,
  `jade_harbor`, `sunken_vault`, `tallow_tombeau`, `velvet_cistern`, `slate_archive`,
  `ochre_meridian`, `thorn_causeway`, `lichen_ossuary`, `alkali_motel`, `moth_and_flax`,
  `slag_viaduct`, `verdigris_ledger`) intact for saved Studio projects and A/B continuity.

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
  hand speed or horn growl above 0.5, and on `chamber_strings` bow tremolo above 0.6 (full at 1; CC92 or 0-based GM
  program 44 in a MIDI file). `chamber_strings` on `note.channel` 4 is its eleven violins alone, for long high chords (G3 to G7, needs all 12 `chairs` and `back_desks`). `bowed_bass`: `Speed > 0.7` is bow tremolo. Plucked strings: `Pressure` is palm mute. `tanpura`: `Pressure` is a palm on the strings its note picks, `Bend` (up to 2 semitones) changes their tension. `dan_tranh`: `Place` is the depth of the left-hand shake (0..300 cents, only upward, 0 until set), `Speed` its speed (4.1..9.7 Hz, 6.9 until set). High-gain guitars (`high_gain_guitar`, `lead_guitar`): `Pressure` is palm mute (blending into the measured palm-mute DI layer), `Place` is vibrato depth (0..38 cents), `Speed > 0.60` engages pinch harmonics (`0.60..0.70` 3rd, `0.70..0.80` 4th, `0.80..0.90` 5th, `0.90..1.00` 6th partial); `dry: true` omits room/delay while `MetalGuitarSpec.di_only` (and `PickedBassSpec.di_only`) bypasses the shared `Amp` for clean DI reuse. `picked_bass`: `Pressure` is palm mute, `Place` is vibrato depth. Organ: ch 0 upper,
  other lower, sustain/`Speed` switches rotary, `Pressure` is swell, `Bright > 0.5` adds upper
  drawbars. Voices (`choir_*`, `solo_singer`, `throat_singer`, `throat_khoomei`, `throat_sygyt`, `vocal_tract`): `Pressure` is
  loudness/swell (defaults to velocity when omitted), `Bright` is vocal effort and singer's
  formant, `Place` morphs vowels `Ah -> Eh -> Ee -> Oh -> Oo -> Mm` (or sweeps the overtone
  harmonic on `throat_singer`, `throat_khoomei`, and `throat_sygyt`), `Speed` is vibrato depth (plus vocal-fry growl above 0.7 on
  `vocal_tract`).
- **`priv` prefixes** (keep unique within each namespace):
  - `pkg/sounds/core/`: `rt_`, `bk_`, `ev_`, `pr_`, `ps_`, `ft_`, `cr_`, `wav_`, `trp_` (`TRP_`), `mid_` (`MID_`)
  - `pkg/sounds/dsp/`: `cl_`, `sl_`, `ch_`, `chx_` (`Chx*`), `ch3_`, `fc_`, `fe_`, `fs_`, `mm_`, `ry_`, `fg_`, `cn_`, `r3_`, `rf_`, `rsc_`, `rir_`, `mk_`, `tm_`, `csl_`, `fa_` (`FA_`), `arr_` (`ARR_`), `ared_` (`ARED_`, `ARE_CAB_` in `data/`), `peq_` (`PEQ_`), `lpe_` (`LPE_`), `ccp_` (`CCP_`), `mbc_` (`MBC_`), `mbs_` (`MBS_`), `gex_` (`GEX_`), `tsh_` (`TSH_`), `scl_` (`SCL_`), `sti_` (`STI_`), `cde_` (`CDE_`), `lfc_` (`LFC_`), `fmd_` (`FMD_`), `fpp_` (`FPP_`), `ffq_` (`FFQ_`), `fdl_` (`FDL_`), `fdm_` (`FDM_`), `fcv_` (`FCV_`), `fbf_` (`FBF_`), `fpd_` (`FPD_`), `fpb_` (`FPB_`), `mxg_` (`MXG_`), `mrt_` (`MRT_`), `tst_` (`TST_`), `deq_` (`DEQ_`), `ffm_` (`FFM_`), `sbh_` (`SBH_`), `fps_` (`FPS_`), `mfx_` (`MFX_`), `tlq_` (`TLQ_`), `bcr_` (`BCR_`), `mrs_` (`MRS_`), `irv_` (`IRV_`), `rdc_` (`RDC_`), `rdh_` (`RDH_`), `rdk_` (`RDK_`), `rdn_` (`RDN_`), `rdp_` (`RDP_`), `rds_` (`RDS_`), `rhm_` (`RHM_`), `rpr_` (`RPR_`), `rpt_` (`RPT_`), `rvc_` (`RVC_`), `rdv_` (`RDV_`), `rdb_` (`RDB_`), `rtb_` (`RTB_`), `grd_` (`GRD_`), `spb_` (`SPB_`), `psq_` (`PSQ_`), `dmc_` (`DMC_`), `dck_` (`DCK_`), `dpp_` (`DPP_`), `tpe_` (`TPE_`), `udc_` (`UDC_`), `msc_` (`MSC_`), `tsp_` (`TSP_`), `rwd_` (`RWD_`), `rck_` (`RCK_`), `rlv_` (`RLV_`), `bnp_` (`BNP_`), `brp_` (`BRP_`), `cbk_` (`CBK_`), `rsg_` (`RSG_`), `ch4_`, `vdb_` (`VDB_`), `rdr_` (`RDR_`), `rbz_` (`RBZ_`), `rde_` (`RDE_`), `htm_` (`HTM_`), `ovb_` (`OVB_`), `rvv_` (`RVV_`), `pdl_` (`PDL_`), `msq_` (`MSQ_`), `asw_` (`ASW_`), `mdt_` (`MDT_`), `ch5_`, `ch6_`, `ch7_`, `pha_` (`PHA_`), `spc_` (`SPC_`), `geq_` (`GEQ_`), `sps_` (`SPS_`), `stf_` (`STF_`), `tpr_` (`TPR_`), `mbi_` (`MBI_`), `spf_` (`SPF_`), `raz_` (`RAZ_`), `mbl_` (`MBL_`), `ch8_` (`Ch8*`), `tzf_` (`TZF_`), `apd_` (`APD_`), `mbt_` (`MBT_`), `spdl_` (`SPDL_`), `mss_` (`MSS_`), `dtl_` (`DTL_`), `rmd_` (`RMD_`), `rfb_` (`RFB_`), `hcf_` (`HCF_`), `mbg_` (`MBG_`), `ch9_` (`Ch9*`), `slt_` (`SLT_`), `blv_` (`BLV_`), `enc_` (`ENC_`), `spp_` (`SPP_`), `rhp_` (`RHP_`), `pst_` (`PST_`), `dfl_` (`DFL_`), `tfs_` (`TFS_`), `hfb_` (`HFB_`), `bdr_` (`BDR_`), `ch10_`, `tp_` (`TP_`), `ben_` (`BEN_`), `csd_` (`CSD_`), `erf_` (`ERF_`), `ofz_` (`OFZ_`), `poc_` (`POC_`), `sct_` (`SCT_`), `msl_` (`MSL_`), `rbl_` (`RBL_`), `bbp_` (`BBP_`), `fsh_` (`FSH_`), `sdk_` (`SDK_`), `spm_` (`SPM_`), `meq_` (`MEQ_`), `tns_` (`TNS_`), `vun_` (`VUN_`), `msd_` (`MSD_`), `drb_` (`DRB_`), `abq_` (`ABQ_`), `dsq_` (`DSQ_`), `dww_` (`DWW_`), `ch11_` (`Ch11*`), `ch12_`, `fxr_` (`FXR_`), `ftc_` (`FTC_`), `opc_` (`OPC_`), `vmc_` (`VMC_`), `bbk_` (`BBK_`), `dre_` (`DRE_`), `dfd_` (`DFD_`), `srz_` (`SRZ_`), `rcd_` (`RCD_`), `rtm_` (`RTM_`, `RtmConfig`), `ddo_` (`DDO_`, `Ddo*`), `ch13_` (`Ch13*`), `dbc_` (`DBC_`), `mbk_` (`MBK_`, `Mbk*`), `ldf_` (`LDF_`, `LdfChan`), `ffb_` (`FFB_`), `ste_` (`STE_`, `SteFlags`), `sdt_` (`SDT_`), `adb_` (`ADB_`), `rpd_` (`RPD_`), `dspn_` (`DSPN_`), `bwr_` (`BWR_`), `ch14_` (`Ch14*`), `amx_` (`AMX_`), `bdl_` (`BDL_`), `bxt_` (`BXT_`), `cbl_` (`CBL_`), `ch15_` (`Ch15*`), `ch16_` (`Ch16*`), `ch17_` (`Ch17*`), `che_` (`CHE_`), `csh_` (`CSH_`), `ctf_` (`CTF_`), `das_` (`DAS_`), `dkv_` (`DKV_`), `dtr_` (`DTR_`), `dyr_` (`DYR_`), `dys_` (`DYS_`), `dyw_` (`DYW_`), `emd_` (`EMD_`), `eug_` (`EUG_`), `evp_` (`EVP_`), `exv_` (`EXV_`), `hsc_` (`HSC_`), `lce_` (`LCE_`), `lcr_` (`LCR_`), `msg_` (`MSG_`), `mst_` (`MST_`), `pas_` (`PAS_`), `pbn_` (`PBN_`), `pkm_` (`PKM_`), `prk_` (`PRK_`), `psg_` (`PSG_`), `pxc_` (`PXC_`), `rcs_` (`RCS_`), `rth_` (`RTH_`), `sbs_` (`SBS_`), `sbt_` (`SBT_`), `sgr_` (`SGR_`), `slh_` (`SLH_`), `tpn_` (`TPN_`), `trw_` (`TRW_`), `txb_` (`TXB_`), `vhl_` (`VHL_`), `vtd_` (`VTD_`), `xmr_` (`XMR_`)
  - `pkg/sounds/phys/`: `wg_`, `pq_`, `pv_`, `pg_`, `pj_`, `ec_`, `sb_`, `sy_`, `fp_`, `op_`, `pd_`, `sx_`, `sm_`, `sh_`, `kb_`, `wh_`, `tc_`, `pn_`, `pb_`, `ps2_`, `pa2_`, `pfs_` (`PFS_`, `Pfs*`), `arkp_` (`ARKP_`, `ARK_TINE_`/`ARK_REED_`/`ARK_STN_` in `data/`), `xp_` (`XP_`), `im_` (`IM_`), `sht_` (`SHT_`), `lq_` (`LQ_`), `fst_` (`FST_`), `clt_` (`CLT_`), `msx_` (`MSX_`), `amb_` (`AMB_`), `sfxc_`, `arxf_` (`ARXF_`), `frt_` (`FRT_`), `bdf_` (`BDF_`), `cmb_` (`CMB_`), `fna_` (`FNA_`), `vhc_` (`VHC_`), `prp_` (`PRP_`), `scf_` (`SCF_`), `cnm_` (`CNM_`), `arc_` (`ARC_`), `crd_` (`CRD_`), `spt_` (`SPT_`), `hrr_` (`HRR_`), `wks_` (`WKS_`), `hhd_` (`HHD_`), `elm_` (`ELM_`), `sfxc2_` (`SFXC2_`), `rtc_` (`RTC_`), `rla_` (`RLA_`), `ord_` (`ORD_`), `mdv_` (`MDV_`), `ice_` (`ICE_`), `fn2_` (`FN2_`), `ktc_` (`KTC_`), `ocn_` (`OCN_`), `crt_` (`CRT_`), `bdft_` (`BDFT_`), `ckw_` (`CKW_`), `dml_` (`DML_`), `elc_` (`ELC_`), `fstd_`, `lbr_` (`LBR_`), `sgl_` (`SGL_`), `stw_` (`STW_`), `sty_` (`STY_`), `tbt_` (`TBT_`), `xpd_` (`XPD_`)
  - `pkg/sounds/synth/`: `pl_`, `bo_`, `ml_`, `ns_`, `tr_`, `ew_`, `hb_`, `hn_`, `mt_`, `mb_`, `ss_`, `pk_`, `bd_`, `cp_`, `po_`, `st_`, `rs_`, `pt_`, `en_`, `lg_`, `cat_`, `dp_`, `dpm_`, `dpl_`, `dv_`, `dcy_`, `dbk_`, `dba_`, `dk_`, `eh_`, `ht_`, `ks_`, `sk_`, `ru_`, `wb_`, `fr_`, `sn_`, `my_`, `og_`, `hv_`, `hv2_` (`HV2_`), `mrg_` (`MRG_`), `ocy_` (`OCY_`), `HD_`, `HD2_`, `SD_`, `h2_`, `ht2_`, `hm_`, `hr_`, `h4_`, `h4i_`, `h5_`, `ub_`, `ubd_`, `ubs_`, `ub3_`, `ub4_` (`UB4_`), `su_`, `cy_`, `cy3_`, `br_`, `br2_`, `sw_`, `dj_`, `hc_`, `hm3_`, `bl_`, `bld_` (`BLD_`), `mbx_` (`MBX_`), `dbp_`, `ddm_`, `ww_`, `wwd_`, `rd_`, `acc_`, `bro_`, `ppo_`, `mnd_`, `bw_`, `bwd_` (`BWD_`), `chs_` (`CHS_`), `plk_`, `pld_` (`PLD_`), `lb_`, `lbd_` (`LBD_`), `brs_` (`BRS_`), `wp_`, `mg_` (`MG_`), `pba_` (`PBA_`), `vgl_` (`VGL_`), `vtr_` (`VTR_`), `g2p_`, `vtl_`, `chd_` (`CHD_`), `chr_` (`CHR_`), `ara_` (`ARA_`), `are_` (`ARE_`), `areb_`, `ark_` (`ARK_`, `ARK_ACC_` in `data/`), `aru_` (`ARU_`), `arx_` (`ARX_`), `bgp_` (`BGP_`), `hap_` (`HAP_`), `ard_` (`ARD_`), `arm_` (`ARM_`), `armp_` (`ARMP_`), `arh_` (`ARH_`), `ars_` (`ARS_`), `arw_` (`ARW_`), `anp_` (`ANP_`), `fm6_` (`FM6_`), `wvt_` (`WVT_`), `wco_` (`WCO_`), `ads_` (`ADS_`), `arp_` (`ARP_`), `psc_`, `gpk_` (`GPK_`), `gam_` (`GAM_`), `gep_`, `gel_` (`GEL_`), `gac_` (`GAC_`), `gwl_` (`GWL_`), `gst_` (`GST_`), `gct_`, `cats_`, `vfm_` (`VFM_`), `bws_` (`BWS_`), `tnp_` (`TNP_`), `wlw_` (`WLW_`), `wlr_` (`WLR_`), `wlm_` (`WLM_`), `wld_` (`WLD_`), `wlc_`, `ork_` (`ORK_`), `orf_` (`ORF_`), `ohd_` (`OHD_`), `orw_` (`ORW_`), `orc_` (`ORC_`), `stm_` (`STM_`), `tpk_` (`TPK_`), `pds_` (`PDS_`), `adv_` (`ADV_`), `vcs_` (`VCS_`), `mdc_` (`MDC_`), `flb_` (`FLB_`), `flw_` (`FLW_`), `flr_` (`FLR_`), `flp_` (`FLP_`), `fls_` (`FLS_`), `flc_` (`FLC_`), `skb_` (`SKB_`), `ske_` (`SKE_`), `skc_` (`SKC_`), `skv_` (`SKV_`), `skp_` (`SKP_`), `skk_` (`SKK_`), `hrb_` (`HRB_`), `hrg_` (`HRG_`), `hrw_` (`HRW_`), `hrp_` (`HRP_`), `hrm_` (`HRM_`), `hrc_` (`HRC_`), `grn_` (`GRN_`), `chp_` (`CHP_`), `pmr_` (`PMR_`), `kps_` (`KPS_`), `xpc_` (`XPC_`), `atp_` (`ATP_`), `atw_` (`ATW_`), `atb_` (`ATB_`), `atg_` (`ATG_`), `atr_` (`ATR_`), `atc_` (`ATC_`), `cate_` (`CATE_`), `stx_`, `lth_` (`LTH_`), `lta_` (`LTA_`), `lte_` (`LTE_`), `ltc_` (`LTC_`), `flt_` (`FLT_`, `Flt*`), `hzp_` (`HZP_`), `hzm_` (`HZM_`), `hzd_` (`HZD_`), `hzs_` (`HZS_`), `hzc_` (`HZC_`), `slp_` (`SLP_`), `slk_` (`SLK_`), `slw_` (`SLW_`), `slb_` (`SLB_`), `slc_` (`SLC_`), `mrp_` (`MRP_`), `mrw_` (`MRW_`), `mrd_` (`MRD_`), `mrc_` (`MRC_`), `bnj_` (`BNJ_`), `jwr_` (`JWR_`), `stx2_`, `eqx_` (`EQX_`), `eqs_` (`EQS_`), `eqp_` (`EQP_`), `eqw_` (`EQW_`), `sp5_` (`SP5_`), `g2d_` (`G2D_`), `g2c_` (`G2C_`), `vsm_` (`VSM_`), `VOC_`, `nct_` (`NCT_`), `ncs_` (`NCS_`), `ncp_` (`NCP_`), `ncm_` (`NCM_`), `ncw_` (`NCW_`), `PZA_`/`PZB_`/`PZC_`/`PZN_` (in `data/`), `aut_`, `cdb_` (`CDB_`), `cdg_` (`CDG_`), `cdk_` (`CDK_`), `cdm_` (`CDM_`), `cdn_` (`CDN_`), `cdp_` (`CDP_`), `ddm2_`, `dph_` (`DPH_`), `lyp_` (`LYP_`, `Lyp*`), `lyr_` (`LYR_`), `mlp_` (`MLP_`), `SP6_` (in `data/`), `sp7_` (`SP7_`), `sp8_` (`SP8_`), `stx3_`, `vc5c_`, `vch_` (`VCH_`), `vnp_` (`VNP_`), `vow_` (`VOW_`), `vpk_` (`VPK_`), `vth_` (`VTH_`), `wph_` (`WPH_`), `wvc_` (`WVC_`)
  - `pkg/sounds/voice/`: `vs_`, `vy_`, `vr_`, `vx_`, `vd_`, `vk_`, `ve_`, `vc_`, `vp_`, `vo_`, `vf_`, `vt_`, `py_`, `pw_`, `arxv_` (`ARXV_`), `arxv5_` (`ARXV5_`), `vdc_` (`VDC_`), `vcr_`, `vwd_` (`VWD_`), `vsg_` (`VSG_`), `vrs_` (`VRS_`), `vpr_` (`VPR_`), `vfx2_` (`VFX2_`), `vtb_` (`VTB_`), `vcl_` (`VCL_`), `vrm_` (`VRM_`), `vah_` (`VAH_`), `vdr_` (`VDR_`), `vnd_` (`VND_`), `vrf_` (`VRF_`)
  - `pkg/sounds/score/`: `sp_`, `sa_`, `scr_`, `smx_` (`SMX_`, `mix.blood`), `skt_` (`sketch.blood`), `sq_`, `syr_`, `sgv_`, `sgh_`, `sghn_`, `ck_`, `mf_`, `rg_`, `rk_` (`RK_`), `pc_`, `shp_`, `shs_`, `cue_` (`CUE_`), `smf_` (`SMF_`), `vpc_`
  - `pkg/sounds/tests/`: `lw_`, `ct_`, `p3_`, `p4_`, `pfst_` (`PFST_`), `hq_`, `hq2_`, `kt_`, `rq_`, `oq_`, `tg_`, `rt3_`, `rt4_`, `rt10_`, `uq_`, `ub10_`, `dq_`, `mx9_`, `dl9_`, `dl9e_`, `dr9_`, `dr10_`, `hn9_`, `hn10_`, `hb10_`, `hr10_`, `hpt_`, `blt_`, `dr11_`, `dr12_`, `wwt_`, `rdt_`, `gtt_`, `bwt_`, `plt_`, `syrt_`, `lbt_`, `mtt_`, `arrt_`, `arrt7_`, `vct_`, `arat_`, `arat7_`, `aret_`, `arkt_`, `ark7_`, `arut_`, `sfxt_`, `arxt_`, `frtt_`, `ardt_`, `armt_`, `arm7t_`, `arht_`, `arht7_`, `arst_`, `arst7_`, `arwt_`, `arwt7_`, `plkt_`, `dfxt_`, `dfxt2_`, `cfxt_`, `cfx2_`, `dawt_`, `psyt_`, `gft_`, `vrt2_`, `vst2_`, `chnt_`, `gckt_`, `soht_`, `fxat_` (`FXAT_`), `shht_`, `aspt_`, `fx3t_`, `bfwt_`, `rvft_`, `rvrt_`, `snat_`, `tnpt_` (`TNPT_`), `wlat_`, `wlbt_`, `fx4t_` (`FX4T_`), `fx4b_`, `prpt_`, `snct_`, `pf3t_`, `fx5t_` (`FX5T_`), `fx5b_`, `gv3t_`, `mdst_` (`MDST_`), `ch4t_`, `wlct_`, `fx6t_` (`FX6T_`), `fx6b_` (`FX6B_`), `dhct_`, `skbt_` (`SKBT_`), `ch5t_`, `wldt_` (`WLDT_`), `xpst_` (`XPST_`), `pf4t_`, `sawt_`, `wh2t_` (`WH2T_`), `fx7t_` (`FX7T_`), `fx7b_` (`FX7B_`), `epgt_` (`EPGT_`), `pp2t_` (`PP2T_`), `pf5t_` (`PF5T_`), `sfet_` (`SFET_`), `sfdt_` (`SFDT_`), `ch8t_` (`Ch8t*`), `vc3t_`, `wlet_` (`WLET_`), `cw3t_` (`CW3T_`), `fx8t_` (`FX8T_`), `fx8b_` (`FX8B_`), `csmt_`, `hwht_` (`HWHT_`), `a19t_` (`A19T_`), `ch9t_` (`Ch9t*`), `dk16t_` (`DK16T_`), `sxh3t_` (`SXH3T_`), `pf6t_` (`PF6T_`), `sxh4t_` (`SXH4T_`), `txht_` (`TXHT_`), `sobt_` (`SOBT_`), `ltht_` (`LTHT_`), `crdht_` (`CRDHT_`), `fx9t_` (`FX9T_`), `vr2t_` (`VR2T_`), `ch10t_`, `pf7t_` (`PF7T_`), `whc3t_` (`WHC3T_`), `pf8t_` (`PF8T_`), `sxft_` (`SXFT_`), `fx10t_` (`FX10T_`), `wlft_` (`WLFT_`), `wlgt_` (`WLGT_`), `wlht_` (`WLHT_`), `bsbt_` (`BSBT_`), `fx11t_` (`FX11T_`), `pf9t_` (`PF9T_`), `ch11t_` (`Ch11t*`), `sxgt_` (`SXGT_`), `bwh2t_` (`BWH2T_`), `vr3t_` (`VR3T_`), `ch12t_`, `pf10t_` (`PF10T_`), `vc4t_` (`VC4T_`), `dk22t_` (`DK22T_`), `sxh5t_` (`SXH5T_`), `wofht_` (`WOFHT_`), `fxrt_` (`FXRT_`), `fx12t_` (`FX12T_`), `sbkt_` (`SBKT_`), `ch13t_` (`Ch13t*`), `lght_` (`LGHT_`), `eqxt_` (`EQXT_`), `pf11t_` (`PF11T_`), `stht_` (`STHT_`), `dqht_` (`DQHT_`), `ahht_` (`AHHT_`), `sp5t_` (`SP5T_`), `cs2t_` (`CS2T_`), `sxht_` (`SXHT_`), `fx13t_` (`FX13T_`), `cw4t_` (`CW4T_`), `pwbt_` (`PWBT_`, `PwbtStats`), `hbkt_` (`HBKT_`), `ch14t_` (`Ch14t*`), `sxhwt_` (`SXHWT_`), `g2dt_` (`G2DT_`), `vftt_` (`VFTT_`), `nctt_` (`NCTT_`), `cdnt_` (`CDNT_`), `ch15t_`, `ch16t_`, `ch17t_`, `chcat_` (`CHCAT_`), `chcbt_` (`CHCBT_`), `chcct_` (`CHCCT_`), `chcdt_` (`CHCDT_`), `chcet_` (`CHCET_`), `cp2bt_` (`CP2BT_`), `cp2t_` (`CP2T_`), `cpt_` (`CPT_`), `cw5t_` (`CW5T_`), `dk26t_` (`DK26T_`), `fx14t_` (`FX14T_`), `fx15t_` (`FX15T_`), `fx16t_` (`FX16T_`), `fx17t_` (`FX17T_`), `hirat_` (`HIRAT_`), `hirbt_` (`HIRBT_`), `lyrt_` (`LYRT_`), `lyrt3_` (`LYRT3_`), `nctwt_` (`NCTWT_`), `pf12t_` (`PF12T_`), `sp6t_` (`SP6T_`), `sp7t_` (`SP7T_`), `sp8t_` (`SP8T_`), `sxebt_` (`SXEBT_`), `sxhbt_` (`SXHBT_`), `sxhct_` (`SXHCT_`), `sxhdt_` (`SXHDT_`), `sxhet_` (`SXHET_`), `sxit_`, `sxiwt_` (`SXIWT_`), `sxjt_`, `sxjwt_` (`SXJWT_`), `sxrat_`, `sxrbt_`, `sxrwt_` (`SXRWT_`), `vc5bt_` (`VC5BT_`), `vc5ct_` (`VC5CT_`), `vc5t_` (`VC5T_`), `vnpt_` (`VNPT_`), `vowt_` (`VOWT_`), `vpkt_`, `vpkt2_`, `vr4t_`, `vr5t_` (`VR5T_`), `vtht_` (`VTHT_`)
  - `pkg/sounds/io/`: `sio_` (`SIO_`)
  - `pkg/sounds/verify/`: `cv_`, `pa_`, `lr_`, `sg_`, `ax_`, `cs_`, `in_`, `mc_`, `psh_`, `dm_`, `tk_`, `tn_`, `tb_`, `hf_`, `hf2_` (`HF2_`), `hf4_`, `hf4i_`, `hf5_`, `hj_`, `sf_`, `sf_ub_`, `dy_`, `ea_`, `ez_`, `eo_`, `et_`, `es_`, `er_`, `epy_`, `hx_`, `eq_`, `ew10_`, `qi_`, `qa_`, `sgt_`, `vft_` (`VFT_`), `vftt_` (`VFTT_`)
  - `pkg/sounds/stage/`: `sg_`, `sgs_`, `sgc_`, `ws_`, `gtr_`, `wse_`, `wrl_`, `wcn_`, `wvg_` (`WVG_`), `wbf_` (`WBF_`), `wml_` (`WML_`), `whl_` (`WHL_`), `wck_` (`WCK_`), `wnt_` (`WNT_`), `psl_` (`PSL_`), `ppr_` (`PPR_`), `pp2_` (`PP2_`), `sgm_`, `sgmt_`, `sgp_` (`SGP_`), `pvc_`, `ppy_`, `pgt_`, `sgm2_` (`SGM2_`), `pwo_`, `phr_`, `psk_`, `pmd_`, `pxp_`, `w3a_` (`W3A_`), `w3b_` (`W3B_`), `w3c_` (`W3C_`), `w3d_` (`W3D_`), `w3e_` (`W3E_`), `w3f_` (`W3F_`), `nc3t_` (`NC3T_`), `pat_`, `plu_`, `w4a_` (`W4A_`), `w4b_` (`W4B_`), `w4c_` (`W4C_`), `w4d_` (`W4D_`), `w4e_` (`W4E_`), `w4f_` (`W4F_`), `nc4t_` (`NC4T_`), `phrz_`, `psol_`, `pmrd_`, `peqx_`, `w4g_`, `w4h_`, `w4i_`, `w4j_`, `w4k_`, `nc4bt_`, `nc5t_` (`NC5T_`), `pcdn_`, `pnct_`, `pvnp_`, `sgm3_`, `w5a_`, `w5b_`, `w5c_`, `w5d_`, `w5e_`
  - `live/`: `lv_` (`LV_`), `lt_`
  - `plugins/`: `plg_` (`PLG_`, `Plg*`), `plgt_`
  - `cli/lab/`: `lmc_`, `lfx_` (`LFX_`), `lv_`, `lvp_` (`LVP_`), `lvpt_`
  - `labs/`: `fxb3_` (`fx_bench_wave3.blood`), `tnl_` (`TNL_`), `vl_`, `sp6_` (`SP6_`), `sp7l_` (`SP7L_`), `sp8l_` (`SP8L_`), `vpl_` (`VPL_`)
  - `studio/`: `md_`, `mi_`, `mp_`, `hp_`, `hs_`, `jb_`, `om_`, `oa_`, `op_`, `jq_`, `od_`, `rx_`, `ro_`, `cx_`
  - `tools/sounds_ctl/`: `sc_`
