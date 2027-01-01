// dsp_worker.c: owned, pre-registered THREAD_TIME_CONSTRAINT_POLICY DSP worker,
// epoch-ordered fair multi-ring event drain with future-timestamp queue,
// DSP-side applied-controller swap priming, acknowledged handle retirement,
// and zero-allocation CoreAudio IO callback (never enters Blood).

#include "ring.h"

#include <mach/thread_policy.h>
#include <math.h>
#include <pthread/qos.h>
#include <unistd.h>

atomic_uintptr_t g_alloc_watch_tid[2] = { 0, 0 };
atomic_uint_fast64_t g_alloc_watch_calls[2] = { 0, 0 };

void alloc_watch_begin(int slot) {
    atomic_store_explicit(&g_alloc_watch_calls[slot], 0, memory_order_relaxed);
    atomic_store_explicit(&g_alloc_watch_tid[slot], (uintptr_t)pthread_self(), memory_order_release);
}

uint64_t alloc_watch_end(int slot) {
    atomic_store_explicit(&g_alloc_watch_tid[slot], 0, memory_order_release);
    return atomic_load_explicit(&g_alloc_watch_calls[slot], memory_order_acquire);
}

static mach_timebase_info_data_t g_tb = {0, 0};

void init_timebase(void) {
    if (g_tb.denom == 0) (void)mach_timebase_info(&g_tb);
}

uint64_t ticks_to_ns(uint64_t ticks) {
    if (g_tb.denom == 0) init_timebase();
    return (uint64_t)(((__uint128_t)ticks * g_tb.numer) / g_tb.denom);
}

uint64_t ns_to_ticks(uint64_t ns) {
    if (g_tb.denom == 0) init_timebase();
    return (uint64_t)(((__uint128_t)ns * g_tb.denom) / g_tb.numer);
}

double ticks_to_us(uint64_t ticks) {
    return (double)ticks_to_ns(ticks) * 0.001;
}

uint64_t ticks_to_frames(uint64_t ticks, uint32_t sr) {
    if (g_tb.denom == 0) init_timebase();
    __uint128_t num = (__uint128_t)ticks * g_tb.numer * (__uint128_t)sr;
    __uint128_t den = (__uint128_t)g_tb.denom * 1000000000ULL;
    __uint128_t f = num / den;
    return (f > UINT64_MAX) ? UINT64_MAX : (uint64_t)f;
}

uint64_t frames_to_ticks(uint64_t frames, uint32_t sr) {
    if (sr == 0) return 0;
    if (g_tb.denom == 0) init_timebase();
    __uint128_t num = (__uint128_t)frames * 1000000000ULL * (__uint128_t)g_tb.denom;
    __uint128_t den = (__uint128_t)sr * (__uint128_t)g_tb.numer;
    __uint128_t t = num / den;
    return (t > UINT64_MAX) ? UINT64_MAX : (uint64_t)t;
}

bool set_rt_thread_policy(uint32_t sr, uint32_t buf) {
    if (sr == 0 || buf == 0) return false;
    init_timebase();
    uint64_t period_ns = ((uint64_t)buf * 1000000000ULL) / (uint64_t)sr;
    uint64_t period_ticks = ns_to_ticks(period_ns);
    if (period_ticks == 0 || period_ticks > UINT32_MAX) return false;
    (void)pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
    thread_time_constraint_policy_data_t pol = {
        .period = (uint32_t)period_ticks,
        .computation = (uint32_t)((period_ticks * 3u) / 4u),
        .constraint = (uint32_t)((period_ticks * 19u) / 20u),
        .preemptible = 0,
    };
    kern_return_t kr = thread_policy_set(
        pthread_mach_thread_np(pthread_self()),
        THREAD_TIME_CONSTRAINT_POLICY,
        (thread_policy_t)&pol,
        THREAD_TIME_CONSTRAINT_POLICY_COUNT);
    return kr == KERN_SUCCESS;
}

DspHost *dsp_host_alloc(void) {
    void *p = NULL;
    if (posix_memalign(&p, 64, sizeof(DspHost)) != 0 || !p) return NULL;
    memset(p, 0, sizeof(DspHost));
    return (DspHost *)p;
}

static inline float clamp_f32(float x, float lo, float hi) {
    if (!isfinite(x)) return lo;
    return x < lo ? lo : (x > hi ? hi : x);
}

static inline float ev_norm_f32(const sounds_live_Event *ev) {
    if ((ev->flags & EV_FLAG_FLOAT) != 0u) return clamp_f32(ev->value, 0.0f, 1.0f);
    return (float)(ev->data2 & 0x7Fu) * (1.0f / 127.0f);
}

static void applied_ctrl_init(AppliedCtrl *c, const Config *cfg) {
    memset(c, 0, sizeof(*c));
    c->cc7 = 1.0f;
    c->cc64 = 0.0f;
    c->cc67 = 0.0f;
    c->cc1 = -1.0f;
    c->cc74 = -1.0f;
    c->gain_db = cfg ? clamp_f32(cfg->gain_db, -60.0f, 24.0f) : 0.0f;
    c->vel_gamma = (cfg && isfinite(cfg->vel_gamma) && cfg->vel_gamma > 0.0f)
        ? clamp_f32(cfg->vel_gamma, 0.25f, 4.0f) : 1.0f;
    if (cfg && isfinite(cfg->room_mix) && cfg->room_mix >= 0.0f) {
        c->room_mix_set = true;
        c->room_mix = clamp_f32(cfg->room_mix, 0.0f, 1.0f);
    }
    if (cfg) {
        for (int i = 0; i < KNOB_COUNT; ++i) {
            c->knob_set[i] = cfg->knob_set[i];
            c->knob_val[i] = cfg->knob_val[i];
        }
    }
}

