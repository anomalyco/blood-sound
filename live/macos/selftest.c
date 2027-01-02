// selftest.c: silent --selftest, --bench, and --render-wav modes for blood-piano.
// Never calls AudioOutputUnitStart or opens any CoreAudio output device.

#include "host_common.h"

#include <errno.h>
#include <malloc/malloc.h>
#include <math.h>
#include <time.h>
#include <unistd.h>

// Compile-time ABI layout & constant checks matching sounds.live (live/engine.blood).
_Static_assert(sizeof(sounds_live_Event) == 12, "sounds_live_Event size");
_Static_assert(_Alignof(sounds_live_Event) == 4, "sounds_live_Event align");
_Static_assert(offsetof(sounds_live_Event, offset) == 0, "Event.offset");
_Static_assert(offsetof(sounds_live_Event, kind) == 4, "Event.kind");
_Static_assert(offsetof(sounds_live_Event, data1) == 5, "Event.data1");
_Static_assert(offsetof(sounds_live_Event, data2) == 6, "Event.data2");
_Static_assert(offsetof(sounds_live_Event, flags) == 7, "Event.flags");
_Static_assert(offsetof(sounds_live_Event, value) == 8, "Event.value");

_Static_assert(MODEL_COUNT == 7, "MODEL_COUNT");
_Static_assert(PRESET_COUNT == 9, "PRESET_COUNT");
_Static_assert(ROOM_COUNT == 10, "ROOM_COUNT");
_Static_assert(KNOB_COUNT == 16, "KNOB_COUNT");
_Static_assert(sizeof(k_models) / sizeof(k_models[0]) == MODEL_COUNT, "k_models length");
_Static_assert(sizeof(k_presets) / sizeof(k_presets[0]) == PRESET_COUNT, "k_presets length");
_Static_assert(sizeof(k_rooms) / sizeof(k_rooms[0]) == ROOM_COUNT, "k_rooms length");
_Static_assert(sizeof(k_knobs) / sizeof(k_knobs[0]) == KNOB_COUNT, "k_knobs length");

_Static_assert(EV_NOTE_OFF == 0 && EV_NOTE_ON == 1 && EV_CC == 2 && EV_SET_KNOB == 3, "EV 0..3");
_Static_assert(EV_SET_GAIN_DB == 4 && EV_SET_VEL_CURVE == 5 && EV_ALL_NOTES_OFF == 6, "EV 4..6");
_Static_assert(EV_ALL_SOUND_OFF == 7 && EV_SET_ROOM_MIX == 8 && EV_FLAG_FLOAT == 1, "EV 7..8/flag");
_Static_assert(BS_STATUS_OK == 0 && BS_STATUS_INVALID == -1 && BS_STATUS_BUSY == -2 &&
               BS_STATUS_BAD_ARG == -3 && BS_STATUS_FAULT == -4, "BS_STATUS_*");

static bool test_abi_contract(void) {
    if (bs_piano_model_count() != MODEL_COUNT) return false;
    if (bs_piano_knob_count() != KNOB_COUNT) return false;
    for (int i = 0; i < MODEL_COUNT; ++i) if (!k_models[i] || !k_models[i][0]) return false;
    for (int i = 0; i < PRESET_COUNT; ++i) if (!k_presets[i] || !k_presets[i][0]) return false;
    for (int i = 0; i < ROOM_COUNT; ++i) if (!k_rooms[i] || !k_rooms[i][0]) return false;
    for (int i = 0; i < KNOB_COUNT; ++i) if (!k_knobs[i] || !k_knobs[i][0]) return false;

    // Out-of-range model and room must be rejected by sounds.live.
    if (bs_piano_create(MODEL_COUNT, 48000, 128, 0, 0, 0.0f, 1) != 0) return false;
    if (bs_piano_create(0, 48000, 128, 0, ROOM_COUNT, 0.0f, 1) != 0) return false;

    // Every preset in 0..PRESET_COUNT-1 and every room in 0..ROOM_COUNT-1 must construct cleanly.
    for (uint32_t p = 0; p < PRESET_COUNT; ++p) {
        uint64_t hp = bs_piano_create(0, 48000, 64, p, 0, 0.0f, 1);
        if (!hp || !bs_destroy_checked(hp)) return false;
    }
    for (uint32_t rm = 0; rm < ROOM_COUNT; ++rm) {
        uint64_t hr = bs_piano_create(0, 48000, 64, PRESET_COUNT - 1, rm, -1.0f, 1);
        if (!hr || !bs_destroy_checked(hr)) return false;
    }

    // Status code contract for invalid handles and bad arguments.
    float l[16] = {0}, r[16] = {0}, pk = 0.0f;
    sounds_live_Event dummy = mk_ev(0, EV_NOTE_OFF, 60, 0, 0.0f);
    if (bs_piano_destroy(0) != BS_STATUS_INVALID) return false;
    if (bs_piano_set_knob(0, 0, 0.5f) != BS_STATUS_INVALID) return false;
    if (bs_piano_set_gain_db(0, 0.0f) != BS_STATUS_INVALID) return false;
    if (bs_piano_set_vel_curve(0, 1.0f) != BS_STATUS_INVALID) return false;
    if (bs_piano_process(0, &dummy, 0, l, 0, r, 0, &pk) != BS_STATUS_INVALID) return false;

    uint64_t h = bs_piano_create(0, 48000, 64, 0, 0, 0.0f, 1);
    if (!h) return false;
    bool ok = bs_piano_set_knob(h, KNOB_COUNT - 1, 440.0f) == BS_STATUS_OK &&
              bs_piano_set_knob(h, KNOB_COUNT, 0.5f) == BS_STATUS_BAD_ARG &&
              bs_piano_set_gain_db(h, NAN) == BS_STATUS_BAD_ARG &&
              bs_piano_set_vel_curve(h, -1.0f) == BS_STATUS_BAD_ARG &&
              bs_piano_process(h, &dummy, 0, l, 16, r, 8, &pk) == BS_STATUS_BAD_ARG &&
              bs_piano_process(h, &dummy, 1, l, 16, r, 16, &pk) == BS_STATUS_OK;
    ok = (bs_piano_destroy(h) == BS_STATUS_OK) && ok;
    ok = (bs_piano_destroy(h) == BS_STATUS_INVALID) && ok;
    return ok;
}

typedef struct {
    uint64_t handle;
    uint32_t frames;
    int blocks;
    const sounds_live_Event *first_evs;
    size_t first_nev;
    const sounds_live_Event *mid_evs;
    size_t mid_nev;
    int mid_block;
    int measure_from;
    bool ok;
    int32_t last_rc;
    int32_t trap_code;
    uint64_t bad_samples;
    float max_peak;
    double tail_rms;
    uint64_t heap_delta;
    uint64_t copy_delta;
    uint64_t malloc_calls;
    long rt_malloc_blocks;
    long rt_malloc_bytes;
} RtJob;

