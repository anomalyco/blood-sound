// ring.h: shared types, lock-free SPSC rings, future-event queue, and DspHost API
// for blood-piano (macOS CoreAudio/CoreMIDI host for sounds.live).
#ifndef BLOOD_PIANO_RING_H
#define BLOOD_PIANO_RING_H

#include "dsp_host.h"

#include <mach/mach.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint64_t host_ts;
    uint64_t panic_epoch;
    uint64_t ano_epoch;
    sounds_live_Event ev;
} StampedEvent;

static inline sounds_live_Event mk_ev(uint32_t off, uint8_t kind, uint8_t d1, uint8_t d2, float val) {
    sounds_live_Event e = { off, kind, d1, d2, 0, val };
    return e;
}

static inline sounds_live_Event mk_ev_f(uint32_t off, uint8_t kind, uint8_t d1, float val) {
    sounds_live_Event e = { off, kind, d1, 0, EV_FLAG_FLOAT, val };
    return e;
}

static inline bool ev_is_note_on(const sounds_live_Event *e) {
    if (e->kind != EV_NOTE_ON) return false;
    if ((e->flags & EV_FLAG_FLOAT) != 0u) return e->value > 0.0f;
    return e->data2 > 0u;
}

static inline bool ev_is_note_off(const sounds_live_Event *e) {
    if (e->kind == EV_NOTE_OFF) return true;
    if (e->kind == EV_NOTE_ON) return !ev_is_note_on(e);
    return false;
}

static inline bool ev_is_pedal_cc(const sounds_live_Event *e) {
    return e->kind == EV_CC && (e->data1 == 64u || e->data1 == 66u || e->data1 == 67u);
}

static inline bool ev_is_priority(const sounds_live_Event *e) {
    if (e->kind == EV_NOTE_OFF || e->kind == EV_ALL_NOTES_OFF || e->kind == EV_ALL_SOUND_OFF) return true;
    if (e->kind == EV_NOTE_ON) return !ev_is_note_on(e);
    if (ev_is_pedal_cc(e) || (e->kind == EV_CC && (e->data1 == 120u || e->data1 == 123u))) return true;
    return false;
}

// Single-producer, single-consumer event ring (one ring per source: CoreMIDI input,
// virtual destination, UI/TTY). A non-blocking atomic_flag guard also rejects
// unexpected concurrent producer calls cleanly instead of corrupting `head`.
// The last RING_PRIO_RESERVE slots are reserved for releases, pedals, and panic.
typedef struct {
    _Alignas(64) atomic_uint_fast32_t head;
    _Alignas(64) atomic_uint_fast32_t tail;
    _Alignas(64) atomic_flag prod_busy;
    StampedEvent slots[RING_CAP];
} SpscRing;

static inline void ring_init(SpscRing *r) {
    atomic_init(&r->head, 0);
    atomic_init(&r->tail, 0);
    atomic_flag_clear(&r->prod_busy);
}

static inline bool ring_push_ep(SpscRing *r, uint64_t host_ts, uint64_t panic_ep,
                                uint64_t ano_ep, sounds_live_Event ev) {
    if (atomic_flag_test_and_set_explicit(&r->prod_busy, memory_order_acquire)) return false;
    uint32_t h = (uint32_t)atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_acquire);
    uint32_t used = (h - t) & 0xFFFFFFFFu;
    uint32_t limit = ev_is_priority(&ev) ? RING_CAP : (RING_CAP - RING_PRIO_RESERVE);
    bool ok = false;
    if (used < limit) {
        StampedEvent *s = &r->slots[h & RING_MASK];
        s->host_ts = host_ts;
        s->panic_epoch = panic_ep;
        s->ano_epoch = ano_ep;
        s->ev = ev;
        atomic_store_explicit(&r->head, h + 1u, memory_order_release);
        ok = true;
    }
    atomic_flag_clear_explicit(&r->prod_busy, memory_order_release);
    return ok;
}