static void applied_ctrl_observe(AppliedCtrl *c, const sounds_live_Event *ev) {
    if (ev->kind == EV_CC) {
        float v = ev_norm_f32(ev);
        if (ev->data1 == 7u) c->cc7 = v;
        else if (ev->data1 == 64u) c->cc64 = v;
        else if (ev->data1 == 67u) c->cc67 = v;
        else if (ev->data1 == 1u) c->cc1 = v;
        else if (ev->data1 == 74u) c->cc74 = v;
        else if (ev->data1 == 120u || ev->data1 == 123u) {
            c->cc64 = 0.0f;
            c->cc67 = 0.0f;
        }
    } else if (ev->kind == EV_ALL_NOTES_OFF || ev->kind == EV_ALL_SOUND_OFF) {
        c->cc64 = 0.0f;
        c->cc67 = 0.0f;
    } else if (ev->kind == EV_SET_GAIN_DB && isfinite(ev->value)) {
        c->gain_db = clamp_f32(ev->value, -60.0f, 24.0f);
    } else if (ev->kind == EV_SET_VEL_CURVE && isfinite(ev->value) && ev->value > 0.0f) {
        c->vel_gamma = clamp_f32(ev->value, 0.25f, 4.0f);
    } else if (ev->kind == EV_SET_ROOM_MIX && isfinite(ev->value)) {
        c->room_mix_set = true;
        c->room_mix = clamp_f32(ev->value, 0.0f, 1.0f);
    } else if (ev->kind == EV_SET_KNOB && ev->data1 < KNOB_COUNT && isfinite(ev->value)) {
        c->knob_set[ev->data1] = true;
        c->knob_val[ev->data1] = ev->value;
        if (ev->data1 == 0u) c->cc74 = -1.0f; // latest explicit hammer_hardness wins over prior CC74
    }
}

uint64_t make_configured_engine(const Config *cfg, uint32_t sr, uint32_t max_block, uint64_t seed) {
    uint64_t h = bs_piano_create(cfg->model, sr, max_block, cfg->preset, cfg->room, cfg->room_mix, seed);
    if (h == 0) return 0;
    if (bs_piano_set_gain_db(h, cfg->gain_db) != BS_STATUS_OK ||
        bs_piano_set_vel_curve(h, cfg->vel_gamma) != BS_STATUS_OK) {
        (void)bs_piano_destroy(h);
        return 0;
    }
    for (uint32_t i = 0; i < KNOB_COUNT; ++i) {
        if (cfg->knob_set[i] && bs_piano_set_knob(h, i, cfg->knob_val[i]) != BS_STATUS_OK) {
            (void)bs_piano_destroy(h);
            return 0;
        }
    }
    return h;
}

static void dsp_latch_fault(DspHost *h, int code, int trap) {
    h->faulted = true;
    int expected = 0;
    int store_code = (code != 0) ? code : BS_STATUS_FAULT;
    if (atomic_compare_exchange_strong_explicit(&h->fault_code, &expected, store_code,
                                                memory_order_acq_rel, memory_order_acquire)) {
        atomic_store_explicit(&h->fault_trap, trap, memory_order_release);
    }
    atomic_fetch_add_explicit(&h->errors, 1, memory_order_relaxed);
}

// 0-frame, 0-allocation prime of exact DSP-applied controller state onto a fresh handle.
static bool dsp_prime_handle(DspHost *h, uint64_t nh) {
    const AppliedCtrl *c = &h->applied;
    sounds_live_Event prime[KNOB_COUNT + 8];
    size_t pn = 0;
    prime[pn++] = mk_ev(0, EV_SET_GAIN_DB, 0, 0, c->gain_db);
    prime[pn++] = mk_ev(0, EV_SET_VEL_CURVE, 0, 0, c->vel_gamma);
    if (c->room_mix_set) prime[pn++] = mk_ev(0, EV_SET_ROOM_MIX, 0, 0, c->room_mix);
    for (uint32_t i = 0; i < KNOB_COUNT; ++i) {
        if (c->knob_set[i]) prime[pn++] = mk_ev(0, EV_SET_KNOB, (uint8_t)i, 0, c->knob_val[i]);
    }
    prime[pn++] = mk_ev_f(0, EV_CC, 7, c->cc7);
    prime[pn++] = mk_ev_f(0, EV_CC, 64, c->cc64);
    prime[pn++] = mk_ev_f(0, EV_CC, 67, c->cc67);
    if (c->cc1 >= 0.0f) prime[pn++] = mk_ev_f(0, EV_CC, 1, c->cc1);
    if (c->cc74 >= 0.0f) prime[pn++] = mk_ev_f(0, EV_CC, 74, c->cc74);

    float dl[1] = {0.0f}, dr[1] = {0.0f}, pk = 0.0f;
    int32_t rc = bs_piano_process(nh, prime, pn, dl, 0, dr, 0, &pk);
    int32_t tc = bs_rt_last_trap_code();
    if (rc != BS_STATUS_OK || tc != 0) {
        dsp_latch_fault(h, rc, tc);
        return false;
    }
    return true;
}

typedef enum {
    FUTURE_OK = 0,
    FUTURE_EVICTED = 1,
    FUTURE_REJECTED = 2,
} FutureInsertRes;

static FutureInsertRes future_insert(FutureQueue *fq, StampedEvent se) {
    FutureInsertRes res = FUTURE_OK;
    if (fq->len >= FUTURE_CAP) {
        // Find the latest non-priority event as the eviction candidate.
        ssize_t victim = -1;
        for (ssize_t i = (ssize_t)fq->len - 1; i >= 0; --i) {
            if (!ev_is_priority(&fq->items[i].ev)) { victim = i; break; }
        }
        if (victim < 0) return FUTURE_REJECTED;
        if (!ev_is_priority(&se.ev) && se.host_ts >= fq->items[victim].host_ts) {
            return FUTURE_REJECTED;
        }
        memmove(&fq->items[victim], &fq->items[victim + 1],
                (fq->len - 1u - (size_t)victim) * sizeof(StampedEvent));
        fq->len--;
        res = FUTURE_EVICTED;
    }
    size_t pos = fq->len;
    while (pos > 0 && fq->items[pos - 1].host_ts > se.host_ts) {
        fq->items[pos] = fq->items[pos - 1];
        --pos;
    }
    fq->items[pos] = se;
    fq->len++;
    return res;
}

static inline bool event_is_stale(const DspHost *h, const StampedEvent *se) {
    if (se->panic_epoch < h->seen_panic) return true;
    if (se->ano_epoch < h->seen_ano && (ev_is_note_on(&se->ev) || ev_is_pedal_cc(&se->ev))) return true;
    return false;
}