static void *rt_job_thread(void *arg) {
    RtJob *j = (RtJob *)arg;
    if (bs_rt_thread_enter() != 0) { j->ok = false; j->last_rc = -99; return NULL; }
    float l[512], r[512];
    uint32_t n = j->frames > 512 ? 512 : j->frames;
    uint64_t a0 = 0, c0 = 0;
    malloc_statistics_t m2, m3;
    memset(&m2, 0, sizeof(m2));
    double sq = 0.0;
    uint64_t cnt = 0;
    j->ok = true;

    for (int b = 0; b < j->blocks; ++b) {
        if (b == j->measure_from) {
            a0 = bs_piano_heap_allocs();
            c0 = bs_piano_buffer_copies();
            malloc_zone_statistics(NULL, &m2);
            alloc_watch_begin(0);
        }
        const sounds_live_Event *ev = NULL;
        size_t nev = 0;
        if (b == 0 && j->first_nev > 0) { ev = j->first_evs; nev = j->first_nev; }
        else if (b == j->mid_block && j->mid_nev > 0) { ev = j->mid_evs; nev = j->mid_nev; }
        float pk = 0.0f;
        int32_t rc = bs_piano_process(j->handle, ev, nev, l, n, r, n, &pk);
        int32_t tc = bs_rt_last_trap_code();
        if (rc != BS_STATUS_OK || tc != 0) {
            j->ok = false; j->last_rc = rc; j->trap_code = tc;
            break;
        }
        if (pk > j->max_peak) j->max_peak = pk;
        for (uint32_t i = 0; i < n; ++i) {
            if (!isfinite(l[i]) || !isfinite(r[i])) j->bad_samples++;
            if (b >= j->blocks - 24) { sq += (double)l[i] * l[i] + (double)r[i] * r[i]; cnt += 2; }
        }
    }
    if (j->measure_from >= 0 && j->measure_from < j->blocks) {
        j->malloc_calls = alloc_watch_end(0);
        malloc_zone_statistics(NULL, &m3);
        j->heap_delta = bs_piano_heap_allocs() - a0;
        j->copy_delta = bs_piano_buffer_copies() - c0;
        j->rt_malloc_blocks = (long)m3.blocks_in_use - (long)m2.blocks_in_use;
        j->rt_malloc_bytes = (long)m3.size_in_use - (long)m2.size_in_use;
    }
    j->tail_rms = cnt ? sqrt(sq / (double)cnt) : 0.0;
    bs_rt_thread_leave();
    return NULL;
}

static bool run_rt_job(RtJob *j) {
    if (j->handle == 0) return false;
    pthread_t th;
    if (pthread_create(&th, NULL, rt_job_thread, j) != 0) return false;
    if (pthread_join(th, NULL) != 0) return false;
    return j->ok && j->bad_samples == 0;
}

static double selftest_pedal_rms(uint8_t cc64, bool *ok_out) {
    uint64_t h = bs_piano_create(0, 48000, 128, 0, 0, 0.0f, 99);
    sounds_live_Event start[2] = { mk_ev(0, EV_CC, 64, cc64, 0), mk_ev(0, EV_NOTE_ON, 60, 100, 0) };
    sounds_live_Event rel[1] = { mk_ev(0, EV_NOTE_OFF, 60, 64, 0) };
    RtJob j = { .handle = h, .frames = 128, .blocks = 160,
                .first_evs = start, .first_nev = 2,
                .mid_evs = rel, .mid_nev = 1, .mid_block = 40, .measure_from = -1 };
    bool ok = run_rt_job(&j);
    if (!bs_destroy_checked(h)) ok = false;
    *ok_out = ok;
    return ok ? j.tail_rms : -1.0;
}

static bool test_cli_parser(void) {
    Config c;
    char *bad[][4] = {
        { "bp", "--gain", "--selftest", NULL },
        { "bp", "--midi", "--list", NULL },
        { "bp", "--device", "-h", NULL },
        { "bp", "--room-mix", "--bench", NULL },
        { "bp", "--render-wav", "--list", NULL },
        { "bp", "--gain", "abc", NULL },
        { "bp", "--gain", "1.5x", NULL },
        { "bp", "--gain", "nan", NULL },
        { "bp", "--gain", "99", NULL },
        { "bp", "--buffer", "128x", NULL },
        { "bp", "--vel-curve", "0.5x", NULL },
        { "bp", "--knob", "felt=0.5x", NULL },
        { "bp", "--channel", "17", NULL },
        { "bp", "--piano", "--selftest", NULL },
        { "bp", "--preset", "--selftest", NULL },
        { "bp", "--room", "--selftest", NULL },
        { "bp", "--room", "no_such_room", NULL },
        { "bp", "--unknown", NULL, NULL },
        { "bp", "--gain", NULL, NULL },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        int ac = 0;
        while (ac < 4 && bad[i][ac]) ++ac;
        if (parse_args(ac, bad[i], &c, NULL)) return false;
    }
    char *good[] = { "bp", "--piano", "close_grand", "--room", "hamilton_mausoleum", "--gain", "-3.5", "--room-mix", "0.25", "--buffer", "64",
                     "--vel-curve", "1.25", "--knob", "piano.felt=0.4", "--channel", "2", "--selftest" };
    if (!parse_args((int)(sizeof(good) / sizeof(good[0])), good, &c, NULL)) return false;
    if (!(c.model == 6u && c.room == 9u && fabsf(c.gain_db - (-3.5f)) < 1e-6f && c.buffer_frames == 64 && c.channel == 2 &&
          c.knob_set[1] && fabsf(c.knob_val[1] - 0.4f) < 1e-6f && c.do_selftest)) return false;
    char *new_rooms[4] = { "york_minster", "lady_chapel", "dixon_studio", "hamilton_mausoleum" };
    for (uint32_t i = 0; i < 4u; ++i) {
        char *rav[] = { "bp", "--room", new_rooms[i] };
        if (!parse_args(3, rav, &c, NULL) || c.room != 6u + i) return false;
    }
    return true;
}

typedef struct {
    DspHost *host;
    uint64_t io_malloc_calls;
    uint64_t bad_samples;
    float max_peak;
    bool invalid_layout_ok;
    bool oversize_ok;
    bool cb1_no_underrun;
} IoSimJob;

