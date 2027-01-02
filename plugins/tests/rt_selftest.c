/*
 * rt_selftest.c: silent offline CLAP host & real-time safety test for BloodSound.clap.
 *
 * Usage:
 *   rt_selftest <path/to/BloodSound.clap> [--bench] [--require-alloc-watch]
 *
 * Checks:
 *   1. dlopen + clap_entry->init + metadata, unique IDs, unique AUv2 4-char subtypes,
 *      parameter ranges/defaults/value_to_text/text_to_value, and exported-symbol hygiene.
 *   2. 2 concurrent instances of EVERY plugin at 44100, 48000, and 96000 Hz.
 *   3. activate -> start_processing -> warm block -> arm LD_PRELOAD malloc counter ->
 *      32 blocks across sizes {0, 1, 37, 64, 128, 512, 1024}, including in-place (in == out),
 *      sample-accurate MIDI + param automation, NaN/Inf input, and hopping across 4 host
 *      worker threads. Reports first-call-on-fresh-thread allocs and asserts 0 allocs after
 *      thread attach, 0 NaN/Inf output, and non-silent audio for every plugin.
 *   4. Exact latency-aligned bypass on every FX, BSP1 state save/load (including 1-byte
 *      chunked streams), and rejection of truncated/corrupt/wrong-plugin blobs.
 *   5. Destroy all instances, clap_entry->deinit(), dlclose(), and THEN join the 4 worker
 *      threads (verifying no pthread_key destructor crash after unload), followed by a
 *      second dlopen -> process -> dlclose cycle.
 *   6. With --bench: measures CPU % of 1 core at 48 kHz / 64-frame blocks for every plugin.
 */

#define _GNU_SOURCE
#if defined(__APPLE__)
#  define _DARWIN_C_SOURCE
#endif
#define _POSIX_C_SOURCE 200809L
#include <clap/clap.h>

#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define NUM_WORKERS 4
#define MAX_BLK 1024
#define MAX_PLUGINS 256
#define MAX_EV 32
#define MAX_STATE 1024

/* Optional LD_PRELOAD allocator interposer hooks (plugins/tests/alloc_watch.c). */
typedef void (*aw_begin_fn)(void);
typedef uint64_t (*aw_end_fn)(uint64_t *);
static aw_begin_fn g_aw_begin = NULL;
static aw_end_fn g_aw_end = NULL;

/* Minimal ABI-compatible view of clap.plugin-factory-info-as-auv2.draft0. */
typedef struct {
    char au_type[5];
    char au_subt[5];
} auv2_info_t;
typedef struct auv2_factory_s {
    const char *manufacturer_code;
    const char *manufacturer_name;
    bool (CLAP_ABI *get_auv2_info)(const struct auv2_factory_s *, uint32_t, auv2_info_t *);
} auv2_factory_t;

static const void *CLAP_ABI host_get_ext(const clap_host_t *h, const char *id) {
    (void)h; (void)id;
    return NULL;
}
static void CLAP_ABI host_noop(const clap_host_t *h) { (void)h; }

static const clap_host_t g_host = {
    CLAP_VERSION,
    NULL,
    "bs-rt-selftest",
    "Anomaly",
    "https://github.com/anomalyco/blood-sound",
    "0.5.0",
    host_get_ext,
    host_noop,
    host_noop,
    host_noop,
};

typedef struct {
    union {
        clap_event_header_t hdr;
        clap_event_note_t note;
        clap_event_param_value_t param;
        clap_event_midi_t midi;
    } items[MAX_EV];
    uint32_t count;
} EvList;

static uint32_t CLAP_ABI ev_size(const clap_input_events_t *list) {
    return ((const EvList *)list->ctx)->count;
}
static const clap_event_header_t *CLAP_ABI ev_get(const clap_input_events_t *list, uint32_t idx) {
    const EvList *l = (const EvList *)list->ctx;
    return idx < l->count ? &l->items[idx].hdr : NULL;
}
static bool CLAP_ABI ev_out_push(const clap_output_events_t *list, const clap_event_header_t *ev) {
    (void)list; (void)ev;
    return true;
}

