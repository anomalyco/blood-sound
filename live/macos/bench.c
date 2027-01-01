// bench.c: silent --bench and --render-wav modes for blood-piano.
// Never calls AudioOutputUnitStart or opens any CoreAudio output device.

#include "host_common.h"

#include <errno.h>
#include <math.h>
#include <time.h>

// ---------- Silent --bench ----------

static int cmp_double(const void *a, const void *b) {
    double da = *(const double *)a, db = *(const double *)b;
    return (da < db) ? -1 : (da > db) ? 1 : 0;
}

typedef struct {
    uint64_t handle;
    uint32_t sr, buf;
    int load, iters;
    double p50, p95, p99, mx, wall_max;
    int overruns, wall_over;
    bool ok, policy_ok;
} BenchCase;

static void *bench_case_thread(void *arg) {
    BenchCase *bc = (BenchCase *)arg;
    uint64_t period_ns = ((uint64_t)bc->buf * 1000000000ULL) / (uint64_t)bc->sr;
    uint64_t period_ticks = ns_to_ticks(period_ns);
    bc->policy_ok = set_rt_thread_policy(bc->sr, bc->buf);
    if (bs_rt_thread_enter() != 0) { bc->ok = false; return NULL; }

    float l[512], r[512], pk = 0.0f;
    double cpu_t[256];
    sounds_live_Event burst[256];
    if (bc->load == 3 || bc->load == 4) {
        uint8_t cc = (bc->load == 3) ? 120u : 123u;
        for (int i = 0; i < 256; ++i) burst[i] = mk_ev((uint32_t)(i % (int)bc->buf), EV_CC, cc, 0, 0);
    } else if (bc->load == 5) {
        for (int i = 0; i < 128; ++i) {
            uint32_t off = (uint32_t)(i % (int)bc->buf);
            burst[i * 2] = mk_ev(off, EV_NOTE_ON, (uint8_t)(36 + (i % 48)), 100, 0);
            burst[i * 2 + 1] = mk_ev(off, EV_CC, 123u, 0, 0);
        }
    }
    double budget_us = (double)period_ns * 0.001;
    int steal_every = (int)((0.016 * (double)bc->sr) / (double)bc->buf);
    if (steal_every < 1) steal_every = 1;
    int steal_idx = 0;
    uint64_t next_tick = mach_absolute_time();
    bc->ok = true;

    for (int i = 0; i < 8; ++i) {
        if (bs_piano_process(bc->handle, NULL, 0, l, bc->buf, r, bc->buf, &pk) != BS_STATUS_OK ||
            bs_rt_last_trap_code() != 0) { bc->ok = false; bs_rt_thread_leave(); return NULL; }
        next_tick += period_ticks;
        if (mach_absolute_time() < next_tick) mach_wait_until(next_tick);
        else next_tick = mach_absolute_time();
    }

    for (int i = 0; i < bc->iters; ++i) {
        sounds_live_Event sev;
        const sounds_live_Event *ep = NULL;
        size_t en = 0;
        if (bc->load == 2 && (i % steal_every) == 0) {
            sev = mk_ev(0, EV_NOTE_ON, (uint8_t)(24 + (steal_idx++ % 72)), 108, 0);
            ep = &sev; en = 1;
        } else if (bc->load == 3 || bc->load == 4 || bc->load == 5) {
            if ((i & 1) == 0) {
                sev = mk_ev(0, EV_NOTE_ON, 60, 100, 0);
                if (bs_piano_process(bc->handle, &sev, 1, l, bc->buf, r, bc->buf, &pk) != BS_STATUS_OK) {
                    bc->ok = false; break;
                }
            }
            ep = burst; en = 256;
        }
        uint64_t w0 = mach_absolute_time();
        uint64_t c0 = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
        int32_t rc = bs_piano_process(bc->handle, ep, en, l, bc->buf, r, bc->buf, &pk);
        uint64_t c1 = clock_gettime_nsec_np(CLOCK_THREAD_CPUTIME_ID);
        uint64_t w1 = mach_absolute_time();
        if (rc != BS_STATUS_OK || bs_rt_last_trap_code() != 0) { bc->ok = false; break; }
        double w_us = ticks_to_us(w1 - w0), c_us = (double)(c1 - c0) * 0.001;
        cpu_t[i] = c_us;
        if (c_us > budget_us) ++bc->overruns;
        if (w_us > bc->wall_max) bc->wall_max = w_us;
        if (w_us > budget_us) ++bc->wall_over;
        next_tick += period_ticks;
        if (w1 < next_tick) mach_wait_until(next_tick);
        else next_tick = w1;
    }
    if (bc->ok) {
        qsort(cpu_t, (size_t)bc->iters, sizeof(double), cmp_double);
        bc->p50 = cpu_t[bc->iters / 2];
        bc->p95 = cpu_t[(bc->iters * 95) / 100];
        bc->p99 = cpu_t[(bc->iters * 99) / 100];
        bc->mx = cpu_t[bc->iters - 1];
    }
    bs_rt_thread_leave();
    return NULL;
}