// Simulated CoreAudio IO thread: NEVER calls bs_rt_thread_enter().
static void *io_sim_thread(void *arg) {
    IoSimJob *j = (IoSimJob *)arg;
    float l[512], r[512];
    uint8_t abl_mem[sizeof(AudioBufferList) + sizeof(AudioBuffer)];
    AudioBufferList *abl = (AudioBufferList *)abl_mem;
    abl->mNumberBuffers = 2;
    abl->mBuffers[0] = (AudioBuffer){ 1, 128 * sizeof(float), l };
    abl->mBuffers[1] = (AudioBuffer){ 1, 128 * sizeof(float), r };

    // Enable allocation counting BEFORE callback #1.
    alloc_watch_begin(1);

    for (int b = 0; b < 48; ++b) {
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp ts = { .mHostTime = mach_absolute_time(), .mFlags = kAudioTimeStampHostTimeValid };
        (void)io_render_cb(j->host, &flags, &ts, 0, 128, abl);
        if (b == 0) j->cb1_no_underrun = (atomic_load(&j->host->underruns) == 0);
        for (int i = 0; i < 128; ++i) {
            if (!isfinite(l[i]) || !isfinite(r[i])) j->bad_samples++;
            float a = fabsf(l[i]), br = fabsf(r[i]);
            if (a > j->max_peak) j->max_peak = a;
            if (br > j->max_peak) j->max_peak = br;
        }
        usleep(1000);
    }

    // Invalid ioData layouts must zero valid buffers and set OutputIsSilence.
    AudioUnitRenderActionFlags f1 = 0, f2 = 0, f3 = 0;
    l[0] = 0.5f;
    abl->mBuffers[1].mData = NULL;
    (void)io_render_cb(j->host, &f1, NULL, 0, 128, abl);
    abl->mBuffers[1].mData = r;
    abl->mBuffers[0].mDataByteSize = 16;
    (void)io_render_cb(j->host, &f2, NULL, 0, 128, abl);
    abl->mNumberBuffers = 1;
    (void)io_render_cb(j->host, &f3, NULL, 0, 128, abl);
    j->invalid_layout_ok = (l[0] == 0.0f) &&
        (f1 & kAudioUnitRenderAction_OutputIsSilence) &&
        (f2 & kAudioUnitRenderAction_OutputIsSilence) &&
        (f3 & kAudioUnitRenderAction_OutputIsSilence);

    // Oversize slice (512 frames when DSP block is 128).
    abl->mNumberBuffers = 2;
    abl->mBuffers[0] = (AudioBuffer){ 1, 512 * sizeof(float), l };
    abl->mBuffers[1] = (AudioBuffer){ 1, 512 * sizeof(float), r };
    AudioUnitRenderActionFlags fo = 0;
    (void)io_render_cb(j->host, &fo, NULL, 0, 512, abl);
    j->oversize_ok = true;
    for (int i = 0; i < 512; ++i) {
        if (!isfinite(l[i]) || !isfinite(r[i])) j->oversize_ok = false;
    }

    j->io_malloc_calls = alloc_watch_end(1);
    return NULL;
}

static bool test_future_and_fairness(void) {
    DspHost *h = dsp_host_alloc();
    if (!h) return false;
    bool ok = (((uintptr_t)h & 63u) == 0u);
    dsp_host_init_state(h, NULL, 48000, 128);
    uint64_t t0 = mach_absolute_time();
    uint64_t blk_ticks = frames_to_ticks(128, 48000);
    // NoteOn now, NoteOff 3 blocks + 20 frames in the future.
    uint64_t off_ticks = frames_to_ticks(3ULL * 128ULL + 20ULL, 48000);
    ok = ok && dsp_host_push(h, &h->midi_ring, t0, mk_ev(0, EV_NOTE_ON, 60, 100, 0)) &&
               dsp_host_push(h, &h->midi_ring, t0 + off_ticks, mk_ev(0, EV_NOTE_OFF, 60, 64, 0));
    sounds_live_Event out[MAX_BLOCK_EVENTS];
    size_t n0 = dsp_collect_events(h, out, t0, true, 128);
    ok = ok && n0 == 1 && out[0].kind == EV_NOTE_ON && h->future.len == 1;
    ok = ok && dsp_collect_events(h, out, t0 + blk_ticks, true, 128) == 0;
    ok = ok && dsp_collect_events(h, out, t0 + 2 * blk_ticks, true, 128) == 0;
    size_t n3 = dsp_collect_events(h, out, t0 + 3 * blk_ticks, true, 128);
    ok = ok && n3 == 1 && out[0].kind == EV_NOTE_OFF && out[0].offset >= 18 && out[0].offset <= 22;

    // Timestamped Program Change: must NOT trigger until its due block; later offset wins.
    ok = ok && dsp_host_push(h, &h->midi_ring, t0 + 2 * blk_ticks + frames_to_ticks(10, 48000),
                             mk_ev(0, EV_HOST_PROG_CHANGE, 2, 0, 0));
    ok = ok && dsp_host_push(h, &h->virt_ring, t0 + 2 * blk_ticks + frames_to_ticks(40, 48000),
                             mk_ev(0, EV_HOST_PROG_CHANGE, 5, 0, 0));
    ok = ok && dsp_collect_events(h, out, t0, true, 128) == 0;
    ok = ok && atomic_load(&h->pending_prog) == -1;
    ok = ok && dsp_collect_events(h, out, t0 + 2 * blk_ticks, true, 128) == 0;
    uint32_t pc_model = 0;
    uint64_t pc_seq = 0;
    ok = ok && h->pc_waiting && dsp_host_take_prog(h, &pc_model, &pc_seq) &&
         pc_model == 5u && pc_seq > 0;
    dsp_host_prog_fail(h, pc_seq); // release PC wait before the fairness subtest

    // Fair 3-ring drain + priority reserve (without panic).
    int pushed = 0;
    for (int i = 0; i < RING_CAP; ++i) {
        if (dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 90, 0))) ++pushed;
    }
    ok = ok && pushed == (RING_CAP - RING_PRIO_RESERVE);
    ok = ok && !dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_CC, 7, 64, 0)); // ordinary CC7 rejected at reserve
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_OFF, 60, 64, 0)); // uses reserved slot
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_CC, 67, 0, 0)); // CC67=0 uses reserved slot
    ok = ok && dsp_host_push(h, &h->virt_ring, 0, mk_ev(0, EV_NOTE_ON, 72, 90, 0));
    ok = ok && dsp_host_push(h, &h->ui_ring, 0, mk_ev(0, EV_SET_GAIN_DB, 0, 0, -6.0f));
    size_t nf = dsp_collect_events(h, out, t0, false, 128);
    bool saw_virt = false, saw_ui = false;
    for (size_t i = 0; i < nf; ++i) {
        if (out[i].kind == EV_NOTE_ON && out[i].data1 == 72) saw_virt = true;
        if (out[i].kind == EV_SET_GAIN_DB) saw_ui = true;
    }
    ok = ok && saw_virt && saw_ui;

    // Panic cutoff: pre-panic backlog (still in midi_ring!), virt/ui NoteOns, and future NoteOn
    // must ALL be discarded, while post-panic NoteOn and control MUST survive after EV_ALL_SOUND_OFF.
    ok = ok && dsp_host_push(h, &h->virt_ring, t0 + 4 * blk_ticks, mk_ev(0, EV_NOTE_ON, 65, 90, 0));
    ok = ok && dsp_host_push(h, &h->ui_ring, 0, mk_ev(0, EV_NOTE_ON, 67, 90, 0));
    dsp_host_panic(h);
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 76, 95, 0));
    ok = ok && dsp_host_push(h, &h->ui_ring, 0, mk_ev(0, EV_SET_GAIN_DB, 0, 0, -3.0f));
    size_t np = dsp_collect_events(h, out, t0, true, 128);
    bool panic_first = (np >= 1 && out[0].kind == EV_ALL_SOUND_OFF);
    bool saw_stale = false, saw_post_note = false, saw_post_gain = false;
    for (size_t i = 0; i < np; ++i) {
        if (out[i].kind == EV_NOTE_ON && out[i].data1 != 76) saw_stale = true;
        if (out[i].kind == EV_NOTE_ON && out[i].data1 == 76) saw_post_note = true;
        if (out[i].kind == EV_SET_GAIN_DB && fabsf(out[i].value - (-3.0f)) < 1e-6f) saw_post_gain = true;
    }
    ok = ok && panic_first && !saw_stale && saw_post_note && saw_post_gain && h->future.len == 0;
    // Also verify no stale backlog leaks on the next block.
    ok = ok && dsp_collect_events(h, out, t0 + 4 * blk_ticks, true, 128) == 0;

    // ANO / drop recovery cutoff: pre-cutoff NoteOns and pedal CCs (CC64/66/67, incl. future)
    // are dropped; pre-cutoff NoteOff and non-pedal CC7 survive; post-cutoff events survive.
    ok = ok && dsp_host_push(h, &h->midi_ring, t0 + 5 * blk_ticks, mk_ev(0, EV_NOTE_ON, 61, 90, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, t0 + 5 * blk_ticks, mk_ev(0, EV_CC, 64, 127, 0));
    ok = ok && dsp_host_push(h, &h->virt_ring, t0 + 5 * blk_ticks, mk_ev(0, EV_CC, 66, 127, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, t0 + 5 * blk_ticks, mk_ev(0, EV_CC, 67, 127, 0));
    ok = ok && dsp_collect_events(h, out, t0, true, 128) == 0 && h->future.len == 4;
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 62, 90, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_CC, 64, 127, 0));
    ok = ok && dsp_host_push(h, &h->virt_ring, 0, mk_ev(0, EV_CC, 66, 127, 0));
    ok = ok && dsp_host_push(h, &h->ui_ring, 0, mk_ev(0, EV_CC, 67, 127, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_OFF, 62, 64, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_CC, 7, 100, 0));
    dsp_host_record_drop(h);
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 79, 90, 0));
    ok = ok && dsp_host_push(h, &h->midi_ring, 0, mk_ev(0, EV_CC, 64, 64, 0));
    size_t na = dsp_collect_events(h, out, t0, true, 128);
    bool ano_first = (na >= 1 && out[0].kind == EV_ALL_NOTES_OFF);
    bool saw_62_on = false, saw_62_off = false, saw_cc7 = false, saw_79 = false;
    bool saw_stale_pedal = false, saw_post_cc64 = false;
    for (size_t i = 0; i < na; ++i) {
        if (out[i].kind == EV_NOTE_ON && out[i].data1 == 62) saw_62_on = true;
        if (out[i].kind == EV_NOTE_OFF && out[i].data1 == 62) saw_62_off = true;
        if (out[i].kind == EV_CC && out[i].data1 == 7 && out[i].data2 == 100) saw_cc7 = true;
        if (out[i].kind == EV_CC && (out[i].data1 == 64 || out[i].data1 == 66 || out[i].data1 == 67)) {
            if (out[i].data1 == 64 && out[i].data2 == 64) saw_post_cc64 = true;
            else saw_stale_pedal = true;
        }
        if (out[i].kind == EV_NOTE_ON && out[i].data1 == 79) saw_79 = true;
    }
    ok = ok && ano_first && !saw_62_on && !saw_stale_pedal && saw_post_cc64 &&
         saw_62_off && saw_cc7 && saw_79 && h->future.len == 0;

    // FutureQueue eviction: (a) earlier ordinary evicts latest ordinary + increments midi_drops;
    // (b) priority eviction increments midi_drops.
    dsp_host_init_state(h, NULL, 48000, 128);
    for (int i = 0; i < FUTURE_CAP; ++i) {
        uint64_t ts = t0 + (uint64_t)(10 + i) * blk_ticks;
        ok = ok && dsp_host_push(h, &h->midi_ring, ts, mk_ev(0, EV_CC, 74, (uint8_t)(i & 127), 0));
    }
    ok = ok && dsp_collect_events(h, out, t0, true, 128) == 0 && h->future.len == FUTURE_CAP;
    uint64_t d0 = atomic_load(&h->midi_drops);
    uint64_t early_ts = t0 + 5 * blk_ticks;
    uint64_t latest_ts = t0 + (uint64_t)(10 + FUTURE_CAP - 1) * blk_ticks;
    ok = ok && dsp_host_push(h, &h->midi_ring, early_ts, mk_ev(0, EV_CC, 74, 42, 0));
    (void)dsp_collect_events(h, out, t0, true, 128);
    ok = ok && atomic_load(&h->midi_drops) == d0 + 1 &&
         h->future.items[0].host_ts == early_ts &&
         h->future.items[h->future.len - 1].host_ts < latest_ts;
    uint64_t d1 = atomic_load(&h->midi_drops);
    uint64_t prio_ts = t0 + 400 * blk_ticks;
    ok = ok && dsp_host_push(h, &h->midi_ring, prio_ts, mk_ev(0, EV_NOTE_OFF, 60, 64, 0));
    (void)dsp_collect_events(h, out, t0, true, 128);
    ok = ok && atomic_load(&h->midi_drops) == d1 + 1 &&
         h->future.items[h->future.len - 1].ev.kind == EV_NOTE_OFF;

    free(h);
    return ok;
}