static void future_prune_stale(DspHost *h) {
    size_t keep = 0;
    for (size_t i = 0; i < h->future.len; ++i) {
        if (!event_is_stale(h, &h->future.items[i])) {
            if (keep != i) h->future.items[keep] = h->future.items[i];
            ++keep;
        }
    }
    h->future.len = keep;
}

static void pc_hold_prune_stale(DspHost *h) {
    size_t keep = 0;
    for (size_t i = 0; i < h->pc_hold.len; ++i) {
        if (!event_is_stale(h, &h->pc_hold.items[i])) {
            if (keep != i) h->pc_hold.items[keep] = h->pc_hold.items[i];
            ++keep;
        }
    }
    h->pc_hold.len = keep;
}

static bool pc_hold_has_unreleased_note(const PcHoldQueue *q, uint8_t key) {
    int depth = 0;
    for (size_t i = 0; i < q->len; ++i) {
        const sounds_live_Event *e = &q->items[i].ev;
        if (e->kind == EV_ALL_NOTES_OFF || e->kind == EV_ALL_SOUND_OFF ||
            (e->kind == EV_CC && (e->data1 == 120u || e->data1 == 123u))) {
            depth = 0;
        } else if ((e->data1 & 0x7Fu) == key) {
            if (ev_is_note_on(e)) ++depth;
            else if (ev_is_note_off(e) && depth > 0) --depth;
        }
    }
    return depth > 0;
}

static FutureInsertRes pc_hold_push(PcHoldQueue *q, StampedEvent se) {
    FutureInsertRes res = FUTURE_OK;
    if (q->len >= PC_HOLD_CAP) {
        if (!ev_is_priority(&se.ev)) return FUTURE_REJECTED;
        ssize_t victim = -1;
        for (size_t i = 0; i < q->len; ++i) {
            if (ev_is_note_on(&q->items[i].ev)) { victim = (ssize_t)i; break; }
        }
        if (victim < 0) {
            for (size_t i = 0; i < q->len; ++i) {
                if (!ev_is_priority(&q->items[i].ev)) { victim = (ssize_t)i; break; }
            }
        }
        if (victim < 0) return FUTURE_REJECTED;
        size_t tail = q->len - 1u - (size_t)victim;
        if (tail > 0) {
            memmove(&q->items[victim], &q->items[victim + 1], tail * sizeof(StampedEvent));
        }
        q->len--;
        res = FUTURE_EVICTED;
    }
    q->items[q->len++] = se;
    return res;
}

static void old_held_observe(DspHost *h, const sounds_live_Event *ev) {
    if (ev->kind == EV_ALL_NOTES_OFF || ev->kind == EV_ALL_SOUND_OFF ||
        (ev->kind == EV_CC && (ev->data1 == 120u || ev->data1 == 123u))) {
        memset(h->old_held, 0, sizeof(h->old_held));
    } else if (ev_is_note_on(ev)) {
        uint8_t k = ev->data1 & 0x7Fu;
        if (h->old_held[k] < 255u) h->old_held[k]++;
    } else if (ev_is_note_off(ev)) {
        uint8_t k = ev->data1 & 0x7Fu;
        if (h->old_held[k] > 0u) h->old_held[k]--;
    }
}

static inline void emit_active_event(DspHost *h, sounds_live_Event *dst, size_t *n,
                                     sounds_live_Event ev) {
    if (*n < MAX_BLOCK_EVENTS) {
        dst[(*n)++] = ev;
        old_held_observe(h, &ev);
    } else {
        dsp_host_record_drop(h);
    }
}

static void route_event(DspHost *h, StampedEvent se, StampedEvent *due, size_t *ndue, size_t budget,
                        uint64_t block_ts, bool use_ts, uint32_t frames, uint64_t max_ahead_ticks) {
    if (event_is_stale(h, &se)) return;
    if (use_ts && se.host_ts != 0 && se.host_ts > block_ts && frames > 0) {
        uint64_t dt = se.host_ts - block_ts;
        if (dt > max_ahead_ticks) {
            dt = max_ahead_ticks;
            se.host_ts = block_ts + max_ahead_ticks;
        }
        uint64_t off = ticks_to_frames(dt, h->sr);
        if (off >= frames) {
            FutureInsertRes fr = future_insert(&h->future, se);
            if (fr != FUTURE_OK) dsp_host_record_drop(h);
            return;
        }
        se.ev.offset = (uint32_t)off;
    } else {
        se.ev.offset = 0;
    }
    if (*ndue < budget) {
        due[(*ndue)++] = se;
    } else {
        dsp_host_record_drop(h);
    }
}

static void sort_stamped_by_offset(StampedEvent *evs, size_t n) {
    for (size_t i = 1; i < n; ++i) {
        StampedEvent key = evs[i];
        size_t j = i;
        while (j > 0 && evs[j - 1].ev.offset > key.ev.offset) {
            evs[j] = evs[j - 1];
            --j;
        }
        evs[j] = key;
    }
}

static void dsp_check_pc_wait(DspHost *h) {
    if (!h->pc_waiting) return;
    uint64_t failed = atomic_load_explicit(&h->prog_failed_seq, memory_order_acquire);
    if (h->pc_installed_seq >= h->pc_wait_seq || failed >= h->pc_wait_seq ||
        h->pc_wait_rem_frames == 0) {
        h->pc_waiting = false;
    }
}