static bool bench_one(uint32_t model, uint32_t room, uint32_t sr, uint32_t buf, int load) {
    static const char *const k_loads[6] = { "8v_chord", "64v_sust", "64v_steal", "256x_cc120", "256x_cc123", "alt_cc123" };
    uint64_t h = bs_piano_create(model, sr, buf, 1, room, -1.0f, 1234);
    if (!h) return false;
    float l[512], r[512], pk = 0.0f;
    sounds_live_Event init_ev[65];
    size_t init_n = 0;
    if (load == 0) {
        static const uint8_t chord[8] = { 41, 48, 52, 55, 57, 62, 64, 69 };
        for (int i = 0; i < 8; ++i) init_ev[init_n++] = mk_ev(0, EV_NOTE_ON, chord[i], 96, 0);
    } else if (load == 1 || load == 2) {
        init_ev[init_n++] = mk_ev(0, EV_CC, 64, 127, 0);
        for (int i = 0; i < 64; ++i) init_ev[init_n++] = mk_ev(0, EV_NOTE_ON, (uint8_t)(28 + i), 100, 0);
    }
    bool ok = bs_piano_process(h, init_n ? init_ev : NULL, init_n, l, buf, r, buf, &pk) == BS_STATUS_OK;
    for (int i = 0; i < 8 && ok; ++i) ok = bs_piano_process(h, NULL, 0, l, buf, r, buf, &pk) == BS_STATUS_OK;

    BenchCase bc = { .handle = h, .sr = sr, .buf = buf, .load = load,
                     .iters = (buf <= 64) ? 120 : (buf <= 128) ? 96 : 64 };
    pthread_t th;
    if (ok && pthread_create(&th, NULL, bench_case_thread, &bc) == 0) {
        if (pthread_join(th, NULL) != 0) ok = false;
    } else {
        ok = false;
    }
    if (!bs_destroy_checked(h)) ok = false;
    if (!ok || !bc.ok) {
        fprintf(stderr, "bench FAIL: %s %s %u/%u %s\n", k_models[model], k_rooms[room], sr, buf, k_loads[load]);
        return false;
    }
    double budget_us = 1e6 * (double)buf / (double)sr;
    printf("%-15s %-12s %5u %3u %-10s %6.0f %6.0f %6.0f %6.0f %5.1f%% %5.1f%% %3d/%-3d %6.0f %3d %s\n",
           k_models[model], k_rooms[room], sr, buf, k_loads[load],
           budget_us, bc.p50, bc.p99, bc.mx,
           100.0 * bc.p50 / budget_us, 100.0 * bc.mx / budget_us,
           bc.overruns, bc.iters, bc.wall_max, bc.wall_over, bc.policy_ok ? "RT" : "NO-RT");
    fflush(stdout);
    return true;
}

int cmd_bench(void) {
    init_timebase();
    bool ok = true;
    printf("note: paced Mach RT thread; p50/p99/max/over = thread CPU (us), w_max/w_ov = wall (us).\n");
    printf("%-15s %-12s %5s %3s %-10s %6s %6s %6s %6s %6s %6s %-7s %6s %3s %s\n",
           "model", "room", "sr", "buf", "load", "dl_us", "p50", "p99", "max", "p50%", "max%", "over", "w_max", "w_ov", "pol");
    const uint32_t bufs[3] = { 64, 128, 256 };
    for (int bi = 0; bi < 3; ++bi) {
        ok = bench_one(0, 0, 48000, bufs[bi], 0) && ok;
        ok = bench_one(0, 0, 48000, bufs[bi], 2) && ok;
        ok = bench_one(0, 1, 48000, bufs[bi], 0) && ok;
        ok = bench_one(0, 1, 48000, bufs[bi], 2) && ok;
    }
    ok = bench_one(0, 2, 48000, 128, 0) && ok;
    ok = bench_one(0, 2, 48000, 128, 2) && ok;
    ok = bench_one(0, 3, 48000, 256, 2) && ok;
    ok = bench_one(0, 5, 48000, 256, 2) && ok;
    // Dense CC120 / CC123 burst checks (with measured IR convolver).
    ok = bench_one(0, 2, 48000, 128, 3) && ok;
    ok = bench_one(0, 2, 48000, 128, 4) && ok;
    ok = bench_one(0, 2, 48000, 128, 5) && ok;
    for (uint32_t m = 1; m < MODEL_COUNT; ++m) {
        ok = bench_one(m, 1, 48000, 128, 0) && ok;
        ok = bench_one(m, 1, 48000, 128, 2) && ok;
    }
    ok = bench_one(0, 1, 44100, 128, 2) && ok;
    ok = bench_one(0, 1, 96000, 128, 2) && ok;
    return ok ? 0 : 1;
}