static bool test_io_timestamp_handoff(void) {
    DspHost *h = dsp_host_alloc();
    if (!h) return false;
    dsp_host_init_state(h, NULL, 48000, 128);
    if (!audio_ring_init(&h->audio, 4096)) { free(h); return false; }
    float z[256] = {0}, l[128], r[128];
    uint8_t abl_mem[sizeof(AudioBufferList) + sizeof(AudioBuffer)];
    AudioBufferList *abl = (AudioBufferList *)abl_mem;
    abl->mNumberBuffers = 2;
    abl->mBuffers[0] = (AudioBuffer){ 1, 128 * sizeof(float), l };
    abl->mBuffers[1] = (AudioBuffer){ 1, 128 * sizeof(float), r };

    uint64_t t0 = mach_absolute_time();
    uint64_t blk = frames_to_ticks(128, 48000);
    AudioTimeStamp ts = { .mHostTime = t0, .mFlags = kAudioTimeStampHostTimeValid };

    // Case 1: 128 queued -> pop 128 -> 0 remaining -> next block starts at t0 + 128 frames.
    bool ok = audio_ring_push(&h->audio, z, z, 128);
    (void)io_render_cb(h, NULL, &ts, 0, 128, abl);
    uint64_t bts1 = dsp_next_block_ts(h, t0);
    ok = ok && bts1 == t0 + blk;
    // Event scheduled at t0 + 128 + 20 frames must land in THIS next block at offset ~20.
    ok = ok && dsp_host_push(h, &h->midi_ring, t0 + frames_to_ticks(148, 48000),
                             mk_ev(0, EV_NOTE_ON, 60, 100, 0));
    sounds_live_Event out[MAX_BLOCK_EVENTS];
    size_t n1 = dsp_collect_events(h, out, bts1, true, 128);
    ok = ok && n1 == 1 && out[0].kind == EV_NOTE_ON && out[0].offset >= 19 && out[0].offset <= 21;

    // Case 2: 256 queued -> pop 128 -> 128 remaining -> next block starts at t0 + 256 frames.
    ok = ok && audio_ring_push(&h->audio, z, z, 256);
    (void)io_render_cb(h, NULL, &ts, 0, 128, abl);
    uint64_t bts2 = dsp_next_block_ts(h, t0);
    ok = ok && bts2 == t0 + blk + blk;

    audio_ring_free_mem(&h->audio);
    free(h);
    return ok;
}

static bool wait_u64_ge(atomic_uint_fast64_t *v, uint64_t target, int max_ms) {
    for (int i = 0; i < max_ms * 10; ++i) {
        if (atomic_load_explicit(v, memory_order_acquire) >= target) return true;
        usleep(100);
    }
    return atomic_load_explicit(v, memory_order_acquire) >= target;
}