size_t dsp_collect_events(DspHost *h, sounds_live_Event *dst, uint64_t block_ts,
                          bool has_ts, uint32_t frames) {
    size_t n = 0;
    uint32_t max_off = frames > 0 ? (frames - 1u) : 0u;
    uint64_t max_ahead_ticks = ns_to_ticks(2000000000ULL); // clamp > 2 s future events

    dsp_check_pc_wait(h);

    // 1. Out-of-band emergency panic / AllNotesOff / drop recovery with exact epoch cutoffs.
    //    Events stamped strictly before `seen_panic` are discarded; NoteOns and pedal CCs
    //    (CC64/CC66/CC67) stamped strictly before `seen_ano` are discarded while NoteOffs
    //    and non-pedal CCs survive.
    uint64_t pe = atomic_load_explicit(&h->panic_epoch, memory_order_acquire);
    uint64_t ae = atomic_load_explicit(&h->ano_epoch, memory_order_acquire);
    uint64_t drops = atomic_load_explicit(&h->midi_drops, memory_order_acquire);
    if (pe > h->seen_panic) {
        h->seen_panic = pe;
        if (ae > h->seen_ano) h->seen_ano = ae;
        h->seen_drops = drops;
        future_prune_stale(h);
        pc_hold_prune_stale(h);
        emit_active_event(h, dst, &n, mk_ev(0, EV_ALL_SOUND_OFF, 0, 0, 0.0f));
    } else if (ae > h->seen_ano || drops != h->seen_drops) {
        if (drops != h->seen_drops && ae == h->seen_ano) {
            ae = atomic_fetch_add_explicit(&h->ano_epoch, 1u, memory_order_acq_rel) + 1u;
        }
        h->seen_ano = ae;
        h->seen_drops = drops;
        future_prune_stale(h);
        pc_hold_prune_stale(h);
        emit_active_event(h, dst, &n, mk_ev(0, EV_ALL_NOTES_OFF, 0, 0, 0.0f));
    }

    // 2. If a Program Change swap has finished (or failed / timed out), drain held events
    //    in exact original FIFO order with monotonically non-decreasing offsets in 0..max_off.
    //    Any overflow stays in pc_hold and drains on the next block before new events.
    uint32_t drain_floor_off = 0;
    if (!h->pc_waiting && h->pc_hold.len > 0) {
        size_t drained = 0;
        while (drained < h->pc_hold.len && n < MAX_BLOCK_EVENTS) {
            StampedEvent se = h->pc_hold.items[drained++];
            if (event_is_stale(h, &se)) continue;
            uint32_t off = se.ev.offset;
            if (off < drain_floor_off) off = drain_floor_off;
            if (off > max_off) off = max_off;
            se.ev.offset = off;
            drain_floor_off = off;
            emit_active_event(h, dst, &n, se.ev);
        }
        size_t rem = h->pc_hold.len - drained;
        if (rem > 0) {
            memmove(&h->pc_hold.items[0], &h->pc_hold.items[drained], rem * sizeof(StampedEvent));
        }
        h->pc_hold.len = rem;
    }

    // 3. Collect due events from the future queue and the 3 SPSC rings into `due`.
    StampedEvent due[MAX_BLOCK_EVENTS];
    size_t ndue = 0;
    size_t budget = (n < MAX_BLOCK_EVENTS) ? (MAX_BLOCK_EVENTS - n) : 0;

    size_t consumed = 0;
    while (consumed < h->future.len && ndue < budget) {
        StampedEvent se = h->future.items[consumed];
        if (event_is_stale(h, &se)) { ++consumed; continue; }
        if (has_ts && se.host_ts > block_ts && frames > 0) {
            uint64_t off = ticks_to_frames(se.host_ts - block_ts, h->sr);
            if (off >= frames) break;
            se.ev.offset = (uint32_t)off;
        } else {
            se.ev.offset = 0;
        }
        due[ndue++] = se;
        ++consumed;
    }
    if (consumed > 0) {
        size_t rem = h->future.len - consumed;
        if (rem > 0) memmove(&h->future.items[0], &h->future.items[consumed], rem * sizeof(StampedEvent));
        h->future.len = rem;
    }

    // Fair per-source drain (quota 80 live events per ring, then round-robin fill up to budget).
    // Stale pre-cutoff items are skipped (bounded by RING_CAP per ring) so a pre-panic flood
    // cannot starve post-panic events sitting behind it.
    SpscRing *rings[3] = { &h->ui_ring, &h->midi_ring, &h->virt_ring };
    bool use_ts[3] = { false, has_ts, has_ts };
    const size_t quota = 80;
    for (int r = 0; r < 3 && ndue < budget; ++r) {
        size_t live = 0, scanned = 0;
        StampedEvent se;
        while (live < quota && scanned < RING_CAP && ndue < budget && ring_pop(rings[r], &se)) {
            ++scanned;
            if (event_is_stale(h, &se)) continue;
            route_event(h, se, due, &ndue, budget, block_ts, use_ts[r], frames, max_ahead_ticks);
            ++live;
        }
    }
    bool progressed = true;
    size_t extra_ops = 0;
    while (progressed && ndue < budget && extra_ops < MAX_BLOCK_EVENTS) {
        progressed = false;
        for (int r = 0; r < 3 && ndue < budget; ++r) {
            StampedEvent se;
            if (ring_pop(rings[r], &se)) {
                progressed = true;
                ++extra_ops;
                if (event_is_stale(h, &se)) continue;
                route_event(h, se, due, &ndue, budget, block_ts, use_ts[r], frames, max_ahead_ticks);
            }
        }
    }

    // 4. Stable offset sort matches PianoEngine order and places same-block Program Changes
    //    before every event at a later offset (or same offset, later arrival).
    if (ndue > 1) sort_stamped_by_offset(due, ndue);

    // 5. Dispatch sorted due events: events prior to a due Program Change go to the active
    //    engine; events after a due Program Change (for a different model) are held in
    //    pc_hold until the replacement engine is swapped in and primed.
    int req_prog = -1;
    uint64_t req_seq = 0;
    uint32_t pc_enter_off = 0;
    bool pc_entered_this_block = false;
    for (size_t i = 0; i < ndue; ++i) {
        StampedEvent se = due[i];
        if (se.ev.kind == EV_HOST_PROG_CHANGE) {
            if (se.ev.data1 >= MODEL_COUNT) continue;
            uint32_t target = (uint32_t)se.ev.data1;
            bool swap_pending = h->pc_waiting ||
                (atomic_load_explicit(&h->pending_handle, memory_order_acquire) != 0);
            if (!swap_pending && target == h->cur_model) continue;
            if (h->pc_waiting && target == h->pc_wait_model) continue;
            uint64_t seq = ++h->pc_seq_gen;
            if (!h->pc_waiting) {
                pc_enter_off = se.ev.offset;
                pc_entered_this_block = true;
            }
            h->pc_waiting = true;
            h->pc_wait_model = target;
            h->pc_wait_seq = seq;
            h->pc_wait_rem_frames = h->sr > 0 ? (h->sr / 2u) : 24000u; // 0.5 s deadline
            req_prog = (int)target;
            req_seq = seq;
            continue;
        }
        if (!h->pc_waiting) {
            if (se.ev.offset < drain_floor_off) se.ev.offset = drain_floor_off;
            emit_active_event(h, dst, &n, se.ev);
        } else {
            if (ev_is_note_off(&se.ev)) {
                uint8_t k = se.ev.data1 & 0x7Fu;
                if (h->old_held[k] > 0u && !pc_hold_has_unreleased_note(&h->pc_hold, k)) {
                    if (se.ev.offset < drain_floor_off) se.ev.offset = drain_floor_off;
                    emit_active_event(h, dst, &n, se.ev);
                    continue;
                }
            }
            if (pc_entered_this_block && se.ev.offset >= pc_enter_off) {
                se.ev.offset -= pc_enter_off;
            }
            if (pc_hold_push(&h->pc_hold, se) != FUTURE_OK) {
                dsp_host_record_drop(h);
            }
        }
    }

    if (req_prog >= 0) {
        atomic_store_explicit(&h->pending_prog, req_prog, memory_order_release);
        atomic_store_explicit(&h->prog_req, (req_seq << 8) | (uint64_t)(req_prog & 0xFF),
                              memory_order_release);
    }
    if (h->pc_waiting) {
        h->pc_wait_rem_frames = (h->pc_wait_rem_frames > frames)
            ? (h->pc_wait_rem_frames - frames) : 0;
    }
    return n;
}