// ---------- Silent --render-wav (24-bit stereo PCM) ----------

typedef struct { double t_s; sounds_live_Event ev; } DemoCue;
typedef struct {
    uint64_t handle; uint32_t sr, total_frames;
    float *pcm_l, *pcm_r;
    const DemoCue *cues; size_t ncues; bool ok;
} RenderJob;

static void *render_wav_thread(void *arg) {
    RenderJob *j = (RenderJob *)arg;
    if (bs_rt_thread_enter() != 0) { j->ok = false; return NULL; }
    size_t ci = 0;
    j->ok = true;
    for (uint32_t pos = 0; pos < j->total_frames; pos += 128u) {
        uint32_t take = (j->total_frames - pos < 128u) ? (j->total_frames - pos) : 128u;
        sounds_live_Event evs[64];
        size_t nev = 0;
        while (ci < j->ncues && nev < 64) {
            uint32_t f = (uint32_t)llround(j->cues[ci].t_s * (double)j->sr);
            if (f >= pos + take) break;
            sounds_live_Event e = j->cues[ci++].ev;
            e.offset = (f > pos) ? (f - pos) : 0;
            evs[nev++] = e;
        }
        float pk = 0.0f;
        if (bs_piano_process(j->handle, nev ? evs : NULL, nev,
                             j->pcm_l + pos, take, j->pcm_r + pos, take, &pk) != BS_STATUS_OK ||
            bs_rt_last_trap_code() != 0) { j->ok = false; break; }
    }
    bs_rt_thread_leave();
    return NULL;
}