static float pump_io_blocks(DspHost *h, int count, uint64_t base_ts) {
    float l[128], r[128], pk = 0.0f;
    uint8_t abl_mem[sizeof(AudioBufferList) + sizeof(AudioBuffer)];
    AudioBufferList *abl = (AudioBufferList *)abl_mem;
    abl->mNumberBuffers = 2;
    abl->mBuffers[0] = (AudioBuffer){ 1, 128 * sizeof(float), l };
    abl->mBuffers[1] = (AudioBuffer){ 1, 128 * sizeof(float), r };
    uint64_t blk = frames_to_ticks(128, 48000);
    for (int b = 0; b < count; ++b) {
        uint64_t before = atomic_load_explicit(&h->blocks_rendered, memory_order_acquire);
        AudioTimeStamp ts = {
            .mHostTime = base_ts ? (base_ts + (uint64_t)b * blk) : mach_absolute_time(),
            .mFlags = kAudioTimeStampHostTimeValid,
        };
        (void)io_render_cb(h, NULL, &ts, 0, 128, abl);
        for (int i = 0; i < 128; ++i) {
            float a = fabsf(l[i]), br = fabsf(r[i]);
            if (a > pk) pk = a;
            if (br > pk) pk = br;
        }
        (void)wait_u64_ge(&h->blocks_rendered, before + 1, 50);
    }
    return pk;
}

static double pump_io_rms(DspHost *h, int count) {
    float l[128], r[128];
    uint8_t abl_mem[sizeof(AudioBufferList) + sizeof(AudioBuffer)];
    AudioBufferList *abl = (AudioBufferList *)abl_mem;
    abl->mNumberBuffers = 2;
    abl->mBuffers[0] = (AudioBuffer){ 1, 128 * sizeof(float), l };
    abl->mBuffers[1] = (AudioBuffer){ 1, 128 * sizeof(float), r };
    double sq = 0.0;
    uint64_t cnt = 0;
    for (int b = 0; b < count; ++b) {
        uint64_t before = atomic_load_explicit(&h->blocks_rendered, memory_order_acquire);
        AudioTimeStamp ts = { .mHostTime = mach_absolute_time(), .mFlags = kAudioTimeStampHostTimeValid };
        (void)io_render_cb(h, NULL, &ts, 0, 128, abl);
        for (int i = 0; i < 128; ++i) {
            sq += (double)l[i] * l[i] + (double)r[i] * r[i];
            cnt += 2;
        }
        (void)wait_u64_ge(&h->blocks_rendered, before + 1, 50);
    }
    return cnt ? sqrt(sq / (double)cnt) : 0.0;
}

static bool test_pc_coordination(float *pk_old_out, float *pk_new_out, float *pk_tail_out,
                                 float *pk_panic_out, uint64_t *dsp_malloc_out) {
    // (a) Unit checks: same-model no-op, PcHoldQueue ANO pedal pruning, prog_fail, and 0.5 s deadline.
    DspHost *uh = dsp_host_alloc();
    if (!uh) return false;
    Config ucfg; char *uav[] = { "bp", "--piano", "rhodes_mk1", "--room", "dry" };
    (void)parse_args(5, uav, &ucfg, NULL);
    dsp_host_init_state(uh, &ucfg, 48000, 128);
    sounds_live_Event out[MAX_BLOCK_EVENTS];
    bool ok = dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_HOST_PROG_CHANGE, (uint8_t)ucfg.model, 0, 0)) &&
              dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 100, 0));
    uint32_t rm = 0; uint64_t rseq = 0;
    size_t nn = dsp_collect_events(uh, out, 0, false, 128);
    ok = ok && nn == 1 && out[0].kind == EV_NOTE_ON && !uh->pc_waiting && !dsp_host_take_prog(uh, &rm, &rseq);

    // PC to different model + NoteOff for old held key 60 (passes through) + pedals/CC7/NoteOn (held).
    ok = ok && dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_HOST_PROG_CHANGE, 5, 0, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_NOTE_OFF, 60, 64, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_CC, 64, 127, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_CC, 66, 127, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_CC, 67, 127, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_CC, 7, 80, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 64, 100, 0));
    nn = dsp_collect_events(uh, out, 0, false, 128);
    ok = ok && nn == 1 && out[0].kind == EV_NOTE_OFF && out[0].data1 == 60 &&
         uh->pc_waiting && uh->pc_hold.len == 5 &&
         dsp_host_take_prog(uh, &rm, &rseq) && rm == 5u && rseq > 0;
    // Drop recovery while pc_waiting discards held NoteOn + CC64/66/67, keeps CC7.
    dsp_host_record_drop(uh);
    nn = dsp_collect_events(uh, out, 0, false, 128);
    ok = ok && nn == 1 && out[0].kind == EV_ALL_NOTES_OFF && uh->pc_hold.len == 1 &&
         uh->pc_hold.items[0].ev.kind == EV_CC && uh->pc_hold.items[0].ev.data1 == 7;
    // Build failure unblocks and drains remaining CC7.
    dsp_host_prog_fail(uh, rseq);
    nn = dsp_collect_events(uh, out, 0, false, 128);
    ok = ok && nn == 1 && out[0].kind == EV_CC && out[0].data1 == 7 && out[0].data2 == 80 &&
         !uh->pc_waiting && uh->pc_hold.len == 0;

    // 0.5 s deadline unblocks a stalled build without dropping held NoteOn.
    ok = ok && dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_HOST_PROG_CHANGE, 2, 0, 0)) &&
         dsp_host_push(uh, &uh->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 62, 100, 0));
    bool saw_deadline_drain = false;
    for (int b = 0; b < 200; ++b) {
        size_t nd = dsp_collect_events(uh, out, 0, false, 128);
        if (nd == 1 && out[0].kind == EV_NOTE_ON && out[0].data1 == 62) {
            saw_deadline_drain = (b >= 180); // 24000 / 128 = 187.5 blocks
            break;
        }
    }
    ok = ok && saw_deadline_drain && !uh->pc_waiting && uh->pc_hold.len == 0;
    free(uh);
    if (!ok) return false;

    // (b) Live owned DspHost: PC + NoteOn at same offset in same block -> old stays silent,
    //     new engine receives NoteOn and sounds, NoteOff releases it.
    Config cfg; char *av[] = { "bp", "--piano", "rhodes_mk1", "--room", "dry" };
    (void)parse_args(5, av, &cfg, NULL);
    DspHost *host = dsp_host_alloc();
    uint64_t h0 = make_configured_engine(&cfg, 48000, 128, 10);
    uint64_t created = h0 ? 1 : 0;
    if (!host || !h0 || !dsp_host_start(host, &cfg, h0, 48000, 128)) {
        if (h0) (void)bs_piano_destroy(h0);
        free(host);
        return false;
    }
    // Same host_ts = 0 => exact same offset 0 in the same block.
    ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_HOST_PROG_CHANGE, 5, 0, 0)) &&
         dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 110, 0));
    float pk_old = pump_io_blocks(host, 6, 0);
    ok = ok && dsp_host_take_prog(host, &rm, &rseq) && rm == 5u && rseq > 0;
    cfg.model = 5;
    uint64_t h1 = make_configured_engine(&cfg, 48000, 128, 11);
    if (h1) ++created;
    ok = ok && h1 != 0;
    if (h1) dsp_host_swap_prog(host, h1, 5, rseq);
    ok = ok && wait_u64_ge(&host->swaps_acked, 1, 200);
    float pk_new = pump_io_blocks(host, 16, 0);
    ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_OFF, 60, 64, 0));
    (void)pump_io_blocks(host, 160, 0);
    float pk_tail = pump_io_blocks(host, 16, 0);

    // (c) Panic while pc_waiting clears PcHoldQueue so the held NoteOn never fires on the new engine.
    dsp_host_panic(host);
    (void)pump_io_blocks(host, 4, 0);
    ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_HOST_PROG_CHANGE, 4, 0, 0)) &&
         dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 64, 110, 0));
    (void)pump_io_blocks(host, 3, 0);
    uint32_t rm2 = 0; uint64_t rseq2 = 0;
    ok = ok && dsp_host_take_prog(host, &rm2, &rseq2) && rm2 == 4u && rseq2 > rseq;
    dsp_host_panic(host);
    (void)pump_io_blocks(host, 3, 0);
    cfg.model = 4;
    uint64_t h2 = make_configured_engine(&cfg, 48000, 128, 12);
    if (h2) ++created;
    ok = ok && h2 != 0;
    if (h2) dsp_host_swap_prog(host, h2, 4, rseq2);
    ok = ok && wait_u64_ge(&host->swaps_acked, 2, 200);
    float pk_panic = pump_io_blocks(host, 10, 0);

    uint64_t errs = atomic_load(&host->errors);
    dsp_host_stop(host);
    *pk_old_out = pk_old;
    *pk_new_out = pk_new;
    *pk_tail_out = pk_tail;
    *pk_panic_out = pk_panic;
    *dsp_malloc_out = host->warm_malloc_calls;
    ok = ok && pk_old == 0.0f && pk_new > 0.01f && pk_tail < pk_new * 0.25f &&
         pk_panic == 0.0f && host->pc_hold.len == 0 && errs == 0 &&
         host->warm_malloc_calls == 0 && host->warm_heap_delta == 0 && host->warm_copy_delta == 0 &&
         host->destroyed_count == created && host->destroy_errors == 0 && host->unreleased_count == 0;
    free(host);
    return ok;
}