static inline bool ring_pop(SpscRing *r, StampedEvent *out) {
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_relaxed);
    uint32_t h = (uint32_t)atomic_load_explicit(&r->head, memory_order_acquire);
    if (t == h) return false;
    *out = r->slots[t & RING_MASK];
    atomic_store_explicit(&r->tail, t + 1u, memory_order_release);
    return true;
}

// Lock-free SPSC planar stereo audio ring (producer: owned DSP thread, consumer: CoreAudio IO).
typedef struct {
    _Alignas(64) atomic_uint_fast32_t head;
    _Alignas(64) atomic_uint_fast32_t tail;
    uint32_t cap;
    uint32_t mask;
    float *l;
    float *r;
} AudioRing;

static inline uint32_t next_pow2_u32(uint32_t v) {
    uint32_t p = 1u;
    while (p < v && p < (1u << 24)) p <<= 1u;
    return p;
}

static inline bool audio_ring_init(AudioRing *a, uint32_t min_frames) {
    uint32_t cap = next_pow2_u32(min_frames < 4096u ? 4096u : min_frames);
    a->l = (float *)calloc(cap, sizeof(float));
    a->r = (float *)calloc(cap, sizeof(float));
    if (!a->l || !a->r) {
        free(a->l); free(a->r); a->l = NULL; a->r = NULL;
        return false;
    }
    a->cap = cap;
    a->mask = cap - 1u;
    atomic_init(&a->head, 0);
    atomic_init(&a->tail, 0);
    return true;
}

static inline void audio_ring_free_mem(AudioRing *a) {
    free(a->l); free(a->r);
    a->l = NULL; a->r = NULL; a->cap = 0; a->mask = 0;
}

static inline uint32_t audio_ring_avail(const AudioRing *a) {
    uint32_t h = (uint32_t)atomic_load_explicit(&a->head, memory_order_acquire);
    uint32_t t = (uint32_t)atomic_load_explicit(&a->tail, memory_order_acquire);
    return (h - t) & 0xFFFFFFFFu;
}

static inline uint32_t audio_ring_space(const AudioRing *a) {
    return a->cap - audio_ring_avail(a);
}

static inline bool audio_ring_push(AudioRing *a, const float *sl, const float *sr, uint32_t n) {
    uint32_t h = (uint32_t)atomic_load_explicit(&a->head, memory_order_relaxed);
    uint32_t t = (uint32_t)atomic_load_explicit(&a->tail, memory_order_acquire);
    if (a->cap - ((h - t) & 0xFFFFFFFFu) < n) return false;
    uint32_t idx = h & a->mask;
    uint32_t first = (a->cap - idx < n) ? (a->cap - idx) : n;
    memcpy(a->l + idx, sl, (size_t)first * sizeof(float));
    memcpy(a->r + idx, sr, (size_t)first * sizeof(float));
    if (n > first) {
        uint32_t rem = n - first;
        memcpy(a->l, sl + first, (size_t)rem * sizeof(float));
        memcpy(a->r, sr + first, (size_t)rem * sizeof(float));
    }
    atomic_store_explicit(&a->head, h + n, memory_order_release);
    return true;
}

static inline uint32_t audio_ring_pop(AudioRing *a, float *dl, float *dr, uint32_t n) {
    uint32_t t = (uint32_t)atomic_load_explicit(&a->tail, memory_order_relaxed);
    uint32_t h = (uint32_t)atomic_load_explicit(&a->head, memory_order_acquire);
    uint32_t avail = (h - t) & 0xFFFFFFFFu;
    uint32_t take = (avail < n) ? avail : n;
    if (take == 0) return 0;
    uint32_t idx = t & a->mask;
    uint32_t first = (a->cap - idx < take) ? (a->cap - idx) : take;
    memcpy(dl, a->l + idx, (size_t)first * sizeof(float));
    memcpy(dr, a->r + idx, (size_t)first * sizeof(float));
    if (take > first) {
        uint32_t rem = take - first;
        memcpy(dl + first, a->l, (size_t)rem * sizeof(float));
        memcpy(dr + first, a->r, (size_t)rem * sizeof(float));
    }
    atomic_store_explicit(&a->tail, t + take, memory_order_release);
    return take;
}