uint64_t dsp_next_block_ts(const DspHost *h, uint64_t now_ticks) {
    uint64_t io_end = atomic_load_explicit(&h->io_end_ts, memory_order_acquire);
    if (io_end != 0 && h->sr > 0) {
        uint64_t avail = audio_ring_avail(&h->audio);
        uint64_t est = io_end + frames_to_ticks(avail, h->sr);
        uint64_t diff = (est > now_ticks) ? (est - now_ticks) : (now_ticks - est);
        if (ticks_to_ns(diff) < 100000000ULL) return est;
    }
    return now_ticks;
}

static void store_peak_max(DspHost *h, float pk) {
    uint32_t bits = 0;
    memcpy(&bits, &pk, sizeof(bits));
    uint32_t cur = (uint32_t)atomic_load_explicit(&h->peak_bits, memory_order_relaxed);
    float cur_f = 0.0f;
    memcpy(&cur_f, &cur, sizeof(cur_f));
    if (pk > cur_f) atomic_store_explicit(&h->peak_bits, bits, memory_order_relaxed);
}

static void dsp_try_swap(DspHost *h) {
    // Faults are permanently latched: never let a pending swap clear or mask fault_code.
    if (h->faulted || atomic_load_explicit(&h->fault_code, memory_order_acquire) != 0) return;
    uint64_t nh = atomic_load_explicit(&h->pending_handle, memory_order_acquire);
    if (nh == 0) return;
    if (h->cur_handle != 0 && !hring_has_space(&h->retired_ring)) return;
    // Tear-free claim of (pending_handle, pending_prog_seq, pending_model): the producer
    // always clears pending_handle to 0 before updating the metadata and destroys any
    // superseded handle only after publishing the replacement (no ABA).
    uint64_t nseq = 0;
    int nmodel = -1;
    for (;;) {
        if (nh == 0) return;
        nseq = atomic_load_explicit(&h->pending_prog_seq, memory_order_acquire);
        nmodel = atomic_load_explicit(&h->pending_model, memory_order_acquire);
        if (atomic_compare_exchange_weak_explicit(&h->pending_handle, &nh, 0,
                                                  memory_order_acq_rel, memory_order_acquire)) {
            break;
        }
    }
    uint64_t old = h->cur_handle;
    h->cur_handle = nh;
    memset(h->old_held, 0, sizeof(h->old_held));
    if (nmodel >= 0 && nmodel < MODEL_COUNT) h->cur_model = (uint32_t)nmodel;
    if (nseq > h->pc_installed_seq) h->pc_installed_seq = nseq;
    if (old != 0) (void)hring_push(&h->retired_ring, old);
    if (!dsp_prime_handle(h, nh)) {
        // Fault is latched; keep nh in cur_handle so dsp_host_stop destroys it after join.
        atomic_fetch_add_explicit(&h->swaps_acked, 1, memory_order_release);
        return;
    }
    if (h->pc_waiting) {
        bool seq_ok = (h->pc_installed_seq >= h->pc_wait_seq);
        bool noop_ok = (nmodel >= 0 && h->cur_model == h->pc_wait_model &&
                        atomic_load_explicit(&h->prog_done_seq, memory_order_acquire) >= h->pc_wait_seq &&
                        atomic_load_explicit(&h->pending_handle, memory_order_acquire) == 0);
        if (seq_ok || noop_ok) h->pc_waiting = false;
    }
    // ~5 ms click-free de-step from old last sample + fade-in of new handle (no double render).
    uint32_t fl = (h->sr * 5u) / 1000u;
    if (fl < 16u) fl = 16u;
    if (fl > 512u) fl = 512u;
    h->fade_from_l = h->last_l;
    h->fade_from_r = h->last_r;
    h->fade_len = fl;
    h->fade_rem = fl;
    atomic_fetch_add_explicit(&h->swaps_acked, 1, memory_order_release);
}