static void ev_add_note(EvList *l, uint32_t time, uint16_t type, int16_t key, double vel) {
    if (l->count >= MAX_EV) return;
    clap_event_note_t *n = &l->items[l->count++].note;
    memset(n, 0, sizeof(*n));
    n->header.size = sizeof(*n);
    n->header.time = time;
    n->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    n->header.type = type;
    n->key = key;
    n->channel = 0;
    n->note_id = -1;
    n->velocity = vel;
}

static void ev_add_param(EvList *l, uint32_t time, clap_id id, double val) {
    if (l->count >= MAX_EV) return;
    clap_event_param_value_t *p = &l->items[l->count++].param;
    memset(p, 0, sizeof(*p));
    p->header.size = sizeof(*p);
    p->header.time = time;
    p->header.space_id = CLAP_CORE_EVENT_SPACE_ID;
    p->header.type = CLAP_EVENT_PARAM_VALUE;
    p->param_id = id;
    p->note_id = -1;
    p->port_index = -1;
    p->channel = -1;
    p->key = -1;
    p->value = val;
}

typedef struct {
    uint8_t data[MAX_STATE];
    size_t len;
    size_t pos;
    size_t chunk;
} MemStream;

static int64_t CLAP_ABI ms_write(const clap_ostream_t *s, const void *buf, uint64_t size) {
    MemStream *m = (MemStream *)s->ctx;
    size_t n = (size_t)size;
    if (m->chunk > 0 && n > m->chunk) n = m->chunk;
    if (m->len + n > sizeof(m->data)) return -1;
    memcpy(m->data + m->len, buf, n);
    m->len += n;
    return (int64_t)n;
}

static int64_t CLAP_ABI ms_read(const clap_istream_t *s, void *buf, uint64_t size) {
    MemStream *m = (MemStream *)s->ctx;
    if (m->pos >= m->len) return 0;
    size_t rem = m->len - m->pos;
    size_t n = (size_t)size < rem ? (size_t)size : rem;
    if (m->chunk > 0 && n > m->chunk) n = m->chunk;
    memcpy(buf, m->data + m->pos, n);
    m->pos += n;
    return (int64_t)n;
}

/* ---- 4-thread worker pool that stays alive across dlclose() ---- */

typedef struct {
    pthread_t tid;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool has_job;
    bool quit;
    bool first_call_done;
    const clap_plugin_t *plugin;
    const clap_process_t *proc;
    bool measure_alloc;
    clap_process_status status;
    uint64_t alloc_calls;
    uint64_t alloc_bytes;
    uint64_t first_alloc_calls;
    uint64_t first_alloc_bytes;
} Worker;

static void *worker_main(void *arg) {
    Worker *w = (Worker *)arg;
    for (;;) {
        pthread_mutex_lock(&w->mu);
        while (!w->has_job && !w->quit) {
            pthread_cond_wait(&w->cv, &w->mu);
        }
        if (w->quit && !w->has_job) {
            pthread_mutex_unlock(&w->mu);
            return NULL;
        }
        const clap_plugin_t *pl = w->plugin;
        const clap_process_t *pr = w->proc;
        bool meas = w->measure_alloc;
        pthread_mutex_unlock(&w->mu);

        uint64_t calls = 0, bytes = 0;
        if (meas && g_aw_begin) g_aw_begin();
        clap_process_status st = pl->process(pl, pr);
        if (meas && g_aw_end) calls = g_aw_end(&bytes);

        pthread_mutex_lock(&w->mu);
        w->status = st;
        w->alloc_calls = calls;
        w->alloc_bytes = bytes;
        if (!w->first_call_done) {
            w->first_call_done = true;
            w->first_alloc_calls = calls;
            w->first_alloc_bytes = bytes;
        }
        w->has_job = false;
        pthread_cond_signal(&w->cv);
        pthread_mutex_unlock(&w->mu);
    }
}