// Lock-free SPSC ring of retired engine handles (producer: DSP thread, consumer: main thread).
typedef struct {
    _Alignas(64) atomic_uint_fast32_t head;
    _Alignas(64) atomic_uint_fast32_t tail;
    uint64_t slots[RETIRED_CAP];
} HandleRing;

static inline void hring_init(HandleRing *r) {
    atomic_init(&r->head, 0);
    atomic_init(&r->tail, 0);
}

static inline bool hring_has_space(const HandleRing *r) {
    uint32_t h = (uint32_t)atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_acquire);
    return ((h - t) & 0xFFFFFFFFu) < RETIRED_CAP;
}

static inline bool hring_push(HandleRing *r, uint64_t v) {
    uint32_t h = (uint32_t)atomic_load_explicit(&r->head, memory_order_relaxed);
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_acquire);
    if (((h - t) & 0xFFFFFFFFu) >= RETIRED_CAP) return false;
    r->slots[h & RETIRED_MASK] = v;
    atomic_store_explicit(&r->head, h + 1u, memory_order_release);
    return true;
}

static inline bool hring_pop(HandleRing *r, uint64_t *out) {
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_relaxed);
    uint32_t h = (uint32_t)atomic_load_explicit(&r->head, memory_order_acquire);
    if (t == h) return false;
    *out = r->slots[t & RETIRED_MASK];
    atomic_store_explicit(&r->tail, t + 1u, memory_order_release);
    return true;
}

// Fixed-size timestamp-ordered pending buffer (owned exclusively by the DSP thread).
typedef struct {
    StampedEvent items[FUTURE_CAP];
    size_t len;
} FutureQueue;

// Fixed-size FIFO buffer holding due events that arrive after a pending Program Change
// until the replacement engine is installed (or fails / times out). DSP-thread-private.
typedef struct {
    StampedEvent items[PC_HOLD_CAP];
    size_t len;
} PcHoldQueue;

// DSP-thread-private snapshot of controller state actually applied to the active engine
// (updated only when due events are rendered, never at MIDI receipt). Primed onto newly
// swapped handles via a 0-frame, 0-allocation bs_piano_process call at the swap boundary.
typedef struct {
    float cc7;    // 0..1, init 1.0
    float cc64;   // 0..1, init 0.0
    float cc67;   // 0..1, init 0.0
    float cc1;    // < 0 = untouched, else 0..1
    float cc74;   // < 0 = untouched, else 0..1
    float gain_db;
    float vel_gamma;
    bool room_mix_set;
    float room_mix;
    bool knob_set[KNOB_COUNT];
    float knob_val[KNOB_COUNT];
} AppliedCtrl;

// Owned, pre-registered real-time DSP worker + lock-free IO bridge.
// Contains 64-byte-aligned rings: ALWAYS allocate with dsp_host_alloc() and release with free().
struct DspHost {
    SpscRing midi_ring;
    SpscRing virt_ring;
    SpscRing ui_ring;
    AudioRing audio;
    HandleRing retired_ring;