static void dsp_render_block(DspHost *h, uint32_t frames) {
    dsp_try_swap(h);
    uint64_t t0 = mach_absolute_time();
    uint64_t bts = dsp_next_block_ts(h, t0);

    sounds_live_Event evs[MAX_BLOCK_EVENTS];
    size_t nev = dsp_collect_events(h, evs, bts, true, frames);
    float *sl = h->scratch_l;
    float *sr = h->scratch_r;
    float peak = 0.0f;

    if (h->faulted || h->cur_handle == 0 ||
        atomic_load_explicit(&h->fault_code, memory_order_acquire) != 0) {
        h->faulted = h->faulted || (atomic_load_explicit(&h->fault_code, memory_order_relaxed) != 0);
        memset(sl, 0, (size_t)frames * sizeof(float));
        memset(sr, 0, (size_t)frames * sizeof(float));
    } else {
        int32_t rc = bs_piano_process(h->cur_handle, nev ? evs : NULL, nev,
                                      sl, frames, sr, frames, &peak);
        int32_t tc = bs_rt_last_trap_code();
        if (rc != BS_STATUS_OK || tc != 0) {
            memset(sl, 0, (size_t)frames * sizeof(float));
            memset(sr, 0, (size_t)frames * sizeof(float));
            dsp_latch_fault(h, rc, tc);
        } else {
            // Update applied controller snapshot strictly in rendered offset order.
            for (size_t i = 0; i < nev; ++i) applied_ctrl_observe(&h->applied, &evs[i]);
            if (h->fade_rem > 0 && h->fade_len > 0) {
                for (uint32_t i = 0; i < frames && h->fade_rem > 0; ++i) {
                    float w_old = (float)h->fade_rem / (float)h->fade_len;
                    float w_new = 1.0f - w_old;
                    sl[i] = sl[i] * w_new + h->fade_from_l * w_old;
                    sr[i] = sr[i] * w_new + h->fade_from_r * w_old;
                    h->fade_rem--;
                }
            }
            store_peak_max(h, peak);
        }
    }
    if (frames > 0) {
        h->last_l = sl[frames - 1];
        h->last_r = sr[frames - 1];
    }
    (void)audio_ring_push(&h->audio, sl, sr, frames);

    uint64_t dt_ns = ticks_to_ns(mach_absolute_time() - t0);
    uint64_t budget_ns = ((uint64_t)frames * 1000000000ULL) / (uint64_t)h->sr;
    atomic_store_explicit(&h->last_ns, dt_ns, memory_order_relaxed);
    uint64_t prev_max = atomic_load_explicit(&h->max_ns, memory_order_relaxed);
    if (dt_ns > prev_max) atomic_store_explicit(&h->max_ns, dt_ns, memory_order_relaxed);
    if (dt_ns > budget_ns) atomic_fetch_add_explicit(&h->overruns, 1, memory_order_relaxed);
    atomic_fetch_add_explicit(&h->blocks_rendered, 1, memory_order_release);
}

static void *dsp_thread_main(void *arg) {
    DspHost *h = (DspHost *)arg;
    bool pol_ok = set_rt_thread_policy(h->sr, h->block_frames);
    atomic_store_explicit(&h->policy_ok, pol_ok, memory_order_release);

    // Pre-register Blood TLS and run 1 silent warmup block BEFORE signaling ready
    // (and before AudioOutputUnitStart is ever called).
    if (bs_rt_thread_enter() != 0) {
        atomic_store_explicit(&h->ready_ok, false, memory_order_release);
        (void)semaphore_signal(h->ready_sem);
        return NULL;
    }
    float pk = 0.0f;
    int32_t wrc = bs_piano_process(h->cur_handle, NULL, 0,
                                   h->scratch_l, h->block_frames,
                                   h->scratch_r, h->block_frames, &pk);
    int32_t wtc = bs_rt_last_trap_code();
    if (wrc != BS_STATUS_OK || wtc != 0) {
        dsp_latch_fault(h, wrc, wtc);
        atomic_store_explicit(&h->ready_ok, false, memory_order_release);
        bs_rt_thread_leave();
        (void)semaphore_signal(h->ready_sem);
        return NULL;
    }
    // Pre-fill 1 block ahead so IO callback #1 never underruns.
    (void)audio_ring_push(&h->audio, h->scratch_l, h->scratch_r, h->block_frames);

    uint64_t a0 = bs_piano_heap_allocs();
    uint64_t c0 = bs_piano_buffer_copies();
    alloc_watch_begin(0);

    atomic_store_explicit(&h->ready_ok, true, memory_order_release);
    (void)semaphore_signal(h->ready_sem);

    while (!atomic_load_explicit(&h->stop, memory_order_acquire)) {
        dsp_try_swap(h);
        uint32_t hint = (uint32_t)atomic_load_explicit(&h->io_frames_hint, memory_order_relaxed);
        if (hint < h->block_frames) hint = h->block_frames;
        if (hint > MAX_IO_FRAMES) hint = MAX_IO_FRAMES;
        while (!atomic_load_explicit(&h->stop, memory_order_acquire) &&
               audio_ring_avail(&h->audio) < hint &&
               audio_ring_space(&h->audio) >= h->block_frames) {
            dsp_render_block(h, h->block_frames);
        }
        if (atomic_load_explicit(&h->stop, memory_order_acquire)) break;
        kern_return_t kr = semaphore_wait(h->wake_sem);
        if (kr != KERN_SUCCESS && kr != KERN_ABORTED) {
            dsp_latch_fault(h, BS_STATUS_FAULT, (int)kr);
            break;
        }
    }

    h->warm_malloc_calls = alloc_watch_end(0);
    h->warm_heap_delta = bs_piano_heap_allocs() - a0;
    h->warm_copy_delta = bs_piano_buffer_copies() - c0;
    bs_rt_thread_leave();
    return NULL;
}

void dsp_host_init_state(DspHost *h, const Config *cfg, uint32_t sr, uint32_t block_frames) {
    memset(h, 0, sizeof(*h));
    init_timebase();
    ring_init(&h->midi_ring);
    ring_init(&h->virt_ring);
    ring_init(&h->ui_ring);
    hring_init(&h->retired_ring);
    applied_ctrl_init(&h->applied, cfg);
    h->sr = sr;
    h->block_frames = block_frames > 0 ? block_frames : 128u;
    h->cur_model = (cfg && cfg->model < MODEL_COUNT) ? cfg->model : 0u;
    atomic_init(&h->io_frames_hint, h->block_frames);
    atomic_init(&h->pending_prog, -1);
    atomic_init(&h->pending_model, -1);
    h->retry = h->retry_inline;
    h->retry_cap = RETRY_CAP;
}