static clap_process_status worker_run(Worker *w, const clap_plugin_t *pl,
                                      const clap_process_t *pr, bool meas,
                                      bool *was_first, uint64_t *calls_out) {
    pthread_mutex_lock(&w->mu);
    *was_first = !w->first_call_done;
    w->plugin = pl;
    w->proc = pr;
    w->measure_alloc = meas;
    w->has_job = true;
    pthread_cond_signal(&w->cv);
    while (w->has_job) {
        pthread_cond_wait(&w->cv, &w->mu);
    }
    clap_process_status st = w->status;
    *calls_out = w->alloc_calls;
    pthread_mutex_unlock(&w->mu);
    return st;
}

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
}

static bool has_feature(const clap_plugin_descriptor_t *d, const char *feat) {
    if (!d->features) return false;
    for (int i = 0; d->features[i]; ++i) {
        if (strcmp(d->features[i], feat) == 0) return true;
    }
    return false;
}

static int run_bench(const clap_plugin_factory_t *fac) {
    uint32_t n = fac->get_plugin_count(fac);
    printf("\n=== CPU Benchmark (48 kHz, 64-frame blocks, 1.0 s audio = 750 blocks) ===\n");
    printf("%-24s %-5s %6s %9s %9s\n", "Plugin", "Kind", "Lat", "us/block", "CPU %");
    float il[64], ir[64], ol[64], or_[64];
    for (int i = 0; i < 64; ++i) {
        il[i] = 0.35f * sinf((float)i * 0.09817477f);
        ir[i] = 0.35f * cosf((float)i * 0.09817477f);
    }
    float *in_ptrs[2] = { il, ir };
    float *out_ptrs[2] = { ol, or_ };
    clap_audio_buffer_t in_buf = { in_ptrs, NULL, 2, 0, 0 };
    clap_audio_buffer_t out_buf = { out_ptrs, NULL, 2, 0, 0 };
    const double budget_us = (64.0 / 48000.0) * 1e6; /* 1333.33 us */

    for (uint32_t i = 0; i < n; ++i) {
        const clap_plugin_descriptor_t *d = fac->get_plugin_descriptor(fac, i);
        bool is_inst = has_feature(d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        const clap_plugin_t *p = fac->create_plugin(fac, &g_host, d->id);
        if (!p || !p->init(p) || !p->activate(p, 48000.0, 64, 64) || !p->start_processing(p)) {
            fprintf(stderr, "bench: failed to start %s\n", d->id);
            return 1;
        }
        const clap_plugin_latency_t *le = (const clap_plugin_latency_t *)p->get_extension(p, CLAP_EXT_LATENCY);
        uint32_t lat = le ? le->get(p) : 0u;

        EvList evs = { .count = 0 };
        clap_input_events_t in_ev = { &evs, ev_size, ev_get };
        clap_output_events_t out_ev = { NULL, ev_out_push };
        clap_process_t pr;
        memset(&pr, 0, sizeof(pr));
        pr.frames_count = 64;
        pr.audio_inputs = is_inst ? NULL : &in_buf;
        pr.audio_inputs_count = is_inst ? 0 : 1;
        pr.audio_outputs = &out_buf;
        pr.audio_outputs_count = 1;
        pr.in_events = &in_ev;
        pr.out_events = &out_ev;

        /* Trigger a 4-note chord (or 3 drum hits) for realistic instrument load. */
        if (is_inst) {
            if (strstr(d->id, "drums")) {
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 36, 0.9);
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 38, 0.8);
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 42, 0.7);
            } else if (strstr(d->id, ".sfx") || strstr(d->id, ".blackwater") ||
                       strstr(d->id, ".fault") || strstr(d->id, ".shear")) {
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 36, 0.9);
            } else {
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 60, 0.8);
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 64, 0.75);
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 67, 0.75);
                ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, 71, 0.7);
            }
        }
        /* Warm 16 blocks. */
        for (int b = 0; b < 16; ++b) {
            (void)p->process(p, &pr);
            evs.count = 0;
        }
        const int blocks = 750;
        uint64_t t0 = now_ns();
        for (int b = 0; b < blocks; ++b) {
            if (p->process(p, &pr) == CLAP_PROCESS_ERROR) {
                fprintf(stderr, "bench: process error on %s\n", d->id);
                return 1;
            }
        }
        uint64_t dt = now_ns() - t0;
        double us_per_blk = ((double)dt * 1e-3) / (double)blocks;
        double cpu_pct = (us_per_blk / budget_us) * 100.0;
        printf("%-24s %-5s %6u %9.2f %8.2f%%\n", d->name, is_inst ? "inst" : "fx", lat, us_per_blk, cpu_pct);

        p->stop_processing(p);
        p->deactivate(p);
        p->destroy(p);
    }
    return 0;
}