static void put_u16_le(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void put_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

int cmd_render_wav(const Config *cfg) {
    const uint32_t sr = 48000, total = sr * 8;
    static const DemoCue cues[] = {
        { 0.05, {0, EV_CC, 64, 110, 0, 0} },
        { 0.08, {0, EV_NOTE_ON, 41, 78, 0, 0} }, { 0.13, {0, EV_NOTE_ON, 52, 72, 0, 0} },
        { 0.18, {0, EV_NOTE_ON, 57, 76, 0, 0} }, { 0.23, {0, EV_NOTE_ON, 62, 82, 0, 0} },
        { 0.30, {0, EV_NOTE_ON, 67, 88, 0, 0} }, { 0.95, {0, EV_NOTE_ON, 69, 80, 0, 0} },
        { 1.48, {0, EV_CC, 64, 0, 0, 0} },
        { 1.50, {0, EV_NOTE_OFF, 41, 50, 0, 0} }, { 1.50, {0, EV_NOTE_OFF, 52, 50, 0, 0} },
        { 1.50, {0, EV_NOTE_OFF, 57, 50, 0, 0} }, { 1.50, {0, EV_NOTE_OFF, 62, 50, 0, 0} },
        { 1.50, {0, EV_NOTE_OFF, 67, 50, 0, 0} }, { 1.50, {0, EV_NOTE_OFF, 69, 50, 0, 0} },
        { 1.55, {0, EV_CC, 64, 105, 0, 0} },
        { 1.58, {0, EV_NOTE_ON, 38, 76, 0, 0} }, { 1.63, {0, EV_NOTE_ON, 48, 70, 0, 0} },
        { 1.68, {0, EV_NOTE_ON, 53, 74, 0, 0} }, { 1.73, {0, EV_NOTE_ON, 55, 78, 0, 0} },
        { 1.80, {0, EV_NOTE_ON, 60, 84, 0, 0} }, { 2.35, {0, EV_NOTE_ON, 64, 78, 0, 0} },
        { 2.98, {0, EV_CC, 64, 0, 0, 0} }, { 3.00, {0, EV_ALL_NOTES_OFF, 0, 0, 0, 0} },
        { 3.05, {0, EV_CC, 64, 112, 0, 0} },
        { 3.08, {0, EV_NOTE_ON, 43, 80, 0, 0} }, { 3.13, {0, EV_NOTE_ON, 53, 74, 0, 0} },
        { 3.18, {0, EV_NOTE_ON, 58, 78, 0, 0} }, { 3.23, {0, EV_NOTE_ON, 62, 82, 0, 0} },
        { 3.29, {0, EV_NOTE_ON, 69, 90, 0, 0} },
        { 4.18, {0, EV_CC, 64, 48, 0, 0} },
        { 4.20, {0, EV_NOTE_ON, 36, 78, 0, 0} }, { 4.25, {0, EV_NOTE_ON, 46, 72, 0, 0} },
        { 4.30, {0, EV_NOTE_ON, 52, 76, 0, 0} }, { 4.35, {0, EV_NOTE_ON, 57, 82, 0, 0} },
        { 4.42, {0, EV_NOTE_ON, 62, 86, 0, 0} },
        { 5.15, {0, EV_CC, 64, 0, 0, 0} }, { 5.16, {0, EV_ALL_NOTES_OFF, 0, 0, 0, 0} },
        { 5.22, {0, EV_CC, 64, 120, 0, 0} },
        { 5.25, {0, EV_NOTE_ON, 41, 74, 0, 0} }, { 5.31, {0, EV_NOTE_ON, 48, 68, 0, 0} },
        { 5.37, {0, EV_NOTE_ON, 52, 72, 0, 0} }, { 5.43, {0, EV_NOTE_ON, 57, 76, 0, 0} },
        { 5.50, {0, EV_NOTE_ON, 64, 80, 0, 0} }, { 5.58, {0, EV_NOTE_ON, 67, 84, 0, 0} },
        { 7.35, {0, EV_CC, 64, 0, 0, 0} }, { 7.36, {0, EV_ALL_NOTES_OFF, 0, 0, 0, 0} },
    };

    uint64_t h = make_configured_engine(cfg, sr, 128, 2026);
    if (!h) { fprintf(stderr, "blood-piano: bs_piano_create failed\n"); return 1; }
    float *pl = (float *)calloc(total, sizeof(float));
    float *pr = (float *)calloc(total, sizeof(float));
    if (!pl || !pr) { free(pl); free(pr); (void)bs_piano_destroy(h); return 1; }

    RenderJob job = { h, sr, total, pl, pr, cues, sizeof(cues) / sizeof(cues[0]), false };
    pthread_t th;
    bool th_ok = pthread_create(&th, NULL, render_wav_thread, &job) == 0 && pthread_join(th, NULL) == 0;
    bool d_ok = bs_destroy_checked(h);
    if (!th_ok || !job.ok || !d_ok) {
        fprintf(stderr, "blood-piano: render failed\n");
        free(pl); free(pr); return 1;
    }

    const uint32_t fade = sr / 5;
    for (uint32_t i = 0; i < fade && i < total; ++i) {
        float g = (float)(0.5 + 0.5 * cos(M_PI * (double)i / (double)fade));
        pl[total - fade + i] *= g;
        pr[total - fade + i] *= g;
    }

    FILE *fp = fopen(cfg->render_wav, "wb");
    if (!fp) {
        fprintf(stderr, "blood-piano: cannot open %s: %s\n", cfg->render_wav, strerror(errno));
        free(pl); free(pr); return 1;
    }
    uint32_t data_bytes = total * 6u;
    uint8_t hdr[44];
    memcpy(hdr + 0, "RIFF", 4); put_u32_le(hdr + 4, 36u + data_bytes);
    memcpy(hdr + 8, "WAVE", 4); memcpy(hdr + 12, "fmt ", 4);
    put_u32_le(hdr + 16, 16u); put_u16_le(hdr + 20, 1u); put_u16_le(hdr + 22, 2u);
    put_u32_le(hdr + 24, sr); put_u32_le(hdr + 28, sr * 6u);
    put_u16_le(hdr + 32, 6u); put_u16_le(hdr + 34, 24u);
    memcpy(hdr + 36, "data", 4); put_u32_le(hdr + 40, data_bytes);
    bool wok = fwrite(hdr, 1, sizeof(hdr), fp) == sizeof(hdr);

    uint8_t row[6 * 256];
    for (uint32_t pos = 0; pos < total && wok; pos += 256) {
        uint32_t take = (total - pos < 256) ? (total - pos) : 256;
        for (uint32_t i = 0; i < take; ++i) {
            float s[2] = { pl[pos + i], pr[pos + i] };
            for (int c = 0; c < 2; ++c) {
                double v = isfinite(s[c]) ? (double)s[c] : 0.0;
                if (v > 1.0) v = 1.0;
                if (v < -1.0) v = -1.0;
                int32_t q = (int32_t)llround(v * 8388607.0);
                uint8_t *dst = row + i * 6 + c * 3;
                dst[0] = (uint8_t)(q & 0xFF);
                dst[1] = (uint8_t)((q >> 8) & 0xFF);
                dst[2] = (uint8_t)((q >> 16) & 0xFF);
            }
        }
        size_t nb = (size_t)take * 6u;
        if (fwrite(row, 1, nb, fp) != nb) wok = false;
    }
    if (fclose(fp) != 0) wok = false;
    free(pl); free(pr);
    if (!wok) { fprintf(stderr, "blood-piano: failed writing %s\n", cfg->render_wav); return 1; }
    printf("wrote %s (%u Hz, 24-bit stereo, %.1f s, %s / %s / %s)\n",
           cfg->render_wav, sr, (double)total / (double)sr,
           k_models[cfg->model], k_presets[cfg->preset], k_rooms[cfg->room]);
    return 0;
}