static bool test_drop_recovery_pedal(double *tail_out, double *down_out, uint64_t *dsp_malloc_out) {
    bool up_ok = false, down_ok = false;
    double up_rms = selftest_pedal_rms(0, &up_ok);
    double down_rms = selftest_pedal_rms(127, &down_ok);
    *down_out = down_rms;
    if (!up_ok || !down_ok) return false;

    Config cfg; char *av[] = { "bp", "--room", "dry" };
    (void)parse_args(3, av, &cfg, NULL);
    cfg.model = 0; cfg.preset = 0; cfg.room = 0; cfg.room_mix = 0.0f;
    DspHost *host = dsp_host_alloc();
    uint64_t h0 = bs_piano_create(0, 48000, 128, 0, 0, 0.0f, 99);
    if (!host || !h0 || !dsp_host_start(host, &cfg, h0, 48000, 128)) {
        if (h0) (void)bs_piano_destroy(h0);
        free(host);
        return false;
    }
    // Queue CC64=127, then record a drop (simulating a dropped CC64=0), then strike & release C4.
    bool ok = dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_CC, 64, 127, 0));
    dsp_host_record_drop(host);
    ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 100, 0));
    float pk = pump_io_blocks(host, 40, 0);
    ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_OFF, 60, 64, 0));
    (void)pump_io_blocks(host, 96, 0);
    double tail_rms = pump_io_rms(host, 24);
    uint64_t errs = atomic_load(&host->errors);
    dsp_host_stop(host);
    *tail_out = tail_rms;
    *dsp_malloc_out = host->warm_malloc_calls;
    ok = ok && pk > 0.01f && tail_rms < down_rms * 0.4 && tail_rms < up_rms * 2.0 + 1e-4 &&
         host->applied.cc64 == 0.0f && host->applied.cc67 == 0.0f && errs == 0 &&
         host->warm_malloc_calls == 0 && host->warm_heap_delta == 0 && host->warm_copy_delta == 0 &&
         host->destroyed_count == 1 && host->destroy_errors == 0 && host->unreleased_count == 0;
    free(host);
    return ok;
}