static int run_cycle(const char *path, Worker workers[NUM_WORKERS], bool full, bool do_bench) {
    void *dl = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!dl) {
        fprintf(stderr, "rt_selftest: dlopen(%s) failed: %s\n", path, dlerror());
        return 1;
    }
    const clap_plugin_entry_t *entry = (const clap_plugin_entry_t *)dlsym(dl, "clap_entry");
    if (!entry) {
        fprintf(stderr, "rt_selftest: missing clap_entry\n");
        return 1;
    }
    /* Verify internal Blood symbols are hidden. */
    if (dlsym(dl, "bs_plugin_create") != NULL || dlsym(dl, "bs_plug_rt_thread_enter") != NULL) {
        fprintf(stderr, "rt_selftest: internal bs_plugin_* / bs_plug_rt_* symbol leaked!\n");
        return 1;
    }
    if (!entry->init(path)) {
        fprintf(stderr, "rt_selftest: entry->init failed\n");
        return 1;
    }
    const clap_plugin_factory_t *fac =
        (const clap_plugin_factory_t *)entry->get_factory(CLAP_PLUGIN_FACTORY_ID);
    const auv2_factory_t *aufac =
        (const auv2_factory_t *)entry->get_factory("clap.plugin-factory-info-as-auv2.draft0");
    if (!fac || !aufac) {
        fprintf(stderr, "rt_selftest: missing plugin or auv2 factory\n");
        return 1;
    }
    uint32_t n = fac->get_plugin_count(fac);
    if (n == 0 || n > MAX_PLUGINS) {
        fprintf(stderr, "rt_selftest: unexpected plugin count %u\n", n);
        return 1;
    }

    if (!full) {
        /* Second-cycle quick smoke on first instrument + last effect. */
        uint32_t picks[2] = { 0u, n - 1u };
        float il[64] = { 0 }, ir[64] = { 0 }, ol[64] = { 0 }, or_[64] = { 0 };
        float *ip[2] = { il, ir }, *op[2] = { ol, or_ };
        clap_audio_buffer_t ib = { ip, NULL, 2, 0, 0 }, ob = { op, NULL, 2, 0, 0 };
        EvList evs = { .count = 0 };
        clap_input_events_t ie = { &evs, ev_size, ev_get };
        clap_output_events_t oe = { NULL, ev_out_push };
        for (int k = 0; k < 2; ++k) {
            const clap_plugin_descriptor_t *d = fac->get_plugin_descriptor(fac, picks[k]);
            bool is_inst = has_feature(d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
            const clap_plugin_t *p = fac->create_plugin(fac, &g_host, d->id);
            if (!p || !p->init(p) || !p->activate(p, 48000.0, 1, 64) || !p->start_processing(p)) return 1;
            clap_process_t pr;
            memset(&pr, 0, sizeof(pr));
            pr.frames_count = 64;
            pr.audio_inputs = is_inst ? NULL : &ib;
            pr.audio_inputs_count = is_inst ? 0 : 1;
            pr.audio_outputs = &ob;
            pr.audio_outputs_count = 1;
            pr.in_events = &ie;
            pr.out_events = &oe;
            if (p->process(p, &pr) == CLAP_PROCESS_ERROR) return 1;
            p->stop_processing(p);
            p->deactivate(p);
            p->destroy(p);
        }
        entry->deinit();
        dlclose(dl);
        return 0;
    }

    /* 1. Metadata & uniqueness. */
    char seen_ids[MAX_PLUGINS][128];
    char seen_subt[MAX_PLUGINS][5];
    for (uint32_t i = 0; i < n; ++i) {
        const clap_plugin_descriptor_t *d = fac->get_plugin_descriptor(fac, i);
        auv2_info_t ai;
        memset(&ai, 0, sizeof(ai));
        if (!d || !d->id || !d->name || !aufac->get_auv2_info(aufac, i, &ai)) {
            fprintf(stderr, "rt_selftest: bad descriptor/auv2 at %u\n", i);
            return 1;
        }
        for (uint32_t j = 0; j < i; ++j) {
            if (strcmp(seen_ids[j], d->id) == 0 || strcmp(seen_subt[j], ai.au_subt) == 0) {
                fprintf(stderr, "rt_selftest: duplicate id/subtype at %u (%s / %s)\n", i, d->id, ai.au_subt);
                return 1;
            }
        }
        snprintf(seen_ids[i], sizeof(seen_ids[i]), "%s", d->id);
        snprintf(seen_subt[i], sizeof(seen_subt[i]), "%s", ai.au_subt);
    }
    printf("rt_selftest: metadata OK (%u plugins, unique IDs & AUv2 subtypes, mfr=%s)\n",
           n, aufac->manufacturer_code);

    /* 2. Full RT test across 44100, 48000, 96000 Hz, 2 concurrent instances, 4 worker threads. */
    const double rates[3] = { 44100.0, 48000.0, 96000.0 };
    const uint32_t sizes[7] = { 0u, 1u, 37u, 64u, 128u, 512u, 1024u };
    float in_l[MAX_BLK], in_r[MAX_BLK], out_l[MAX_BLK], out_r[MAX_BLK], ip_l[MAX_BLK], ip_r[MAX_BLK];
    for (int s = 0; s < MAX_BLK; ++s) {
        in_l[s] = 0.4f * sinf((float)s * 0.11f);
        in_r[s] = 0.4f * cosf((float)s * 0.113f);
    }
    MemStream prev_state = { .len = 0 };
    uint64_t total_rt_allocs = 0;
    uint32_t total_blocks = 0;

    for (uint32_t i = 0; i < n; ++i) {
        const clap_plugin_descriptor_t *d = fac->get_plugin_descriptor(fac, i);
        bool is_inst = has_feature(d, CLAP_PLUGIN_FEATURE_INSTRUMENT);
        int16_t test_key = (strstr(d->id, "drums") || strstr(d->id, ".sfx") ||
                            strstr(d->id, ".blackwater") || strstr(d->id, ".fault") ||
                            strstr(d->id, ".shear")) ? 36 : 60;

        for (int ri = 0; ri < 3; ++ri) {
            double sr = rates[ri];
            const clap_plugin_t *p0 = fac->create_plugin(fac, &g_host, d->id);
            const clap_plugin_t *p1 = fac->create_plugin(fac, &g_host, d->id);
            if (!p0 || !p1 || !p0->init(p0) || !p1->init(p1)) {
                fprintf(stderr, "rt_selftest: init failed %s @ %.0f\n", d->id, sr);
                return 1;
            }
            const clap_plugin_params_t *pe = (const clap_plugin_params_t *)p0->get_extension(p0, CLAP_EXT_PARAMS);
            const clap_plugin_state_t *se = (const clap_plugin_state_t *)p0->get_extension(p0, CLAP_EXT_STATE);
            const clap_plugin_latency_t *le = (const clap_plugin_latency_t *)p0->get_extension(p0, CLAP_EXT_LATENCY);
            if (!pe || !se || !le) {
                fprintf(stderr, "rt_selftest: missing ext on %s\n", d->id);
                return 1;
            }

            /* Check param text round-trip once at 48 kHz. */
            uint32_t pc = pe->count(p0);
            if (ri == 1) {
                for (uint32_t pi = 0; pi < pc; ++pi) {
                    clap_param_info_t info;
                    if (!pe->get_info(p0, pi, &info)) return 1;
                    if (!(info.min_value <= info.default_value && info.default_value <= info.max_value)) {
                        fprintf(stderr, "rt_selftest: bad param range %s[%u]\n", d->id, pi);
                        return 1;
                    }
                    char txt[128] = { 0 };
                    if (!pe->value_to_text(p0, info.id, info.default_value, txt, sizeof(txt)) || !txt[0]) {
                        fprintf(stderr, "rt_selftest: value_to_text failed %s[%u]\n", d->id, pi);
                        return 1;
                    }
                    double parsed = 0.0;
                    if (!pe->text_to_value(p0, info.id, txt, &parsed) || !isfinite(parsed)) {
                        fprintf(stderr, "rt_selftest: text_to_value failed %s[%u] '%s'\n", d->id, pi, txt);
                        return 1;
                    }
                }
            }

            if (!p0->activate(p0, sr, 1, MAX_BLK) || !p1->activate(p1, sr, 1, MAX_BLK) ||
                !p0->start_processing(p0) || !p1->start_processing(p1)) {
                fprintf(stderr, "rt_selftest: activate/start failed %s @ %.0f\n", d->id, sr);
                return 1;
            }

            /* Hop across 4 worker threads (32 blocks at 48k; 16 at 44.1/96k), extending past reported FX latency. */
            int nblocks = (ri == 1) ? 32 : 16;
            uint32_t need_p0 = is_inst ? 0u : (le->get(p0) + 256u);
            uint32_t p0_frames = 0u;
            float peak = 0.0f;
            for (int b = 0; b < nblocks || (p0_frames < need_p0 && b < 128); ++b) {
                uint32_t sz = sizes[b % 7];
                bool inplace = (!is_inst && (b % 3 == 1) && sz > 0);
                bool inject_nan = (!is_inst && ri == 1 && b == 20 && sz > 8);
                float *ip[2], *op[2];
                if (inplace) {
                    memcpy(ip_l, in_l, sz * sizeof(float));
                    memcpy(ip_r, in_r, sz * sizeof(float));
                    ip[0] = ip_l; ip[1] = ip_r;
                    op[0] = ip_l; op[1] = ip_r;
                } else {
                    if (inject_nan) {
                        memcpy(ip_l, in_l, sz * sizeof(float));
                        memcpy(ip_r, in_r, sz * sizeof(float));
                        ip_l[0] = NAN;
                        ip_r[3] = INFINITY;
                        ip[0] = ip_l; ip[1] = ip_r;
                    } else {
                        ip[0] = in_l; ip[1] = in_r;
                    }
                    op[0] = out_l; op[1] = out_r;
                }
                clap_audio_buffer_t ib = { ip, NULL, 2, 0, 0 };
                clap_audio_buffer_t ob = { op, NULL, 2, 0, 0 };
                EvList evs = { .count = 0 };
                if (is_inst && b == 1) ev_add_note(&evs, 0, CLAP_EVENT_NOTE_ON, test_key, 0.85);
                if (is_inst && b == nblocks - 2) ev_add_note(&evs, 0, CLAP_EVENT_NOTE_OFF, test_key, 0.5);
                if (ri == 1 && b == 10 && pc > 1 && sz > 5) {
                    clap_param_info_t info;
                    if (pe->get_info(p0, 1, &info)) {
                        double mid = 0.5 * (info.min_value + info.max_value);
                        ev_add_param(&evs, 3, info.id, mid);
                    }
                }
                clap_input_events_t ie = { &evs, ev_size, ev_get };
                clap_output_events_t oe = { NULL, ev_out_push };
                clap_process_t pr;
                memset(&pr, 0, sizeof(pr));
                pr.frames_count = sz;
                pr.audio_inputs = is_inst ? NULL : &ib;
                pr.audio_inputs_count = is_inst ? 0 : 1;
                pr.audio_outputs = &ob;
                pr.audio_outputs_count = 1;
                pr.in_events = &ie;
                pr.out_events = &oe;

                const clap_plugin_t *target = (b % 4 == 3) ? p1 : p0;
                bool was_first = false;
                uint64_t calls = 0;
                clap_process_status st = worker_run(&workers[b % NUM_WORKERS], target, &pr, true, &was_first, &calls);
                if (st == CLAP_PROCESS_ERROR) {
                    fprintf(stderr, "rt_selftest: process error on %s @ %.0f blk=%d sz=%u\n", d->id, sr, b, sz);
                    return 1;
                }
                if (!was_first && calls > 0) {
                    fprintf(stderr, "rt_selftest: RT ALLOC! %s @ %.0f blk=%d sz=%u calls=%llu\n",
                            d->id, sr, b, sz, (unsigned long long)calls);
                    total_rt_allocs += calls;
                }
                for (uint32_t s = 0; s < sz; ++s) {
                    if (!isfinite(op[0][s]) || !isfinite(op[1][s])) {
                        fprintf(stderr, "rt_selftest: NaN/Inf output on %s @ %.0f blk=%d\n", d->id, sr, b);
                        return 1;
                    }
                    if (target == p0) {
                        if (fabsf(op[0][s]) > peak) peak = fabsf(op[0][s]);
                        if (fabsf(op[1][s]) > peak) peak = fabsf(op[1][s]);
                    }
                }
                if (target == p0) p0_frames += sz;
                ++total_blocks;
            }
            if (peak <= 1e-4f) {
                fprintf(stderr, "rt_selftest: silent output on %s @ %.0f (peak=%g)\n", d->id, sr, (double)peak);
                return 1;
            }

            /* Bypass + state save/load checks at 48 kHz. */
            if (ri == 1) {
                if (!is_inst) {
                    uint32_t lat = le->get(p1);
                    p1->reset(p1);
                    uint32_t total = lat + 64u;
                    uint32_t done = 0u;
                    while (done < total) {
                        uint32_t chunk = total - done;
                        if (chunk > MAX_BLK) chunk = MAX_BLK;
                        for (uint32_t s = 0; s < chunk; ++s) {
                            uint32_t g = done + s;
                            ip_l[s] = (g < 64u) ? in_l[g] : 0.0f;
                            ip_r[s] = (g < 64u) ? in_r[g] : 0.0f;
                        }
                        float *ip[2] = { ip_l, ip_r }, *op[2] = { out_l, out_r };
                        clap_audio_buffer_t ib = { ip, NULL, 2, 0, 0 }, ob = { op, NULL, 2, 0, 0 };
                        EvList evs = { .count = 0 };
                        if (done == 0u) ev_add_param(&evs, 0, 0u, 1.0); /* Bypass = On */
                        clap_input_events_t ie = { &evs, ev_size, ev_get };
                        clap_output_events_t oe = { NULL, ev_out_push };
                        clap_process_t pr;
                        memset(&pr, 0, sizeof(pr));
                        pr.frames_count = chunk;
                        pr.audio_inputs = &ib; pr.audio_inputs_count = 1;
                        pr.audio_outputs = &ob; pr.audio_outputs_count = 1;
                        pr.in_events = &ie; pr.out_events = &oe;
                        if (p1->process(p1, &pr) == CLAP_PROCESS_ERROR) return 1;
                        for (uint32_t s = 0; s < chunk; ++s) {
                            uint32_t g = done + s;
                            if (g >= lat && g < lat + 64u) {
                                uint32_t k = g - lat;
                                if (out_l[s] != in_l[k] || out_r[s] != in_r[k]) {
                                    fprintf(stderr, "rt_selftest: bypass mismatch on %s (lat=%u, s=%u: %g vs %g)\n",
                                            d->id, lat, k, (double)out_l[s], (double)in_l[k]);
                                    return 1;
                                }
                            }
                        }
                        done += chunk;
                    }
                }

                p0->stop_processing(p0);
                MemStream ms = { .len = 0, .pos = 0, .chunk = 1 }; /* 1-byte partial writes/reads */
                clap_ostream_t os = { &ms, ms_write };
                if (!se->save(p0, &os) || ms.len < 20) {
                    fprintf(stderr, "rt_selftest: state save failed on %s\n", d->id);
                    return 1;
                }
                ms.pos = 0;
                clap_istream_t is = { &ms, ms_read };
                if (!se->load(p0, &is)) {
                    fprintf(stderr, "rt_selftest: state load failed on %s\n", d->id);
                    return 1;
                }
                /* Truncated */
                MemStream bad = ms; bad.len -= 1; bad.pos = 0; bad.chunk = 0;
                clap_istream_t bis = { &bad, ms_read };
                if (se->load(p0, &bis)) { fprintf(stderr, "rt_selftest: accepted truncated state %s\n", d->id); return 1; }
                /* Corrupt CRC */
                bad = ms; bad.data[bad.len - 1] ^= 0x80u; bad.pos = 0; bad.chunk = 0;
                if (se->load(p0, &bis)) { fprintf(stderr, "rt_selftest: accepted corrupt state %s\n", d->id); return 1; }
                /* Wrong plugin */
                if (prev_state.len > 0) {
                    bad = prev_state; bad.pos = 0; bad.chunk = 0;
                    if (se->load(p0, &bis)) { fprintf(stderr, "rt_selftest: accepted wrong-plugin state %s\n", d->id); return 1; }
                }
                prev_state = ms;
            } else {
                p0->stop_processing(p0);
            }

            p1->stop_processing(p1);
            p0->deactivate(p0);
            p1->deactivate(p1);
            p0->destroy(p0);
            p1->destroy(p1);
        }
    }

    if (total_rt_allocs > 0) {
        fprintf(stderr, "rt_selftest: FAIL (%llu post-attach RT allocations across %u blocks)\n",
                (unsigned long long)total_rt_allocs, total_blocks);
        return 1;
    }

    printf("rt_selftest: RT OK (%u plugins x 3 rates x 2 instances, %u blocks, 0 post-attach allocs, alloc_watch=%s)\n",
           n, total_blocks, g_aw_begin ? "ON" : "OFF");
    if (g_aw_begin) {
        for (int w = 0; w < NUM_WORKERS; ++w) {
            printf("  worker[%d] first-call (thread attach) allocs: %llu (%llu bytes)\n",
                   w, (unsigned long long)workers[w].first_alloc_calls,
                   (unsigned long long)workers[w].first_alloc_bytes);
        }
    }

    if (do_bench) {
        if (run_bench(fac) != 0) return 1;
    }

    entry->deinit();
    dlclose(dl);
    return 0;
}

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: %s <BloodSound.clap> [--bench] [--require-alloc-watch]\n", argv[0]);
        return 2;
    }
    const char *path = argv[1];
    bool do_bench = false;
    bool req_aw = false;
    for (int i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "--bench") == 0) do_bench = true;
        else if (strcmp(argv[i], "--require-alloc-watch") == 0) req_aw = true;
        else { fprintf(stderr, "unknown flag: %s\n", argv[i]); return 2; }
    }

    g_aw_begin = (aw_begin_fn)dlsym(RTLD_DEFAULT, "bs_alloc_watch_begin");
    g_aw_end = (aw_end_fn)dlsym(RTLD_DEFAULT, "bs_alloc_watch_end");
    if (req_aw && (!g_aw_begin || !g_aw_end)) {
        fprintf(stderr, "rt_selftest: --require-alloc-watch set but LD_PRELOAD alloc_watch not loaded\n");
        return 1;
    }

    Worker workers[NUM_WORKERS];
    memset(workers, 0, sizeof(workers));
    for (int i = 0; i < NUM_WORKERS; ++i) {
        pthread_mutex_init(&workers[i].mu, NULL);
        pthread_cond_init(&workers[i].cv, NULL);
        if (pthread_create(&workers[i].tid, NULL, worker_main, &workers[i]) != 0) {
            fprintf(stderr, "rt_selftest: pthread_create failed\n");
            return 1;
        }
    }

    if (run_cycle(path, workers, true, do_bench) != 0) return 1;

    /* Join the 4 worker threads AFTER dlclose() to catch dangling pthread_key destructors! */
    for (int i = 0; i < NUM_WORKERS; ++i) {
        pthread_mutex_lock(&workers[i].mu);
        workers[i].quit = true;
        pthread_cond_signal(&workers[i].cv);
        pthread_mutex_unlock(&workers[i].mu);
        pthread_join(workers[i].tid, NULL);
        pthread_mutex_destroy(&workers[i].mu);
        pthread_cond_destroy(&workers[i].cv);
    }
    printf("rt_selftest: dlclose + post-unload join of %d worker threads OK\n", NUM_WORKERS);

    /* Second dlopen -> process -> dlclose cycle. */
    if (run_cycle(path, NULL, false, false) != 0) {
        fprintf(stderr, "rt_selftest: second dlopen cycle failed\n");
        return 1;
    }
    printf("rt_selftest: second dlopen/process/dlclose cycle OK\n");
    printf("rt_selftest: PASS\n");
    return 0;
}