    atomic_uint_fast64_t pending_handle;
    atomic_uint_fast64_t pending_prog_seq; // paired with pending_handle (written while handle == 0)
    atomic_int pending_model;              // paired with pending_handle (-1 = leave cur_model)
    atomic_uint_fast64_t panic_epoch;
    atomic_uint_fast64_t ano_epoch;
    atomic_uint_fast64_t midi_drops;
    atomic_int pending_prog;               // -1 = none, else latest due MIDI Program Change 0..MODEL_COUNT-1
    atomic_uint_fast64_t prog_req;         // 0 = none, else (seq << 8) | (model & 0xff)
    atomic_uint_fast64_t prog_done_seq;    // latest seq published or failed by main thread
    atomic_uint_fast64_t prog_failed_seq;  // latest seq resolved without a swap (failure or no-op)
    atomic_uint_fast64_t underruns;
    atomic_uint_fast64_t last_ns;
    atomic_uint_fast64_t max_ns;
    atomic_uint_fast64_t overruns;
    atomic_uint_fast64_t errors;
    atomic_uint_fast64_t blocks_rendered;
    atomic_uint_fast64_t swaps_acked;
    atomic_uint_fast32_t peak_bits;
    atomic_uint_fast32_t io_frames_hint;
    atomic_uint_fast64_t io_end_ts; // host time at the END of the most recently popped IO slice
    atomic_int fault_code;          // permanently latched on first non-zero fault
    atomic_int fault_trap;
    atomic_bool stop;
    atomic_bool ready_ok;
    atomic_bool policy_ok;

    semaphore_t wake_sem;
    semaphore_t ready_sem;
    pthread_t thread;
    bool started;
    uint32_t sr;
    uint32_t block_frames;

    // DSP-thread-private state (only touched by main before start / after join).
    uint64_t cur_handle;
    uint32_t cur_model;
    bool faulted;
    bool pc_waiting;
    uint32_t pc_wait_model;
    uint64_t pc_seq_gen;
    uint64_t pc_wait_seq;
    uint64_t pc_wait_rem_frames;
    uint64_t pc_installed_seq;
    AppliedCtrl applied;
    FutureQueue future;
    PcHoldQueue pc_hold;
    uint8_t old_held[128];
    float *scratch_l;
    float *scratch_r;
    float last_l;
    float last_r;
    float fade_from_l;
    float fade_from_r;
    uint32_t fade_rem;
    uint32_t fade_len;
    uint64_t seen_panic;
    uint64_t seen_ano;
    uint64_t seen_drops;
    uint64_t warm_heap_delta;
    uint64_t warm_copy_delta;
    uint64_t warm_malloc_calls;

    // Main-thread-private growable retry list for STATUS_BUSY handle drops.
    uint64_t retry_inline[RETRY_CAP];
    uint64_t *retry;
    size_t retry_len;
    size_t retry_cap;
    uint64_t destroyed_count;
    uint64_t destroy_errors;
    uint64_t unreleased_count;
};

// Wait-free epoch-tagged push onto one of `h`'s SPSC event rings.
static inline bool dsp_host_push(DspHost *h, SpscRing *r, uint64_t host_ts, sounds_live_Event ev) {
    uint64_t pe = atomic_load_explicit(&h->panic_epoch, memory_order_acquire);
    uint64_t ae = atomic_load_explicit(&h->ano_epoch, memory_order_acquire);
    return ring_push_ep(r, host_ts, pe, ae, ev);
}

// Records a dropped MIDI/control event and advances ano_epoch so pre-drop queued NoteOns
// and pedal CCs (CC64/CC66/CC67) are discarded when the DSP thread emits AllNotesOff recovery.
static inline void dsp_host_record_drop(DspHost *h) {
    atomic_fetch_add_explicit(&h->ano_epoch, 1u, memory_order_acq_rel);
    atomic_fetch_add_explicit(&h->midi_drops, 1u, memory_order_release);
}

// Optional lock-free, TLS-free per-thread allocation watch slots used by --selftest
// (slot 0 = DSP/RT worker, slot 1 = simulated IO thread / caller).
extern atomic_uintptr_t g_alloc_watch_tid[2];
extern atomic_uint_fast64_t g_alloc_watch_calls[2];
void alloc_watch_begin(int slot);
uint64_t alloc_watch_end(int slot);

// CLI parsing (cli.c) & silent modes (selftest.c, bench.c).
void print_usage(void);
bool parse_args(int argc, char **argv, Config *cfg, FILE *err);
int cmd_selftest(void);
int cmd_bench(void);
int cmd_render_wav(const Config *cfg);

#ifdef __cplusplus
}
#endif

#endif // BLOOD_PIANO_RING_H