bool dsp_host_start(DspHost *h, const Config *cfg, uint64_t init_handle,
                    uint32_t sr, uint32_t block_frames) {
    if (!h || init_handle == 0 || sr == 0 || block_frames == 0 || block_frames > MAX_IO_FRAMES) return false;
    dsp_host_init_state(h, cfg, sr, block_frames);
    h->cur_handle = init_handle;
    uint32_t min_ring = block_frames * 4u;
    if (min_ring < 4096u) min_ring = 4096u;
    if (!audio_ring_init(&h->audio, min_ring)) return false;
    h->scratch_l = (float *)calloc(block_frames, sizeof(float));
    h->scratch_r = (float *)calloc(block_frames, sizeof(float));
    if (!h->scratch_l || !h->scratch_r) goto fail;
    if (semaphore_create(mach_task_self(), &h->wake_sem, SYNC_POLICY_FIFO, 0) != KERN_SUCCESS) goto fail;
    if (semaphore_create(mach_task_self(), &h->ready_sem, SYNC_POLICY_FIFO, 0) != KERN_SUCCESS) {
        (void)semaphore_destroy(mach_task_self(), h->wake_sem);
        goto fail;
    }
    if (pthread_create(&h->thread, NULL, dsp_thread_main, h) != 0) {
        (void)semaphore_destroy(mach_task_self(), h->wake_sem);
        (void)semaphore_destroy(mach_task_self(), h->ready_sem);
        goto fail;
    }
    h->started = true;
    kern_return_t wkr;
    do {
        wkr = semaphore_wait(h->ready_sem);
    } while (wkr == KERN_ABORTED);
    if (wkr != KERN_SUCCESS || !atomic_load_explicit(&h->ready_ok, memory_order_acquire)) {
        atomic_store_explicit(&h->stop, true, memory_order_release);
        (void)semaphore_signal(h->wake_sem);
        (void)pthread_join(h->thread, NULL);
        h->started = false;
        (void)semaphore_destroy(mach_task_self(), h->wake_sem);
        (void)semaphore_destroy(mach_task_self(), h->ready_sem);
        goto fail;
    }
    return true;
fail:
    free(h->scratch_l); free(h->scratch_r);
    h->scratch_l = NULL; h->scratch_r = NULL;
    audio_ring_free_mem(&h->audio);
    return false;
}

static bool retry_push(DspHost *h, uint64_t handle) {
    if (h->retry_len >= h->retry_cap) {
        size_t next_cap = h->retry_cap ? (h->retry_cap * 2u) : RETRY_CAP;
        uint64_t *nb = NULL;
        if (h->retry == h->retry_inline) {
            nb = (uint64_t *)malloc(next_cap * sizeof(uint64_t));
            if (nb && h->retry_len > 0) memcpy(nb, h->retry_inline, h->retry_len * sizeof(uint64_t));
        } else {
            nb = (uint64_t *)realloc(h->retry, next_cap * sizeof(uint64_t));
        }
        if (!nb) return false;
        h->retry = nb;
        h->retry_cap = next_cap;
    }
    h->retry[h->retry_len++] = handle;
    return true;
}

static void destroy_or_retry(DspHost *h, uint64_t handle) {
    if (handle == 0) return;
    int32_t rc = bs_piano_destroy(handle);
    if (rc == BS_STATUS_OK) {
        h->destroyed_count++;
    } else if (rc == BS_STATUS_BUSY) {
        if (!retry_push(h, handle)) {
            h->destroy_errors++;
            h->unreleased_count++;
        }
    } else {
        h->destroy_errors++;
    }
}

void dsp_host_reap(DspHost *h) {
    size_t keep = 0;
    for (size_t i = 0; i < h->retry_len; ++i) {
        int32_t rc = bs_piano_destroy(h->retry[i]);
        if (rc == BS_STATUS_OK) h->destroyed_count++;
        else if (rc == BS_STATUS_BUSY) h->retry[keep++] = h->retry[i];
        else h->destroy_errors++;
    }
    h->retry_len = keep;
    uint64_t old = 0;
    while (hring_pop(&h->retired_ring, &old)) destroy_or_retry(h, old);
}

static void advance_atomic_max_u64(atomic_uint_fast64_t *dst, uint64_t val) {
    uint64_t cur = atomic_load_explicit(dst, memory_order_relaxed);
    while (val > cur && !atomic_compare_exchange_weak_explicit(
               dst, &cur, val, memory_order_release, memory_order_relaxed)) {
    }
}

void dsp_host_swap_prog(DspHost *h, uint64_t new_handle, int model, uint64_t prog_seq) {
    if (!h || new_handle == 0) return;
    dsp_host_reap(h);
    // Withdraw any un-consumed pending handle before updating its paired metadata so the
    // DSP thread can never pair an older handle with a newer prog_seq/model.
    uint64_t superseded = atomic_exchange_explicit(&h->pending_handle, 0, memory_order_acq_rel);
    uint64_t eff_seq = prog_seq;
    if (superseded != 0) {
        uint64_t prev_seq = atomic_load_explicit(&h->pending_prog_seq, memory_order_relaxed);
        if (prev_seq > eff_seq) eff_seq = prev_seq;
    }
    atomic_store_explicit(&h->pending_prog_seq, eff_seq, memory_order_release);
    atomic_store_explicit(&h->pending_model, (model >= 0 && model < MODEL_COUNT) ? model : -1,
                          memory_order_release);
    atomic_store_explicit(&h->pending_handle, new_handle, memory_order_release);
    if (eff_seq > 0) advance_atomic_max_u64(&h->prog_done_seq, eff_seq);
    if (superseded != 0) destroy_or_retry(h, superseded);
    if (h->started) (void)semaphore_signal(h->wake_sem);
}

void dsp_host_swap(DspHost *h, uint64_t new_handle) {
    dsp_host_swap_prog(h, new_handle, -1, 0);
}

bool dsp_host_take_prog(DspHost *h, uint32_t *model_out, uint64_t *seq_out) {
    if (!h) return false;
    uint64_t req = atomic_exchange_explicit(&h->prog_req, 0, memory_order_acq_rel);
    if (req == 0) return false;
    (void)atomic_exchange_explicit(&h->pending_prog, -1, memory_order_relaxed);
    if (model_out) *model_out = (uint32_t)(req & 0xFFu);
    if (seq_out) *seq_out = req >> 8;
    return true;
}