int cmd_selftest(void) {
    init_timebase();
    int fails = 0;
    printf("blood-piano --selftest (silent, owned DSP + simulated IO thread)\n");
    fflush(stdout);
    bool hooked = bs_malloc_hook_begin();
    printf("  abi: models=%u knobs=%u sizeof(Event)=%zu align=%zu\n",
           bs_piano_model_count(), bs_piano_knob_count(),
           sizeof(sounds_live_Event), _Alignof(sounds_live_Event));

    // 0. ABI contract + strict CLI parser + malloc_logger sanity check.
    {
        bool aok = test_abi_contract();
        printf("  [%s] ABI contract (counts, presets, room bounds, status codes, Event layout)\n",
               aok ? "PASS" : "FAIL");
        if (!aok) ++fails;

        bool cok = test_cli_parser();
        printf("  [%s] strict CLI parser (18 invalid + negative --gain valid)\n", cok ? "PASS" : "FAIL");
        if (!cok) ++fails;

        alloc_watch_begin(1);
        void *volatile p = malloc(64);
        free(p);
        uint64_t seen = alloc_watch_end(1);
        bool hok = hooked && bs_malloc_hook_is_ours() && seen >= 2;
        printf("  [%s] malloc_logger transient hook active (owned=%d malloc+free calls=%llu)\n",
               hok ? "PASS" : "FAIL", hooked ? 1 : 0, (unsigned long long)seen);
        if (!hok) ++fails;
    }

    // 1. All 7 pianos on a pre-registered pthread.
    sounds_live_Event note_on = mk_ev(0, EV_NOTE_ON, 60, 96, 0.0f);
    for (uint32_t m = 0; m < MODEL_COUNT; ++m) {
        uint64_t h = bs_piano_create(m, 48000, 128, 1, 1, -1.0f, 42);
        RtJob j = { .handle = h, .frames = 128, .blocks = 32,
                    .first_evs = &note_on, .first_nev = 1, .mid_block = -1, .measure_from = 8 };
        bool ok = run_rt_job(&j) && j.max_peak > 0.01f && j.max_peak <= 0.945f &&
                  j.heap_delta == 0 && j.copy_delta == 0 && j.malloc_calls == 0 &&
                  j.rt_malloc_blocks == 0 && j.rt_malloc_bytes == 0;
        ok = bs_destroy_checked(h) && ok;
        printf("  [%s] model=%-15s peak=%.4f heap_d=%llu copy_d=%llu malloc_calls=%llu net=%ldB\n",
               ok ? "PASS" : "FAIL", k_models[m], j.max_peak,
               (unsigned long long)j.heap_delta, (unsigned long long)j.copy_delta,
               (unsigned long long)j.malloc_calls, j.rt_malloc_bytes);
        if (!ok) ++fails;
    }

    // 2. Sample rates 44.1 / 48 / 96 kHz.
    const uint32_t rates[3] = { 44100, 48000, 96000 };
    for (int i = 0; i < 3; ++i) {
        uint64_t h = bs_piano_create(0, rates[i], 128, 1, 0, 0.0f, 7);
        RtJob j = { .handle = h, .frames = 128, .blocks = 32,
                    .first_evs = &note_on, .first_nev = 1, .mid_block = -1, .measure_from = 8 };
        bool ok = run_rt_job(&j) && j.max_peak > 0.01f && j.heap_delta == 0 &&
                  j.copy_delta == 0 && j.malloc_calls == 0 && j.rt_malloc_blocks == 0;
        ok = bs_destroy_checked(h) && ok;
        printf("  [%s] rate=%u Hz peak=%.4f heap_d=%llu copy_d=%llu malloc_calls=%llu\n",
               ok ? "PASS" : "FAIL", rates[i], j.max_peak,
               (unsigned long long)j.heap_delta, (unsigned long long)j.copy_delta,
               (unsigned long long)j.malloc_calls);
        if (!ok) ++fails;
    }

    // 3. Measured IR + full event burst + panic.
    {
        uint64_t h = bs_piano_create(0, 48000, 128, 1, 2, 0.2f, 11);
        sounds_live_Event burst[9] = {
            mk_ev(0, EV_CC, 64, 64, 0), mk_ev(4, EV_CC, 67, 90, 0),
            mk_ev(8, EV_NOTE_ON, 64, 105, 0), mk_ev(12, EV_CC, 66, 127, 0),
            mk_ev(20, EV_NOTE_OFF, 64, 50, 0), mk_ev(24, EV_SET_KNOB, 2, 0, 0.7f),
            mk_ev(28, EV_CC, 7, 100, 0), mk_ev(32, EV_CC, 66, 0, 0),
            mk_ev(64, EV_ALL_SOUND_OFF, 0, 0, 0),
        };
        RtJob j = { .handle = h, .frames = 128, .blocks = 40,
                    .first_evs = &note_on, .first_nev = 1,
                    .mid_evs = burst, .mid_nev = 9, .mid_block = 12, .measure_from = 8 };
        bool ok = run_rt_job(&j) && j.heap_delta == 0 && j.copy_delta == 0 &&
                  j.malloc_calls == 0 && j.rt_malloc_blocks == 0 && j.tail_rms < 1e-6;
        ok = bs_destroy_checked(h) && ok;
        printf("  [%s] ir+burst+panic tail_rms=%.2e heap_d=%llu copy_d=%llu malloc_calls=%llu\n",
               ok ? "PASS" : "FAIL", j.tail_rms, (unsigned long long)j.heap_delta,
               (unsigned long long)j.copy_delta, (unsigned long long)j.malloc_calls);
        if (!ok) ++fails;
    }

    // 4. CC64 half-pedal, CC66 sostenuto, CC67 una corda, 80-voice steal.
    {
        bool o0 = false, o1 = false, o2 = false;
        double up = selftest_pedal_rms(0, &o0), half = selftest_pedal_rms(55, &o1), down = selftest_pedal_rms(127, &o2);
        bool ok = o0 && o1 && o2 && half > up * 1.15 && down > half * 1.15;
        printf("  [%s] cc64 half-pedal up=%.5f half=%.5f down=%.5f\n", ok ? "PASS" : "FAIL", up, half, down);
        if (!ok) ++fails;

        uint64_t h = bs_piano_create(0, 48000, 64, 1, 1, -1.0f, 77);
        sounds_live_Event burst[81];
        burst[0] = mk_ev(0, EV_CC, 64, 127, 0);
        for (int i = 0; i < 80; ++i) burst[i + 1] = mk_ev((uint32_t)(i % 64), EV_NOTE_ON, (uint8_t)(24 + (i % 72)), 127, 0);
        RtJob j = { .handle = h, .frames = 64, .blocks = 32, .first_evs = &note_on, .first_nev = 1,
                    .mid_evs = burst, .mid_nev = 81, .mid_block = 4, .measure_from = 2 };
        bool sok = run_rt_job(&j) && j.max_peak <= 0.945f && j.heap_delta == 0 && j.copy_delta == 0 && j.malloc_calls == 0;
        sok = bs_destroy_checked(h) && sok;
        printf("  [%s] 80-voice steal peak=%.4f malloc_calls=%llu\n", sok ? "PASS" : "FAIL", j.max_peak, (unsigned long long)j.malloc_calls);
        if (!sok) ++fails;
    }

    // 5. Future timestamps, PC timing, fair drain, panic/ANO cutoffs, eviction, and IO->DSP ts.
    {
        bool ok = test_future_and_fairness();
        printf("  [%s] future ts + PC timing + fair drain + panic/ANO cutoffs + eviction drops\n", ok ? "PASS" : "FAIL");
        if (!ok) ++fails;

        bool tok = test_io_timestamp_handoff();
        printf("  [%s] io_render_cb -> dsp_next_block_ts end-of-slice + remaining frames\n", tok ? "PASS" : "FAIL");
        if (!tok) ++fails;
    }

    // 6. Owned DspHost + simulated CoreAudio IO callback (0 malloc/free from callback #1!).
    {
        Config cfg; char *av[] = { "bp" }; (void)parse_args(1, av, &cfg, NULL);
        DspHost *host = dsp_host_alloc();
        uint64_t h0 = bs_piano_create(0, 48000, 128, 1, 1, -1.0f, 1);
        bool started = host && (((uintptr_t)host & 63u) == 0u) && h0 && dsp_host_start(host, &cfg, h0, 48000, 128);
        IoSimJob ij = { .host = host };
        bool ok = started;
        if (started) {
            ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 105, 0));
            pthread_t th;
            ok = ok && pthread_create(&th, NULL, io_sim_thread, &ij) == 0 && pthread_join(th, NULL) == 0;
            bool pol = atomic_load(&host->policy_ok);
            dsp_host_stop(host);
            ok = ok && pol && ij.io_malloc_calls == 0 && ij.bad_samples == 0 && ij.max_peak > 0.01f &&
                 ij.cb1_no_underrun && ij.invalid_layout_ok && ij.oversize_ok &&
                 host->warm_malloc_calls == 0 && host->warm_heap_delta == 0 && host->warm_copy_delta == 0 &&
                 host->destroyed_count == 1 && host->destroy_errors == 0 &&
                 host->unreleased_count == 0 && atomic_load(&host->errors) == 0;
            printf("  [%s] owned DSP + IO cb#1..48 io_malloc=%llu dsp_malloc=%llu heap_d=%llu copy_d=%llu pk=%.4f pol=%d cb1_ok=%d\n",
                   ok ? "PASS" : "FAIL", (unsigned long long)ij.io_malloc_calls,
                   (unsigned long long)host->warm_malloc_calls, (unsigned long long)host->warm_heap_delta,
                   (unsigned long long)host->warm_copy_delta, ij.max_peak, (int)pol, (int)ij.cb1_no_underrun);
        } else {
            if (h0) (void)bs_piano_destroy(h0);
            printf("  [FAIL] owned DSP start failed\n");
        }
        free(host);
        if (!ok) ++fails;
    }

    // 7. DSP-side applied-controller swap priming (CC7=0 after construction + future CC7=127)
    //    + permanent fault latch + 65-swap retired_ring saturation (> RETIRED_CAP=64) without reaping.
    {
        Config cfg; char *av[] = { "bp", "--piano", "rhodes_mk1", "--room", "dry" };
        (void)parse_args(5, av, &cfg, NULL);
        DspHost *host = dsp_host_alloc();
        uint64_t h0 = make_configured_engine(&cfg, 48000, 128, 1);
        uint64_t created = h0 ? 1 : 0;
        bool ok = host && h0 && dsp_host_start(host, &cfg, h0, 48000, 128);
        bool mute_after_build_ok = false, future_unmute_ok = false, sat_ok = false, latch_ok = false;
        uint64_t acked = 0;
        if (ok) {
            // (a) Construct replacement BEFORE CC7=0 is applied on the DSP thread.
            cfg.model = 5;
            uint64_t h_pre = make_configured_engine(&cfg, 48000, 128, 2);
            if (h_pre) ++created;
            ok = ok && h_pre != 0 && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_CC, 7, 0, 0));
            (void)pump_io_blocks(host, 3, 0); // DSP applies CC7=0 to old handle (still silent)
            dsp_host_swap(host, h_pre);
            ok = ok && wait_u64_ge(&host->swaps_acked, 1, 100);
            ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 60, 110, 0));
            float pk_muted = pump_io_blocks(host, 4, 0);
            mute_after_build_ok = (pk_muted == 0.0f);

            // (b) Push a future CC7=127 (+1 s ahead) while muted, then swap: must NOT unmute early!
            uint64_t fut_ts = mach_absolute_time() + ns_to_ticks(1000000000ULL);
            ok = ok && dsp_host_push(host, &host->midi_ring, fut_ts, mk_ev(0, EV_CC, 7, 127, 0));
            (void)pump_io_blocks(host, 2, 0); // moves CC7=127 into FutureQueue (not yet applied)
            cfg.model = 4;
            uint64_t h_fut = make_configured_engine(&cfg, 48000, 128, 3);
            if (h_fut) ++created;
            dsp_host_swap(host, h_fut);
            ok = ok && wait_u64_ge(&host->swaps_acked, 2, 100);
            ok = ok && dsp_host_push(host, &host->midi_ring, 0, mk_ev(0, EV_NOTE_ON, 64, 110, 0));
            float pk_still_muted = pump_io_blocks(host, 4, 0);
            future_unmute_ok = (pk_still_muted == 0.0f);
            dsp_host_reap(host);

            // (c) Saturate the 64-slot retired_ring WITHOUT reaping, verify backpressure on #65,
            //     then reap and verify #65 is acknowledged cleanly.
            uint64_t base_ack = atomic_load(&host->swaps_acked);
            bool fill_ok = true;
            for (uint64_t s = 1; s <= RETIRED_CAP; ++s) {
                cfg.model = (s & 1u) ? 5u : 4u;
                uint64_t nh = make_configured_engine(&cfg, 48000, 128, 100 + s);
                if (!nh) { fill_ok = false; break; }
                ++created;
                atomic_store_explicit(&host->pending_handle, nh, memory_order_release);
                (void)semaphore_signal(host->wake_sem);
                if (!wait_u64_ge(&host->swaps_acked, base_ack + s, 200)) { fill_ok = false; break; }
            }
            uint64_t h65 = make_configured_engine(&cfg, 48000, 128, 900);
            if (h65) ++created;
            atomic_store_explicit(&host->pending_handle, h65, memory_order_release);
            (void)semaphore_signal(host->wake_sem);
            usleep(2000);
            bool held_back = (atomic_load(&host->swaps_acked) == base_ack + RETIRED_CAP) &&
                             (atomic_load(&host->pending_handle) == h65);
            dsp_host_reap(host);
            (void)semaphore_signal(host->wake_sem);
            bool drained = wait_u64_ge(&host->swaps_acked, base_ack + RETIRED_CAP + 1, 200);
            sat_ok = fill_ok && h65 != 0 && held_back && drained;

            // (d) Permanent fault latch: a pending swap must NOT clear fault_code.
            uint64_t pre_fault_ack = atomic_load(&host->swaps_acked);
            atomic_store_explicit(&host->fault_code, BS_STATUS_FAULT, memory_order_release);
            uint64_t hf = make_configured_engine(&cfg, 48000, 128, 999);
            if (hf) ++created;
            dsp_host_swap(host, hf);
            (void)pump_io_blocks(host, 2, 0);
            latch_ok = (atomic_load(&host->fault_code) == BS_STATUS_FAULT) &&
                       (atomic_load(&host->swaps_acked) == pre_fault_ack);

            acked = atomic_load(&host->swaps_acked);
            uint64_t errs = atomic_load(&host->errors);
            dsp_host_stop(host);
            ok = ok && mute_after_build_ok && future_unmute_ok && sat_ok && latch_ok &&
                 acked == (2 + RETIRED_CAP + 1) && errs == 0 &&
                 host->destroy_errors == 0 && host->unreleased_count == 0 && host->retry_len == 0 &&
                 host->destroyed_count == created && host->warm_heap_delta == 0 &&
                 host->warm_copy_delta == 0 && host->warm_malloc_calls == 0;
            printf("  [%s] swaps+prime+sat+latch created=%llu destroyed=%llu acked=%llu dsp_malloc=%llu mute=%d fut=%d sat=%d latch=%d\n",
                   ok ? "PASS" : "FAIL", (unsigned long long)created,
                   (unsigned long long)host->destroyed_count, (unsigned long long)acked,
                   (unsigned long long)host->warm_malloc_calls,
                   (int)mute_after_build_ok, (int)future_unmute_ok, (int)sat_ok, (int)latch_ok);
        } else {
            if (h0) (void)bs_piano_destroy(h0);
            printf("  [FAIL] swap host start failed\n");
        }
        free(host);
        if (!ok) ++fails;
    }

    // 8. Program Change coordination (same-block NoteOn hold, panic clear, fail/deadline)
    //    and drop-recovery pedal discard (no stuck sustain after dropped CC64=0).
    {
        float pk_old = -1.0f, pk_new = -1.0f, pk_tail = -1.0f, pk_panic = -1.0f;
        uint64_t dm = 0;
        bool pok = test_pc_coordination(&pk_old, &pk_new, &pk_tail, &pk_panic, &dm);
        printf("  [%s] PC+NoteOn coordination pk_old=%.4f pk_new=%.4f pk_tail=%.4f pk_panic=%.4f dsp_malloc=%llu\n",
               pok ? "PASS" : "FAIL", pk_old, pk_new, pk_tail, pk_panic, (unsigned long long)dm);
        if (!pok) ++fails;

        double tail_rms = -1.0, down_rms = -1.0;
        uint64_t pdm = 0;
        bool dok = test_drop_recovery_pedal(&tail_rms, &down_rms, &pdm);
        printf("  [%s] drop-recovery discards stale CC64 tail=%.5f down=%.5f dsp_malloc=%llu\n",
               dok ? "PASS" : "FAIL", tail_rms, down_rms, (unsigned long long)pdm);
        if (!dok) ++fails;
    }

    bs_malloc_hook_end(hooked);
    if (hooked && bs_malloc_hook_is_ours()) {
        printf("  [FAIL] malloc_logger hook was not released on exit\n");
        ++fails;
    }
    printf("selftest: %s (%d failure%s)\n", fails == 0 ? "ALL PASS" : "FAILED", fails, fails == 1 ? "" : "s");
    return fails == 0 ? 0 : 1;
}