void dsp_host_prog_fail(DspHost *h, uint64_t prog_seq) {
    if (!h || prog_seq == 0) return;
    advance_atomic_max_u64(&h->prog_failed_seq, prog_seq);
    advance_atomic_max_u64(&h->prog_done_seq, prog_seq);
    if (h->started) (void)semaphore_signal(h->wake_sem);
}

void dsp_host_prog_noop(DspHost *h, uint64_t prog_seq) {
    if (!h || prog_seq == 0) return;
    // If a swap for the target model is already queued in pending_handle, attach prog_seq
    // to it so the DSP thread keeps holding until that handle is actually installed.
    uint64_t pend = atomic_exchange_explicit(&h->pending_handle, 0, memory_order_acq_rel);
    if (pend != 0) {
        uint64_t prev = atomic_load_explicit(&h->pending_prog_seq, memory_order_relaxed);
        if (prog_seq > prev) {
            atomic_store_explicit(&h->pending_prog_seq, prog_seq, memory_order_release);
        }
        advance_atomic_max_u64(&h->prog_done_seq, prog_seq);
        atomic_store_explicit(&h->pending_handle, pend, memory_order_release);
        if (h->started) (void)semaphore_signal(h->wake_sem);
    } else {
        dsp_host_prog_fail(h, prog_seq);
    }
}

void dsp_host_panic(DspHost *h) {
    atomic_fetch_add_explicit(&h->panic_epoch, 1u, memory_order_acq_rel);
    if (h->started) (void)semaphore_signal(h->wake_sem);
}

void dsp_host_all_notes_off(DspHost *h) {
    atomic_fetch_add_explicit(&h->ano_epoch, 1u, memory_order_acq_rel);
    if (h->started) (void)semaphore_signal(h->wake_sem);
}

void dsp_host_stop(DspHost *h) {
    if (!h) return;
    if (h->started) {
        atomic_store_explicit(&h->stop, true, memory_order_release);
        (void)semaphore_signal(h->wake_sem);
        (void)pthread_join(h->thread, NULL);
        h->started = false;
        (void)semaphore_destroy(mach_task_self(), h->wake_sem);
        (void)semaphore_destroy(mach_task_self(), h->ready_sem);
    }
    uint64_t pend = atomic_exchange_explicit(&h->pending_handle, 0, memory_order_acq_rel);
    if (pend != 0) destroy_or_retry(h, pend);
    if (h->cur_handle != 0) {
        destroy_or_retry(h, h->cur_handle);
        h->cur_handle = 0;
    }
    dsp_host_reap(h);
    for (int pass = 0; pass < 16 && h->retry_len > 0; ++pass) {
        usleep(500);
        dsp_host_reap(h);
    }
    if (h->retry_len > 0) {
        h->unreleased_count += h->retry_len;
        fprintf(stderr, "blood-piano: warning: %zu engine handle(s) remained STATUS_BUSY at shutdown\n",
                h->retry_len);
    }
    if (h->retry && h->retry != h->retry_inline) {
        free(h->retry);
        h->retry = h->retry_inline;
        h->retry_cap = RETRY_CAP;
    }
    free(h->scratch_l); free(h->scratch_r);
    h->scratch_l = NULL; h->scratch_r = NULL;
    audio_ring_free_mem(&h->audio);
}

// CoreAudio IO callback: NEVER enters Blood, NEVER allocates, NEVER locks.
OSStatus io_render_cb(void *inRefCon, AudioUnitRenderActionFlags *ioActionFlags,
                      const AudioTimeStamp *inTimeStamp, UInt32 inBusNumber,
                      UInt32 inNumberFrames, AudioBufferList *ioData) {
    (void)inBusNumber;
    if (!ioData) {
        if (ioActionFlags) *ioActionFlags |= kAudioUnitRenderAction_OutputIsSilence;
        return noErr;
    }
    size_t need_bytes = (size_t)inNumberFrames * sizeof(float);
    bool valid = (inRefCon != NULL) && (ioData->mNumberBuffers >= 2) &&
                 (ioData->mBuffers[0].mData != NULL) && (ioData->mBuffers[1].mData != NULL) &&
                 (ioData->mBuffers[0].mDataByteSize >= need_bytes) &&
                 (ioData->mBuffers[1].mDataByteSize >= need_bytes);
    if (!valid) {
        for (UInt32 b = 0; b < ioData->mNumberBuffers; ++b) {
            if (ioData->mBuffers[b].mData && ioData->mBuffers[b].mDataByteSize > 0) {
                memset(ioData->mBuffers[b].mData, 0, ioData->mBuffers[b].mDataByteSize);
            }
        }
        if (ioActionFlags) *ioActionFlags |= kAudioUnitRenderAction_OutputIsSilence;
        return noErr;
    }
    DspHost *h = (DspHost *)inRefCon;
    if (inNumberFrames > 0) {
        atomic_store_explicit(&h->io_frames_hint, inNumberFrames, memory_order_relaxed);
    }
    float *out_l = (float *)ioData->mBuffers[0].mData;
    float *out_r = (float *)ioData->mBuffers[1].mData;
    uint32_t got = audio_ring_pop(&h->audio, out_l, out_r, inNumberFrames);
    // Publish the END timestamp of the consumed slice AFTER popping so the DSP worker
    // computes its next block start as `io_end_ts + remaining_frames`.
    if (inTimeStamp && (inTimeStamp->mFlags & kAudioTimeStampHostTimeValid) != 0) {
        uint64_t end_ts = inTimeStamp->mHostTime + frames_to_ticks(inNumberFrames, h->sr);
        atomic_store_explicit(&h->io_end_ts, end_ts, memory_order_release);
    }
    if (got < inNumberFrames) {
        size_t rem = (size_t)(inNumberFrames - got) * sizeof(float);
        memset(out_l + got, 0, rem);
        memset(out_r + got, 0, rem);
        atomic_fetch_add_explicit(&h->underruns, 1, memory_order_relaxed);
        if (got == 0 && ioActionFlags) *ioActionFlags |= kAudioUnitRenderAction_OutputIsSilence;
    }
    if (h->started) (void)semaphore_signal(h->wake_sem);
    return noErr;
}
