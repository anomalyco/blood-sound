// bridge.c: owns the DspHost, CoreAudio output, and CoreMIDI input for Blood Piano.app.
//
// Threads
//   UI        calls bp_*; takes `mu` for a moment, never waits on a device.
//   control   opens and closes CoreAudio, builds and retires engines (the DspHost "main" role).
//   MIDI      CoreMIDI callbacks: atomics and SPSC pushes only, no locks and no allocation.
//   IO        CoreAudio callback: pops the DspHost ring and measures peaks.
//   DSP       the DspHost worker, unchanged.
//
// Notes across a start
//   Until `live` is published, notes wait in `pre`. Only the control thread reads `pre`. It empties
//   it into the new engine and publishes `live` under `mu`, so a UI note lands on one side or the
//   other. A MIDI callback cannot lock, so one of its notes may still slip into `pre` in between:
//   its thread then keeps queuing there until the control thread has forwarded the lot.
//   Every note goes through key_due(), which never lets a key's events change order.

#include "host_common.h"

#include "bridge.h"

#include <Block.h>
#include <dispatch/dispatch.h>
#include <errno.h>
#include <math.h>
#include <unistd.h>

enum { SRC_UI = 0, SRC_MIDI = 1, SRC_VIRT = 2, SRC_COUNT = 3, PRE_MAX = 256, LATE_MAX = 256, SIM_MAX = 512 };

static const uint8_t k_pedal_cc[BP_PEDALS] = { 67, 66, 64 };

// When one source's keys reach the engine, in host ticks.
typedef struct {
    uint64_t epoch;       // the `epoch` these times belong to; a newer one starts over
    uint64_t lag[128];    // how late the key's current strike plays, owed to its release as well
    uint64_t strike[128]; // when that strike plays
    uint64_t last[128];   // when the key's latest event does
} KeyClock;

struct BpEngine {
    // Notes played before the engine is live. See "Notes across a start" above.
    SpscRing pre[SRC_COUNT];
    // Owned by the control thread until `live` is published, then by the UI (under `mu`) for SRC_UI
    // and by whichever side `pre` leaves in charge for the MIDI sources.
    KeyClock clock[SRC_COUNT];

    atomic_uintptr_t live; // DspHost * once audio is running
    atomic_int inflight;   // senders currently using `live`
    atomic_int state;      // written under `mu`
    // Bumped whenever waiting notes are disowned: panic, stop, failed start, change of engine.
    atomic_uint_fast64_t epoch;

    atomic_uchar midi_vel[128];
    atomic_uchar midi_hits[128];
    // Packed (seq << 32) | f2u(value) so flush_pre() and forward_stragglers() never replay a superseded pedal CC.
    atomic_uint_fast64_t pedal_state[BP_PEDALS];
    atomic_uint_fast32_t midi_activity;
    atomic_uint_fast32_t mod_bits, bright_bits, mod_seq, bright_seq;
    atomic_int program;
    atomic_uint_fast32_t program_seq;
    atomic_uint_fast32_t silence_seq;
    atomic_bool midi_wake;
    atomic_uint_fast32_t peak_l, peak_r;
    atomic_uint_fast32_t live_sr, live_buf, device_ms_bits;
    atomic_uint_fast32_t swaps;
    atomic_bool device_changed;
    atomic_bool counting; // our malloc hook is installed

    // Guarded by `mu`.
    pthread_mutex_t mu;
    pthread_cond_t cv;
    BpSettings want;
    float want_knobs[KNOB_COUNT];
    char want_uid[192];
    uint32_t want_buffer;
    bool want_on, want_swap, want_restart, quit;
    bool closing;       // the control thread is taking an engine down
    uint64_t start_gen; // counts bp_start() calls, so one made while a start is failing is not lost
    char device_name[128];
    char error[160];
    BpRunStats stats;
    bool sim; // written by the UI thread, which may therefore read it without the lock
    uint32_t sim_sr, sim_buf;
    uint8_t handoff[8][3];
    uint32_t handoff_n;
    StampedEvent late[LATE_MAX]; // UI notes whose time has not come; `host_ts` is when it does
    uint32_t late_n;

    // Control thread only.
    pthread_t ctl;
    DspHost *host;
    AudioUnit unit;
    AudioDeviceID dev;
    Config cfg; // what the current engine was built from
    uint32_t sr, buf;
    uint64_t seed, acked;
    uint32_t pedal_flushed[BP_PEDALS];
    bool blood; // this thread is registered with the engine's runtime
    bool watching_system, watching_device;
    bool fell_back; // the chosen output is missing, so the default one stands in

    // Fixed after creation.
    bool silent;
    dispatch_queue_t hal;
    AudioObjectPropertyListenerBlock on_change;

    // UI thread only.
    MIDIClientRef midi_client;
    MIDIPortRef midi_port;
    MIDIEndpointRef midi_dest;
    int32_t midi_pick;
    MIDIEndpointRef midi_eps[MAX_MIDI_SRCS];
    MIDIUniqueID midi_uids[MAX_MIDI_SRCS];
    uint32_t midi_count;
    atomic_bool midi_rescan;
};

static atomic_int g_engines;

static inline uint32_t f2u(float f) { uint32_t u; memcpy(&u, &f, sizeof(u)); return u; }
static inline float u2f(uint32_t u) { float f; memcpy(&f, &u, sizeof(f)); return f; }

// ---------- event routing (UI and MIDI threads) ----------

static bool is_note(const sounds_live_Event *ev) { return ev->kind == EV_NOTE_ON || ev->kind == EV_NOTE_OFF; }

static uint64_t note_epoch(BpEngine *e) { return atomic_load_explicit(&e->epoch, memory_order_seq_cst); }
static void disown_notes(BpEngine *e) { atomic_fetch_add_explicit(&e->epoch, 1, memory_order_seq_cst); }

static SpscRing *ring_of(DspHost *h, int src) {
    return src == SRC_UI ? &h->ui_ring : (src == SRC_MIDI ? &h->midi_ring : &h->virt_ring);
}

// Producer side: true once the control thread has forwarded everything this source queued.
static bool ring_is_empty(SpscRing *r) {
    return atomic_load_explicit(&r->head, memory_order_relaxed) == atomic_load_explicit(&r->tail, memory_order_acquire);
}

// Consumer side of ring_pop() in two steps, so an event can be delivered before its slot is freed.
static bool ring_front(SpscRing *r, StampedEvent *out) {
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_relaxed);
    if (t == (uint32_t)atomic_load_explicit(&r->head, memory_order_acquire)) return false;
    *out = r->slots[t & RING_MASK];
    return true;
}

static void ring_advance(SpscRing *r) {
    uint32_t t = (uint32_t)atomic_load_explicit(&r->tail, memory_order_relaxed);
    atomic_store_explicit(&r->tail, t + 1u, memory_order_release);
}

// An event could not be delivered, and it may have been a release. Let every note go, waiting or
// sounding, rather than leave one held for good.
static void give_up_notes(BpEngine *e, DspHost *h) {
    disown_notes(e);
    if (h) dsp_host_record_drop(h);
}

// Delivers an event queued under `se->panic_epoch`, unless its notes have been disowned since. The
// engine's own cutoffs are read first and silence_host() moves them last, so a panic that lands
// between the check and the push still catches the event.
static void deliver(BpEngine *e, DspHost *h, SpscRing *r, const StampedEvent *se, uint64_t ts) {
    uint64_t panic = atomic_load_explicit(&h->panic_epoch, memory_order_seq_cst);
    uint64_t ano = atomic_load_explicit(&h->ano_epoch, memory_order_seq_cst);
    if (se->panic_epoch != note_epoch(e)) return;
    if (!ring_push_ep(r, ts, panic, ano, se->ev)) give_up_notes(e, h);
}

// When a note event stamped `ts` reaches the engine. A strike plays `lag` late and its release is
// just as late, so the note keeps its length. Nothing plays before the key's previous event, so a
// release can never overtake its own strike.
static uint64_t key_due(KeyClock *c, uint64_t epoch, const sounds_live_Event *ev, uint64_t ts, uint64_t lag) {
    if (c->epoch != epoch) {
        memset(c, 0, sizeof(*c));
        c->epoch = epoch;
    }
    uint8_t k = ev->data1 & 0x7Fu;
    bool on = ev_is_note_on(ev);
    uint64_t due = ts + (on ? lag : c->lag[k]);
    // Leave 200 ms below the DSP thread's 2 s clamp so block-timestamp jitter cannot reorder a release ahead of its strike.
    uint64_t far = mach_absolute_time() + ns_to_ticks(1800000000ULL);
    if (due > far) due = far;
    if (due < c->last[k]) due = c->last[k];
    if (on) {
        c->lag[k] = due > ts ? due - ts : 0;
        c->strike[k] = due;
    }
    c->last[k] = due;
    return due;
}

static DspHost *acquire_host(BpEngine *e) {
    atomic_fetch_add_explicit(&e->inflight, 1, memory_order_seq_cst);
    return (DspHost *)atomic_load_explicit(&e->live, memory_order_seq_cst);
}

static void release_host(BpEngine *e) {
    atomic_fetch_sub_explicit(&e->inflight, 1, memory_order_seq_cst);
}

static int pedal_index(uint8_t cc) {
    for (int p = 0; p < BP_PEDALS; ++p) if (k_pedal_cc[p] == cc) return p;
    return -1;
}

static uint32_t set_pedal(BpEngine *e, int p, float v) {
    uint64_t bits = (uint64_t)f2u(v);
    uint64_t cur = atomic_load_explicit(&e->pedal_state[p], memory_order_relaxed);
    for (;;) {
        uint32_t seq = (uint32_t)(cur >> 32) + 1u;
        uint64_t next = ((uint64_t)seq << 32) | bits;
        if (atomic_compare_exchange_weak_explicit(&e->pedal_state[p], &cur, next,
                                                  memory_order_acq_rel, memory_order_relaxed)) {
            return seq;
        }
    }
}

static void hold_event(BpEngine *e, DspHost *h, int src, uint64_t ts, sounds_live_Event ev, uint32_t pedal_seq) {
    if (!ring_push_ep(&e->pre[src], ts, note_epoch(e), (uint64_t)pedal_seq, ev)) give_up_notes(e, h);
}

static void midi_send(BpEngine *e, int src, uint64_t ts, sounds_live_Event ev, uint32_t pedal_seq) {
    DspHost *h = acquire_host(e);
    int st = atomic_load_explicit(&e->state, memory_order_acquire);
    bool opening = st == BP_STARTING || st == BP_ON;
    if (h && ring_is_empty(&e->pre[src])) {
        if (is_note(&ev)) {
            StampedEvent se = { ts, note_epoch(e), 0, ev };
            uint64_t due = key_due(&e->clock[src], se.panic_epoch, &ev, ts, 0);
            deliver(e, h, ring_of(h, src), &se, due);
        } else if (!dsp_host_push(h, ring_of(h, src), ts, ev)) {
            give_up_notes(e, h);
        }
    } else if (h || (is_note(&ev) && (opening || st == BP_READY)) || (ev_is_pedal_cc(&ev) && opening)) {
        hold_event(e, h, src, ts, ev, pedal_seq);
        if (st == BP_READY && ev_is_note_on(&ev)) atomic_store_explicit(&e->midi_wake, true, memory_order_release);
    } else if (ev.kind == EV_HOST_PROG_CHANGE) {
        atomic_store_explicit(&e->program, ev.data1, memory_order_relaxed);
        atomic_fetch_add_explicit(&e->program_seq, 1, memory_order_release);
    }
    release_host(e);
}

// `mu` held, which is what lets either the UI or the control thread push to the UI ring. Delivers the
// waiting UI notes that are due, and every one for `key` whether due or not. Returns when the next is due,
// or 0 when none is left.
static uint64_t ui_deliver_late(BpEngine *e, DspHost *h, uint64_t now, int key) {
    uint32_t keep = 0;
    uint64_t next = 0;
    for (uint32_t i = 0; i < e->late_n; ++i) {
        StampedEvent se = e->late[i];
        if (se.host_ts <= now || (int)se.ev.data1 == key) {
            deliver(e, h, &h->ui_ring, &se, 0);
        } else {
            e->late[keep++] = se;
            if (next == 0 || se.host_ts < next) next = se.host_ts;
        }
    }
    e->late_n = keep;
    return next;
}

// `mu` held. The UI ring has no timestamps, so a note that is not due yet waits in `late`. It must not
// take another ring instead: the DSP thread reads the rings one after the other, so only events that
// share one are sure to keep their order.
static void ui_send(BpEngine *e, sounds_live_Event ev) {
    DspHost *h = acquire_host(e);
    uint64_t now = mach_absolute_time();
    if (h) {
        (void)ui_deliver_late(e, h, now, -1);
        if (is_note(&ev)) {
            KeyClock *c = &e->clock[SRC_UI];
            uint8_t k = ev.data1 & 0x7Fu;
            StampedEvent se = { now, note_epoch(e), 0, ev };
            if (ev_is_note_on(&ev) && c->epoch == se.panic_epoch && c->strike[k] <= now && c->last[k] > now) {
                // The last strike already sounds and only its release is owed: cut it short.
                (void)ui_deliver_late(e, h, now, k);
                c->last[k] = now;
            }
            se.host_ts = key_due(c, se.panic_epoch, &ev, now, 0);
            if (se.host_ts <= now) deliver(e, h, &h->ui_ring, &se, 0);
            else if (e->late_n < LATE_MAX) e->late[e->late_n++] = se;
            else give_up_notes(e, h);
        } else if (!dsp_host_push(h, &h->ui_ring, 0, ev)) {
            give_up_notes(e, h);
        }
    } else if (is_note(&ev)) {
        int st = atomic_load_explicit(&e->state, memory_order_relaxed);
        if (st == BP_READY || st == BP_STARTING || st == BP_ON) hold_event(e, NULL, SRC_UI, now, ev, 0);
    }
    release_host(e);
}

static void clear_mirror(BpEngine *e) {
    for (int k = 0; k < 128; ++k) atomic_store_explicit(&e->midi_vel[k], 0, memory_order_relaxed);
    for (int p = 0; p < BP_PEDALS; ++p) (void)set_pedal(e, p, 0.0f);
}

static void silence_host(BpEngine *e, bool hard) {
    disown_notes(e); // before the host's own cutoffs; see deliver()
    DspHost *h = acquire_host(e);
    if (h) {
        if (hard) dsp_host_panic(h);
        else dsp_host_all_notes_off(h);
    }
    release_host(e);
    clear_mirror(e);
    atomic_fetch_add_explicit(&e->silence_seq, 1, memory_order_release);
}

// ---------- CoreMIDI ----------

static void midi_channel_voice(BpEngine *e, int src, uint64_t ts, uint8_t cmd, uint8_t d1, uint8_t d2) {
    if (ts == 0) ts = mach_absolute_time();
    sounds_live_Event ev = { 0, 0, d1, d2, 0, 0.0f };
    uint32_t pedal_seq = 0;
    if (cmd == 0x90u && d2 > 0) {
        ev.kind = EV_NOTE_ON;
        atomic_store_explicit(&e->midi_vel[d1], d2, memory_order_relaxed);
        atomic_fetch_add_explicit(&e->midi_hits[d1], 1, memory_order_release);
    } else if (cmd == 0x80u || cmd == 0x90u) {
        ev.kind = EV_NOTE_OFF;
        if (cmd == 0x90u) ev.data2 = 64;
        atomic_store_explicit(&e->midi_vel[d1], 0, memory_order_release);
    } else if (cmd == 0xB0u) {
        ev.kind = EV_CC;
        float v = (float)d2 / 127.0f;
        int pi = pedal_index(d1);
        if (pi >= 0) pedal_seq = set_pedal(e, pi, v);
        if (d1 == 1u) {
            atomic_store_explicit(&e->mod_bits, f2u(v), memory_order_relaxed);
            atomic_fetch_add_explicit(&e->mod_seq, 1, memory_order_release);
        } else if (d1 == 74u) {
            atomic_store_explicit(&e->bright_bits, f2u(v), memory_order_relaxed);
            atomic_fetch_add_explicit(&e->bright_seq, 1, memory_order_release);
        } else if (d1 == 120u || d1 == 123u) {
            silence_host(e, d1 == 120u);
            return;
        }
    } else if (cmd == 0xC0u && d1 < MODEL_COUNT) {
        ev.kind = EV_HOST_PROG_CHANGE;
    } else {
        return;
    }
    midi_send(e, src, ts, ev, pedal_seq);
}

typedef struct { BpEngine *e; int src; } MidiRecvCtx;

static void on_midi_ump(void *raw, uint64_t ts, BsUmpMidi1 m) {
    MidiRecvCtx *ctx = (MidiRecvCtx *)raw;
    atomic_fetch_add_explicit(&ctx->e->midi_activity, 1, memory_order_relaxed);
    midi_channel_voice(ctx->e, ctx->src, ts, m.cmd, m.d1, m.d2);
}

static void midi_receive(BpEngine *e, const MIDIEventList *list, int src) {
    MidiRecvCtx ctx = { e, src };
    bs_ump_walk_midi1(list, on_midi_ump, &ctx);
}

static void midi_sync(BpEngine *e) {
    if (!e->midi_port) return;
    MIDIEndpointRef eps[MAX_MIDI_SRCS];
    MIDIUniqueID uids[MAX_MIDI_SRCS];
    uint32_t n = 0;
    ItemCount total = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < total && n < MAX_MIDI_SRCS; ++i) {
        MIDIEndpointRef ep = MIDIGetSource(i);
        MIDIUniqueID uid = kMIDIInvalidUniqueID;
        if (!ep) continue;
        (void)MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &uid);
        if (e->midi_pick != 0 && uid != e->midi_pick) continue;
        bool known = false;
        for (uint32_t k = 0; k < e->midi_count; ++k) known = known || (e->midi_uids[k] == uid && e->midi_eps[k] == ep);
        if (!known && MIDIPortConnectSource(e->midi_port, ep, NULL) != noErr) continue;
        eps[n] = ep;
        uids[n++] = uid;
    }
    bool lost = false;
    for (uint32_t k = 0; k < e->midi_count; ++k) {
        bool kept = false;
        for (uint32_t i = 0; i < n; ++i) kept = kept || eps[i] == e->midi_eps[k];
        if (!kept) {
            (void)MIDIPortDisconnectSource(e->midi_port, e->midi_eps[k]);
            lost = true;
        }
    }
    memcpy(e->midi_eps, eps, n * sizeof(eps[0]));
    memcpy(e->midi_uids, uids, n * sizeof(uids[0]));
    e->midi_count = n;
    if (lost) silence_host(e, false); // a keyboard unplugged mid-chord must not leave notes ringing
}

bool bp_midi_open(BpEngine *e) {
    if (!e) return false;
    if (e->midi_client) return true;
    OSStatus s = MIDIClientCreateWithBlock(CFSTR("Blood Piano"), &e->midi_client, ^(const MIDINotification *m) {
        if (m->messageID == kMIDIMsgSetupChanged) atomic_store_explicit(&e->midi_rescan, true, memory_order_release);
    });
    if (s != noErr) {
        e->midi_client = 0;
        return false;
    }
    s = MIDIInputPortCreateWithProtocol(e->midi_client, CFSTR("in"), kMIDIProtocol_1_0, &e->midi_port,
        ^(const MIDIEventList *list, void *ref) { (void)ref; midi_receive(e, list, SRC_MIDI); });
    if (s != noErr) {
        (void)MIDIClientDispose(e->midi_client);
        e->midi_client = 0;
        e->midi_port = 0;
        return false;
    }
    (void)MIDIDestinationCreateWithProtocol(e->midi_client, CFSTR("Blood Piano"), kMIDIProtocol_1_0, &e->midi_dest,
        ^(const MIDIEventList *list, void *ref) { (void)ref; midi_receive(e, list, SRC_VIRT); });
    midi_sync(e);
    return true;
}

void bp_midi_select(BpEngine *e, int32_t uid) {
    if (!e) return;
    e->midi_pick = uid;
    midi_sync(e);
}

int bp_midi_sources(BpMidiSource *out, int cap) {
    int n = 0;
    ItemCount total = MIDIGetNumberOfSources();
    for (ItemCount i = 0; i < total && n < cap; ++i) {
        MIDIEndpointRef ep = MIDIGetSource(i);
        if (!ep) continue;
        MIDIUniqueID uid = kMIDIInvalidUniqueID;
        (void)MIDIObjectGetIntegerProperty(ep, kMIDIPropertyUniqueID, &uid);
        out[n].uid = uid;
        bs_midi_endpoint_name(ep, out[n++].name, sizeof(out[0].name), "Unnamed device");
    }
    return n;
}

void bp_midi_inject_at(BpEngine *e, uint64_t host_ts, uint8_t status, uint8_t d1, uint8_t d2) {
    if (!e || e->midi_port) return;
    MIDIEventList list;
    MIDIEventPacket *p = MIDIEventListInit(&list, kMIDIProtocol_1_0);
    UInt32 w = 0x20000000u | ((UInt32)status << 16) | ((UInt32)(d1 & 0x7Fu) << 8) | (d2 & 0x7Fu);
    (void)MIDIEventListAdd(&list, sizeof(list), p, host_ts ? host_ts : mach_absolute_time(), 1, &w);
    midi_receive(e, &list, SRC_MIDI);
}

void bp_midi_inject(BpEngine *e, uint8_t status, uint8_t d1, uint8_t d2) {
    bp_midi_inject_at(e, 0, status, d1, d2);
}

// ---------- CoreAudio device queries ----------

static uint32_t device_buffer(AudioDeviceID dev) {
    UInt32 n = 0;
    (void)bs_audio_get_prop(dev, kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, &n, sizeof(n));
    return n;
}

int bp_devices(BpDevice *out, int cap) {
    if (!out || cap <= 0) return 0;
    AudioDeviceID *ids = (AudioDeviceID *)malloc((size_t)cap * sizeof(AudioDeviceID));
    if (!ids) return 0;
    UInt32 n = bs_audio_output_devices(ids, (UInt32)cap);
    AudioDeviceID def = bs_audio_default_output();
    for (UInt32 i = 0; i < n; ++i) {
        BpDevice *d = &out[i];
        memset(d, 0, sizeof(*d));
        d->id = ids[i];
        d->is_default = ids[i] == def;
        d->sample_rate = bs_audio_device_rate(ids[i]);
        d->buffer_frames = device_buffer(ids[i]);
        bs_audio_get_string(ids[i], kAudioObjectPropertyName, d->name, sizeof(d->name));
        bs_audio_get_string(ids[i], kAudioDevicePropertyDeviceUID, d->uid, sizeof(d->uid));
    }
    free(ids);
    return (int)n;
}

static AudioDeviceID find_output(const char *uid) {
    BpDevice devs[64];
    int n = bp_devices(devs, 64);
    for (int i = 0; i < n; ++i) if (strcmp(devs[i].uid, uid) == 0) return devs[i].id;
    return kAudioObjectUnknown;
}

#define GLOBAL(sel) { sel, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain }
static const AudioObjectPropertyAddress k_system_watch[] = {
    GLOBAL(kAudioHardwarePropertyDefaultOutputDevice), GLOBAL(kAudioHardwarePropertyDevices),
};
static const AudioObjectPropertyAddress k_device_watch[] = {
    GLOBAL(kAudioDevicePropertyNominalSampleRate), GLOBAL(kAudioDevicePropertyDeviceIsAlive),
    GLOBAL(kAudioDevicePropertyBufferFrameSize),
};
enum { SYSTEM_WATCH = sizeof(k_system_watch) / sizeof(k_system_watch[0]),
       DEVICE_WATCH = sizeof(k_device_watch) / sizeof(k_device_watch[0]) };

static void watch(BpEngine *e, AudioObjectID obj, const AudioObjectPropertyAddress *a, size_t n) {
    for (size_t i = 0; i < n; ++i) (void)AudioObjectAddPropertyListenerBlock(obj, &a[i], e->hal, e->on_change);
}

// Returns only after any notice already on the queue has run, so `e` may be freed afterwards.
static void unwatch(BpEngine *e, AudioObjectID obj, const AudioObjectPropertyAddress *a, size_t n) {
    for (size_t i = 0; i < n; ++i) (void)AudioObjectRemovePropertyListenerBlock(obj, &a[i], e->hal, e->on_change);
    dispatch_sync(e->hal, ^{});
}

// ---------- control thread ----------

static OSStatus render_cb(void *ref, AudioUnitRenderActionFlags *flags, const AudioTimeStamp *ts,
                          UInt32 bus, UInt32 frames, AudioBufferList *io) {
    BpEngine *e = (BpEngine *)ref;
    OSStatus s = io_render_cb(e->host, flags, ts, bus, frames, io);
    if (io && io->mNumberBuffers >= 2) {
        atomic_uint_fast32_t *slot[2] = { &e->peak_l, &e->peak_r };
        for (int c = 0; c < 2; ++c) {
            const float *x = (const float *)io->mBuffers[c].mData;
            UInt32 n = io->mBuffers[c].mDataByteSize / (UInt32)sizeof(float);
            if (!x) continue;
            if (n > frames) n = frames;
            float pk = 0.0f;
            for (UInt32 i = 0; i < n; ++i) { float a = fabsf(x[i]); pk = a > pk ? a : pk; }
            if (pk > u2f((uint32_t)atomic_load_explicit(slot[c], memory_order_relaxed))) {
                atomic_store_explicit(slot[c], f2u(pk), memory_order_relaxed);
            }
        }
    }
    return s;
}

static void set_state(BpEngine *e, int st) { atomic_store_explicit(&e->state, st, memory_order_release); }

static void set_error(BpEngine *e, const char *msg) {
    pthread_mutex_lock(&e->mu);
    strlcpy(e->error, msg, sizeof(e->error));
    pthread_mutex_unlock(&e->mu);
}

static Config wanted_config(BpEngine *e) {
    Config c;
    memset(&c, 0, sizeof(c));
    pthread_mutex_lock(&e->mu);
    c.model = e->want.model;
    c.preset = e->want.preset;
    c.room = e->want.room;
    c.gain_db = e->want.gain_db;
    c.vel_gamma = e->want.vel_gamma;
    for (int i = 0; i < KNOB_COUNT; ++i) {
        c.knob_set[i] = true; // the visible knobs are the single source of truth, room mix included
        c.knob_val[i] = e->want_knobs[i];
    }
    pthread_mutex_unlock(&e->mu);
    c.room_mix = -1.0f;
    c.buffer_frames = e->buf;
    return c;
}

static uint64_t build_engine(BpEngine *e, const Config *cfg) {
    uint64_t h = make_configured_engine(cfg, e->sr, e->buf, ++e->seed);
    if (h != 0) {
        pthread_mutex_lock(&e->mu);
        e->stats.created++;
        pthread_mutex_unlock(&e->mu);
    }
    return h;
}

// For an engine that never reached a DspHost, which otherwise does its own destroying.
static void discard_engine(BpEngine *e, uint64_t h) {
    bool ok = bs_destroy_checked(h);
    pthread_mutex_lock(&e->mu);
    if (ok) e->stats.destroyed++;
    else e->stats.destroy_errors++;
    pthread_mutex_unlock(&e->mu);
}

// Frees the slots of disowned notes, which would otherwise pile up over repeated failed starts.
static void drop_disowned(BpEngine *e) {
    StampedEvent se;
    for (int s = 0; s < SRC_COUNT; ++s) {
        while (ring_front(&e->pre[s], &se) && se.panic_epoch != note_epoch(e)) ring_advance(&e->pre[s]);
    }
}

// Takes the oldest waiting event within the per-source snapshot counts in `rem`.
static int take_oldest(BpEngine *e, uint32_t rem[SRC_COUNT], StampedEvent *out) {
    int from = -1;
    StampedEvent se;
    for (int s = 0; s < SRC_COUNT; ++s) {
        if (rem[s] > 0 && ring_front(&e->pre[s], &se) && (from < 0 || se.host_ts < out->host_ts)) {
            *out = se;
            from = s;
        }
    }
    if (from >= 0) {
        ring_advance(&e->pre[from]);
        --rem[from];
    }
    return from;
}

// `mu` held, `live` not yet published. Hands the notes that started audio to the new engine with
// their original spacing, so a quick tap that ended before the device opened is still heard at its
// real length. Each goes the way its source's later notes will. Pedals only need their final
// position, read last because a MIDI callback writes it before it queues the event.
static void flush_pre(BpEngine *e, DspHost *h) {
    _Static_assert(LATE_MAX >= PRE_MAX, "every note replayed may be a UI note");
    e->late_n = 0;
    // Snapshot per-source counts so concurrent MIDI arrivals cannot consume `skip` and push UI notes past LATE_MAX;
    // anything arriving after the snapshot stays queued for forward_stragglers().
    uint32_t rem[SRC_COUNT] = { 0 };
    uint32_t waiting = 0;
    for (int s = 0; s < SRC_COUNT; ++s) {
        rem[s] = (uint32_t)atomic_load_explicit(&e->pre[s].head, memory_order_acquire) -
                 (uint32_t)atomic_load_explicit(&e->pre[s].tail, memory_order_relaxed);
        waiting += rem[s];
    }
    // Losing the oldest events is safe: a strike goes before its release, which then finds nothing held.
    uint32_t skip = waiting > PRE_MAX ? waiting - PRE_MAX : 0;
    uint64_t lag = 0;
    bool begun = false;
    StampedEvent se = { 0 };
    for (int s; (s = take_oldest(e, rem, &se)) >= 0; ) {
        if (skip > 0) { --skip; continue; }
        if (!is_note(&se.ev) || se.panic_epoch != note_epoch(e)) continue;
        if (!begun) {
            if (!ev_is_note_on(&se.ev)) continue;
            begun = true;
            uint64_t base = mach_absolute_time() + ns_to_ticks(5000000ULL);
            lag = base > se.host_ts ? base - se.host_ts : 0;
        }
        se.host_ts = key_due(&e->clock[s], se.panic_epoch, &se.ev, se.host_ts, lag);
        if (s == SRC_UI) {
            if (e->late_n < LATE_MAX) e->late[e->late_n++] = se;
            else give_up_notes(e, h);
        } else {
            deliver(e, h, ring_of(h, s), &se, se.host_ts);
        }
    }
    // Push the pedal snapshot to ui_ring (empty here, drained before midi_ring/virt_ring) so a later
    // release from any source can never be applied ahead of it and leave a pedal stuck down.
    for (int p = 0; p < BP_PEDALS; ++p) {
        uint64_t ps = atomic_load_explicit(&e->pedal_state[p], memory_order_acquire);
        e->pedal_flushed[p] = (uint32_t)(ps >> 32);
        float v = u2f((uint32_t)ps);
        if (v > 0.0f) (void)dsp_host_push(h, &h->ui_ring, 0, mk_ev_f(0, EV_CC, k_pedal_cc[p], v));
    }
}

// Forwards what a MIDI callback queued while `live` was being published. The slot is freed only
// after the event is in the host's ring: that is what lets the callback push there itself again.
static void forward_stragglers(BpEngine *e, DspHost *h) {
    StampedEvent se;
    for (int s = SRC_MIDI; s < SRC_COUNT; ++s) {
        while (ring_front(&e->pre[s], &se)) {
            if (ev_is_pedal_cc(&se.ev)) {
                int p = pedal_index(se.ev.data1);
                if (p >= 0) {
                    uint32_t seq = (uint32_t)se.ano_epoch;
                    uint32_t cur = (uint32_t)(atomic_load_explicit(&e->pedal_state[p], memory_order_acquire) >> 32);
                    if ((int32_t)(seq - e->pedal_flushed[p]) <= 0 || seq != cur) {
                        ring_advance(&e->pre[s]);
                        continue;
                    }
                }
            }
            uint64_t ts = se.host_ts;
            if (is_note(&se.ev) && se.panic_epoch == note_epoch(e)) {
                ts = key_due(&e->clock[s], se.panic_epoch, &se.ev, ts, 0);
            }
            deliver(e, h, ring_of(h, s), &se, ts);
            ring_advance(&e->pre[s]);
        }
    }
}

static void close_unit(BpEngine *e) {
    if (!e->unit) return;
    (void)AudioOutputUnitStop(e->unit);
    (void)AudioUnitUninitialize(e->unit);
    (void)AudioComponentInstanceDispose(e->unit);
    e->unit = NULL;
}

static bool open_unit(BpEngine *e) {
    char uid[192];
    uint32_t want_buf;
    pthread_mutex_lock(&e->mu);
    strlcpy(uid, e->want_uid, sizeof(uid));
    want_buf = e->want_buffer;
    pthread_mutex_unlock(&e->mu);

    AudioDeviceID picked = uid[0] ? find_output(uid) : kAudioObjectUnknown;
    e->fell_back = uid[0] && picked == kAudioObjectUnknown;
    e->dev = picked != kAudioObjectUnknown ? picked : bs_audio_default_output();
    if (e->dev == kAudioObjectUnknown) { set_error(e, "No audio output is connected."); return false; }

    AudioComponentDescription desc = {
        .componentType = kAudioUnitType_Output,
        .componentSubType = picked != kAudioObjectUnknown ? kAudioUnitSubType_HALOutput : kAudioUnitSubType_DefaultOutput,
        .componentManufacturer = kAudioUnitManufacturer_Apple,
    };
    AudioComponent comp = AudioComponentFindNext(NULL, &desc);
    if (!comp || AudioComponentInstanceNew(comp, &e->unit) != noErr) {
        e->unit = NULL;
        set_error(e, "The audio output could not be opened.");
        return false;
    }
    if (picked != kAudioObjectUnknown &&
        AudioUnitSetProperty(e->unit, kAudioOutputUnitProperty_CurrentDevice, kAudioUnitScope_Global, 0,
                             &e->dev, sizeof(e->dev)) != noErr) {
        set_error(e, "The chosen output is not available.");
        return false;
    }

    if (want_buf > 0) { // only ever a size the player picked; the sample rate is never changed
        AudioObjectPropertyAddress a = { kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal,
                                         kAudioObjectPropertyElementMain };
        UInt32 req = want_buf;
        (void)AudioObjectSetPropertyData(e->dev, &a, 0, NULL, sizeof(req), &req);
    }
    uint32_t buf = device_buffer(e->dev);
    e->buf = (buf == 0 || buf > MAX_IO_FRAMES) ? 512 : buf;
    e->sr = (uint32_t)llround(bs_audio_device_rate(e->dev));

    AudioStreamBasicDescription fmt = {
        .mSampleRate = (Float64)e->sr,
        .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = sizeof(float), .mFramesPerPacket = 1,
        .mBytesPerFrame = sizeof(float), .mChannelsPerFrame = 2, .mBitsPerChannel = 32,
    };
    AURenderCallbackStruct cb = { .inputProc = render_cb, .inputProcRefCon = e };
    if (AudioUnitSetProperty(e->unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &fmt, sizeof(fmt)) != noErr ||
        AudioUnitSetProperty(e->unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb)) != noErr) {
        set_error(e, "The audio output refused a stereo stream.");
        return false;
    }

    UInt32 lat = 0, safety = 0;
    (void)bs_audio_get_prop(e->dev, kAudioDevicePropertyLatency, kAudioDevicePropertyScopeOutput, &lat, sizeof(lat));
    (void)bs_audio_get_prop(e->dev, kAudioDevicePropertySafetyOffset, kAudioDevicePropertyScopeOutput, &safety, sizeof(safety));
    atomic_store_explicit(&e->device_ms_bits, f2u(1000.0f * (float)(lat + safety) / (float)e->sr), memory_order_relaxed);

    char name[128];
    bs_audio_get_string(e->dev, kAudioObjectPropertyName, name, sizeof(name));
    pthread_mutex_lock(&e->mu);
    strlcpy(e->device_name, name, sizeof(e->device_name));
    pthread_mutex_unlock(&e->mu);
    return true;
}

// Disowns the dying engine's notes and hides it from producers once, so callers can detach under
// `mu` before unlocking to stop and notes struck while closing queue for the next engine.
static void detach_host(BpEngine *e) {
    if (atomic_load_explicit(&e->live, memory_order_seq_cst) == 0) return;
    disown_notes(e); // whatever this engine still owes ends with it; later notes wait for the next one
    atomic_store_explicit(&e->live, 0, memory_order_seq_cst);
}

static void ctl_stop(BpEngine *e) {
    DspHost *h = e->host;
    if (!h) return;
    detach_host(e);
    if (e->watching_device) unwatch(e, e->dev, k_device_watch, DEVICE_WATCH);
    e->watching_device = false;
    while (atomic_load_explicit(&e->inflight, memory_order_seq_cst) != 0) usleep(20);
    if (e->unit) {
        // Every producer has left, so this thread may push: fade out instead of cutting the wave.
        (void)dsp_host_push(h, &h->ui_ring, 0, mk_ev(0, EV_SET_GAIN_DB, 0, 0, -60.0f));
        usleep(60000u + (useconds_t)(2000000.0 * e->buf / e->sr));
        close_unit(e);
    }
    dsp_host_stop(h);
    bs_malloc_hook_end(atomic_exchange_explicit(&e->counting, false, memory_order_acq_rel));
    uint32_t held = 0;
    for (int k = 0; k < 128; ++k) held += h->old_held[k];
    pthread_mutex_lock(&e->mu);
    e->stats.dsp_mallocs += h->warm_malloc_calls;
    e->stats.heap_allocs += h->warm_heap_delta;
    e->stats.buffer_copies += h->warm_copy_delta;
    e->stats.destroyed += h->destroyed_count;
    e->stats.destroy_errors += h->destroy_errors;
    e->stats.unreleased += h->unreleased_count;
    e->stats.errors += atomic_load(&h->errors);
    e->stats.held = held;
    pthread_mutex_unlock(&e->mu);
    free(h);
    e->host = NULL;
}

static bool device_moved(BpEngine *e) {
    if (!e->unit) return false;
    char uid[192];
    pthread_mutex_lock(&e->mu);
    strlcpy(uid, e->want_uid, sizeof(uid));
    pthread_mutex_unlock(&e->mu);
    UInt32 alive = 0;
    if (!bs_audio_get_prop(e->dev, kAudioDevicePropertyDeviceIsAlive, kAudioObjectPropertyScopeGlobal, &alive, sizeof(alive)) || !alive) return true;
    if ((!uid[0] || e->fell_back) && bs_audio_default_output() != e->dev) return true;
    if (e->fell_back && find_output(uid) != kAudioObjectUnknown) return true; // the chosen output is back
    return (uint32_t)llround(bs_audio_device_rate(e->dev)) != e->sr;
}

// The DSP thread follows larger IO blocks by itself; only the latency readout has to be told.
static void refresh_buffer(BpEngine *e) {
    uint32_t now = e->unit ? device_buffer(e->dev) : 0;
    uint32_t shown = now > e->buf && now <= MAX_IO_FRAMES ? now : e->buf;
    atomic_store_explicit(&e->live_buf, shown, memory_order_relaxed);
}

static bool ctl_start(BpEngine *e) {
    if (!e->blood) {
        set_error(e, "The piano engine could not be set up.");
        return false;
    }
    drop_disowned(e);
    pthread_mutex_lock(&e->mu);
    bool sim = e->sim;
    if (sim) {
        uint32_t buf = e->want_buffer > 0 ? e->want_buffer : e->sim_buf;
        e->sr = e->sim_sr;
        e->buf = buf > SIM_MAX ? SIM_MAX : buf;
    }
    pthread_mutex_unlock(&e->mu);
    if (!sim && !open_unit(e)) {
        close_unit(e);
        return false;
    }
    Config cfg = wanted_config(e);
    DspHost *h = dsp_host_alloc();
    uint64_t eng = h ? build_engine(e, &cfg) : 0;
    bool counting = bs_malloc_hook_begin(); // before the DSP thread exists, so its first block is counted too
    if (!h || eng == 0 || !dsp_host_start(h, &cfg, eng, e->sr, e->buf)) {
        bs_malloc_hook_end(counting);
        if (eng != 0) discard_engine(e, eng);
        free(h);
        close_unit(e);
        set_error(e, "The piano engine does not support this output's sample rate.");
        return false;
    }
    atomic_store_explicit(&e->counting, counting, memory_order_release);
    e->host = h;
    e->cfg = cfg;
    e->acked = 0;
    if (e->unit && (AudioUnitInitialize(e->unit) != noErr || AudioOutputUnitStart(e->unit) != noErr)) {
        close_unit(e);
        ctl_stop(e);
        set_error(e, "The audio output did not start.");
        return false;
    }
    if (e->unit) {
        if (!e->watching_system) watch(e, kAudioObjectSystemObject, k_system_watch, SYSTEM_WATCH);
        watch(e, e->dev, k_device_watch, DEVICE_WATCH);
        e->watching_system = e->watching_device = true;
        // Anything that changed while nobody was listening.
        if (device_moved(e)) atomic_store_explicit(&e->device_changed, true, memory_order_release);
    }
    atomic_store_explicit(&e->live_sr, e->sr, memory_order_relaxed);
    refresh_buffer(e);

    pthread_mutex_lock(&e->mu);
    uint64_t epoch = note_epoch(e);
    flush_pre(e, h);
    for (uint32_t i = 0; i < e->handoff_n; ++i) {
        midi_channel_voice(e, SRC_MIDI, 0, e->handoff[i][0] & 0xF0u, e->handoff[i][1], e->handoff[i][2]);
    }
    e->handoff_n = 0;
    atomic_store_explicit(&e->live, (uintptr_t)h, memory_order_seq_cst);
    atomic_fetch_add_explicit(&e->swaps, 1, memory_order_release);
    if (e->want_on) set_state(e, BP_ON); // otherwise bp_stop() got in first and ctl_main() closes it again
    pthread_mutex_unlock(&e->mu);
    // A panic that found no `live` could only disown notes. If it came after some were flushed, pass it on.
    if (note_epoch(e) != epoch) dsp_host_panic(h);
    forward_stragglers(e, h);
    return true;
}

static bool ctl_swap(BpEngine *e, const Config *next, uint64_t prog_seq) {
    uint64_t nh = build_engine(e, next);
    if (nh == 0) {
        if (prog_seq != 0) dsp_host_prog_fail(e->host, prog_seq);
        return false;
    }
    dsp_host_swap_prog(e->host, nh, (int)next->model, prog_seq);
    e->cfg = *next;
    return true;
}

static void report_model(BpEngine *e) {
    atomic_store_explicit(&e->program, (int)e->cfg.model, memory_order_relaxed);
    atomic_fetch_add_explicit(&e->program_seq, 1, memory_order_release);
}

static void ctl_service(BpEngine *e) {
    DspHost *h = e->host;
    forward_stragglers(e, h);
    dsp_host_reap(h);
    uint64_t acked = atomic_load_explicit(&h->swaps_acked, memory_order_acquire);
    if (acked != e->acked) {
        atomic_store_explicit(&h->max_ns, 0, memory_order_relaxed);
        atomic_fetch_add_explicit(&e->swaps, (uint32_t)(acked - e->acked), memory_order_release);
        e->acked = acked;
    }
    uint32_t model = 0;
    uint64_t seq = 0;
    if (!dsp_host_take_prog(h, &model, &seq)) return;
    if (model >= MODEL_COUNT || model == e->cfg.model) {
        dsp_host_prog_noop(h, seq);
        return;
    }
    Config next = wanted_config(e);
    next.model = model;
    if (!ctl_swap(e, &next, seq)) return;
    pthread_mutex_lock(&e->mu);
    e->want.model = model;
    pthread_mutex_unlock(&e->mu);
    report_model(e);
}

// `mu` held. Ends a failed attempt, unless bp_start() was called again after `gen`: that one gets
// its own try.
static void ctl_failed(BpEngine *e, uint64_t gen) {
    if (!e->want_on || e->start_gen != gen || e->want_restart) return;
    e->want_on = false;
    disown_notes(e);
    set_state(e, BP_FAILED);
}

static void *ctl_main(void *arg) {
    BpEngine *e = (BpEngine *)arg;
    pthread_setname_np("blood-piano.control");
    e->blood = bs_rt_thread_enter() == 0;
    pthread_mutex_lock(&e->mu);
    while (!e->quit) {
        bool running = e->host != NULL;
        int st = atomic_load_explicit(&e->state, memory_order_relaxed);
        uint64_t gen = e->start_gen;
        if (e->want_on && (!running || e->want_restart)) {
            e->want_restart = e->want_swap = false;
            set_state(e, BP_STARTING);
            if (running) detach_host(e);
            pthread_mutex_unlock(&e->mu);
            ctl_stop(e);
            bool ok = ctl_start(e);
            pthread_mutex_lock(&e->mu);
            if (!ok) ctl_failed(e, gen);
            else if (e->want_on && !e->want_restart) set_state(e, BP_ON); // covers start -> stop -> start
        } else if (!e->want_on && running) {
            e->closing = true;
            detach_host(e);
            pthread_mutex_unlock(&e->mu);
            ctl_stop(e);
            pthread_mutex_lock(&e->mu);
            e->closing = false;
        } else if (!e->want_on && (st == BP_STARTING || st == BP_ON)) {
            set_state(e, BP_OFF); // only now: the engine is gone and its counters are in
        } else if (running && e->want_on && st == BP_STARTING) {
            set_state(e, BP_ON);
        } else if (running && e->want_swap) {
            e->want_swap = false;
            if (e->want.model != e->cfg.model || e->want.room != e->cfg.room) {
                pthread_mutex_unlock(&e->mu);
                Config next = wanted_config(e);
                if (!ctl_swap(e, &next, 0)) report_model(e); // still the old piano, so say so
                pthread_mutex_lock(&e->mu);
            }
        } else if (running) {
            pthread_mutex_unlock(&e->mu);
            ctl_service(e);
            bool fault = atomic_load_explicit(&e->host->fault_code, memory_order_acquire) != 0;
            bool moved = false;
            if (atomic_load_explicit(&e->device_changed, memory_order_acquire)) {
                usleep(150000); // let a burst of route changes settle before looking
                atomic_store_explicit(&e->device_changed, false, memory_order_release);
                refresh_buffer(e);
                moved = device_moved(e);
            }
            pthread_mutex_lock(&e->mu);
            if (fault) {
                gen = e->start_gen;
                e->closing = true;
                detach_host(e);
                pthread_mutex_unlock(&e->mu);
                ctl_stop(e);
                set_error(e, "The piano engine stopped unexpectedly.");
                pthread_mutex_lock(&e->mu);
                e->closing = false;
                ctl_failed(e, gen);
            } else if (moved) {
                e->want_restart = true;
            } else if (!e->quit && e->want_on && !e->want_swap && !e->want_restart) {
                uint64_t now = mach_absolute_time();
                uint64_t due = ui_deliver_late(e, e->host, now, -1);
                uint64_t ns = due != 0 ? ticks_to_ns(due - now) : 8000000u;
                struct timespec rel = { 0, ns < 8000000u ? (long)ns : 8000000 };
                (void)pthread_cond_timedwait_relative_np(&e->cv, &e->mu, &rel);
            }
        } else {
            (void)pthread_cond_wait(&e->cv, &e->mu);
        }
    }
    pthread_mutex_unlock(&e->mu);
    ctl_stop(e);
    if (e->watching_system) unwatch(e, kAudioObjectSystemObject, k_system_watch, SYSTEM_WATCH);
    if (e->blood) bs_rt_thread_leave();
    return NULL;
}

// ---------- UI-facing API ----------

static void free_engine(BpEngine *e) {
    if (e->on_change) Block_release(e->on_change);
    if (e->hal) dispatch_release(e->hal);
    pthread_cond_destroy(&e->cv);
    pthread_mutex_destroy(&e->mu);
    free(e);
}

BpEngine *bp_create(void) {
    void *p = NULL;
    if (posix_memalign(&p, 64, sizeof(BpEngine)) != 0) return NULL;
    memset(p, 0, sizeof(BpEngine));
    BpEngine *e = (BpEngine *)p;
    init_timebase();
    for (int s = 0; s < SRC_COUNT; ++s) ring_init(&e->pre[s]);
    const char *q = getenv("BLOOD_SOUND_SILENT");
    e->silent = q && strcmp(q, "1") == 0;
    set_state(e, e->silent ? BP_SILENT : BP_READY);
    pthread_mutex_init(&e->mu, NULL);
    pthread_cond_init(&e->cv, NULL);
    e->hal = dispatch_queue_create("blood-piano.hal", DISPATCH_QUEUE_SERIAL);
    e->on_change = Block_copy(^(UInt32 n, const AudioObjectPropertyAddress *a) {
        (void)n; (void)a;
        atomic_store_explicit(&e->device_changed, true, memory_order_release);
        pthread_cond_signal(&e->cv);
    });
    if (!e->hal || !e->on_change || pthread_create(&e->ctl, NULL, ctl_main, e) != 0) {
        free_engine(e);
        return NULL;
    }
    atomic_fetch_add_explicit(&g_engines, 1, memory_order_relaxed);
    return e;
}

void bp_destroy(BpEngine *e) {
    if (!e) return;
    if (e->midi_client) (void)MIDIClientDispose(e->midi_client);
    pthread_mutex_lock(&e->mu);
    e->quit = true;
    pthread_cond_signal(&e->cv);
    pthread_mutex_unlock(&e->mu);
    (void)pthread_join(e->ctl, NULL);
    free_engine(e);
    atomic_fetch_sub_explicit(&g_engines, 1, memory_order_relaxed);
}

int bp_engine_count(void) { return atomic_load_explicit(&g_engines, memory_order_relaxed); }

// Runs `body` under the lock, then wakes the control thread to look at what changed.
#define WITH_LOCK(e, body) \
    do { \
        if (!(e)) break; \
        pthread_mutex_lock(&(e)->mu); \
        body; \
        pthread_cond_signal(&(e)->cv); \
        pthread_mutex_unlock(&(e)->mu); \
    } while (0)

void bp_configure(BpEngine *e, const BpSettings *s, const float *knobs) {
    WITH_LOCK(e, { e->want = *s; memcpy(e->want_knobs, knobs, sizeof(e->want_knobs)); });
}

void bp_rebuild(BpEngine *e) { WITH_LOCK(e, { e->want_swap = true; }); }

void bp_set_knob(BpEngine *e, uint32_t idx, float value) {
    if (!e || idx >= KNOB_COUNT) return;
    pthread_mutex_lock(&e->mu);
    e->want_knobs[idx] = value;
    ui_send(e, mk_ev(0, EV_SET_KNOB, (uint8_t)idx, 0, value));
    pthread_mutex_unlock(&e->mu);
}

void bp_set_gain(BpEngine *e, float gain_db) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->want.gain_db = gain_db;
    ui_send(e, mk_ev(0, EV_SET_GAIN_DB, 0, 0, gain_db));
    pthread_mutex_unlock(&e->mu);
}

void bp_set_touch(BpEngine *e, float gamma) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    e->want.vel_gamma = gamma;
    ui_send(e, mk_ev(0, EV_SET_VEL_CURVE, 0, 0, gamma));
    pthread_mutex_unlock(&e->mu);
}

void bp_resync(BpEngine *e) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    ui_send(e, mk_ev(0, EV_SET_GAIN_DB, 0, 0, e->want.gain_db));
    ui_send(e, mk_ev(0, EV_SET_VEL_CURVE, 0, 0, e->want.vel_gamma));
    for (int i = 0; i < KNOB_COUNT; ++i) ui_send(e, mk_ev(0, EV_SET_KNOB, (uint8_t)i, 0, e->want_knobs[i]));
    pthread_mutex_unlock(&e->mu);
}

void bp_set_output(BpEngine *e, const char *uid, uint32_t buffer_frames) {
    WITH_LOCK(e, {
        strlcpy(e->want_uid, uid ? uid : "", sizeof(e->want_uid));
        e->want_buffer = buffer_frames;
        e->want_restart = true; // cleared on every start; catches mid-start and stop/change/start
    });
}

void bp_start(BpEngine *e) {
    WITH_LOCK(e, {
        if (!e->silent || e->sim) {
            int st = atomic_load_explicit(&e->state, memory_order_relaxed);
            if (st == BP_OFF || st == BP_FAILED) disown_notes(e); // nothing from before may play now
            if (st != BP_ON || e->closing) set_state(e, BP_STARTING);
            e->want_on = true;
            e->start_gen++;
        }
    });
}

void bp_stop(BpEngine *e) {
    WITH_LOCK(e, { silence_host(e, false); e->want_on = false; });
}

int32_t bp_state(BpEngine *e) { return e ? atomic_load_explicit(&e->state, memory_order_acquire) : BP_OFF; }

void bp_device_name(BpEngine *e, char *buf, size_t cap) {
    if (cap > 0) buf[0] = '\0';
    WITH_LOCK(e, { strlcpy(buf, e->device_name, cap); });
}

void bp_error_text(BpEngine *e, char *buf, size_t cap) {
    if (cap > 0) buf[0] = '\0';
    WITH_LOCK(e, { strlcpy(buf, e->error, cap); });
}

void bp_note_on(BpEngine *e, uint8_t key, float velocity) {
    float v = velocity < 0.01f ? 0.01f : (velocity > 1.0f ? 1.0f : velocity);
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    ui_send(e, mk_ev_f(0, EV_NOTE_ON, key & 0x7Fu, v));
    pthread_mutex_unlock(&e->mu);
}

void bp_note_off(BpEngine *e, uint8_t key) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    ui_send(e, mk_ev(0, EV_NOTE_OFF, key & 0x7Fu, 64, 0.0f));
    pthread_mutex_unlock(&e->mu);
}

void bp_pedal(BpEngine *e, int which, float value) {
    if (!e || which < 0 || which >= BP_PEDALS) return;
    float v = value < 0.0f ? 0.0f : (value > 1.0f ? 1.0f : value);
    pthread_mutex_lock(&e->mu);
    (void)set_pedal(e, which, v);
    ui_send(e, mk_ev_f(0, EV_CC, k_pedal_cc[which], v));
    pthread_mutex_unlock(&e->mu);
}

void bp_panic(BpEngine *e) {
    if (!e) return;
    pthread_mutex_lock(&e->mu);
    silence_host(e, true);
    pthread_mutex_unlock(&e->mu);
}

void bp_poll(BpEngine *e, BpSnapshot *out, uint8_t *vel, uint8_t *hits) {
    memset(out, 0, sizeof(*out));
    memset(vel, 0, 128);
    memset(hits, 0, 128);
    if (!e) {
        out->state = bp_state(e);
        return;
    }
    if (atomic_exchange_explicit(&e->midi_rescan, false, memory_order_acq_rel)) midi_sync(e);
    pthread_mutex_lock(&e->mu); // so that state, swaps, and the live engine agree
    DspHost *h = acquire_host(e);
    if (h) {
        (void)ui_deliver_late(e, h, mach_absolute_time(), -1); // the control thread may be busy building
        double budget = 1e9 * (double)h->block_frames / (double)h->sr;
        out->cpu = (float)((double)atomic_load_explicit(&h->last_ns, memory_order_relaxed) / budget);
        out->cpu_max = (float)((double)atomic_load_explicit(&h->max_ns, memory_order_relaxed) / budget);
        out->late_blocks = atomic_load_explicit(&h->overruns, memory_order_relaxed);
        out->underruns = atomic_load_explicit(&h->underruns, memory_order_relaxed);
        out->drops = atomic_load_explicit(&h->midi_drops, memory_order_relaxed);
        out->allocs = atomic_load_explicit(&g_alloc_watch_calls[0], memory_order_relaxed);
        out->allocs_counted = atomic_load_explicit(&e->counting, memory_order_acquire) && bs_malloc_hook_is_ours();
        out->sample_rate = (uint32_t)atomic_load_explicit(&e->live_sr, memory_order_relaxed);
        out->buffer_frames = (uint32_t)atomic_load_explicit(&e->live_buf, memory_order_relaxed);
        out->device_ms = u2f((uint32_t)atomic_load_explicit(&e->device_ms_bits, memory_order_relaxed));
    }
    release_host(e);
    out->state = atomic_load_explicit(&e->state, memory_order_acquire);
    out->swaps = (uint32_t)atomic_load_explicit(&e->swaps, memory_order_acquire);
    pthread_mutex_unlock(&e->mu);
    out->silence_seq = (uint32_t)atomic_load_explicit(&e->silence_seq, memory_order_acquire);
    out->peak_l = u2f((uint32_t)atomic_exchange_explicit(&e->peak_l, 0, memory_order_relaxed));
    out->peak_r = u2f((uint32_t)atomic_exchange_explicit(&e->peak_r, 0, memory_order_relaxed));
    for (int p = 0; p < BP_PEDALS; ++p) {
        out->pedal[p] = u2f((uint32_t)atomic_load_explicit(&e->pedal_state[p], memory_order_acquire));
    }
    out->midi_activity = (uint32_t)atomic_load_explicit(&e->midi_activity, memory_order_relaxed);
    out->midi_sources = e->midi_count;
    out->program_seq = (uint32_t)atomic_load_explicit(&e->program_seq, memory_order_acquire);
    out->program = atomic_load_explicit(&e->program, memory_order_relaxed);
    out->mod_seq = (uint32_t)atomic_load_explicit(&e->mod_seq, memory_order_acquire);
    out->mod = u2f((uint32_t)atomic_load_explicit(&e->mod_bits, memory_order_relaxed));
    out->bright_seq = (uint32_t)atomic_load_explicit(&e->bright_seq, memory_order_acquire);
    out->bright = u2f((uint32_t)atomic_load_explicit(&e->bright_bits, memory_order_relaxed));
    out->midi_wake = atomic_exchange_explicit(&e->midi_wake, false, memory_order_acq_rel);
    for (int k = 0; k < 128; ++k) {
        hits[k] = atomic_load_explicit(&e->midi_hits[k], memory_order_acquire);
        vel[k] = atomic_load_explicit(&e->midi_vel[k], memory_order_relaxed);
    }
}

// ---------- silent verification ----------

bool bp_use_sim(BpEngine *e, uint32_t sample_rate, uint32_t buffer_frames) {
    if (!e || sample_rate == 0 || buffer_frames == 0) return false;
    pthread_mutex_lock(&e->mu);
    e->sim = true;
    e->sim_sr = sample_rate;
    e->sim_buf = buffer_frames;
    if (atomic_load_explicit(&e->state, memory_order_relaxed) == BP_SILENT) set_state(e, BP_READY);
    pthread_mutex_unlock(&e->mu);
    return true;
}

void bp_sim_at_handoff(BpEngine *e, uint8_t status, uint8_t d1, uint8_t d2) {
    WITH_LOCK(e, {
        if (e->handoff_n < sizeof(e->handoff) / sizeof(e->handoff[0])) {
            uint8_t *m = e->handoff[e->handoff_n++];
            m[0] = status; m[1] = d1 & 0x7Fu; m[2] = d2 & 0x7Fu;
        }
    });
}

bool bp_sim_pump(BpEngine *e, uint32_t blocks, bool paced, float *peak, double *rms) {
    if (peak) *peak = 0.0f;
    if (rms) *rms = 0.0;
    if (!e || !e->sim) return false;
    DspHost *h = acquire_host(e);
    float l[SIM_MAX], r[SIM_MAX], pk = 0.0f;
    double sq = 0.0;
    uint64_t n = 0;
    uint32_t frames = (uint32_t)atomic_load_explicit(&e->live_buf, memory_order_relaxed);
    uint32_t rate = (uint32_t)atomic_load_explicit(&e->live_sr, memory_order_relaxed);
    bool ok = h != NULL && frames <= SIM_MAX;
    // AudioBufferList declares one buffer; the second lives in the space after it.
    _Alignas(AudioBufferList) uint8_t space[offsetof(AudioBufferList, mBuffers) + 2 * sizeof(AudioBuffer)];
    AudioBufferList *abl = (AudioBufferList *)space;
    AudioBuffer *b = abl->mBuffers;
    abl->mNumberBuffers = 2;
    b[0] = (AudioBuffer){ 1, frames * (UInt32)sizeof(float), l };
    b[1] = (AudioBuffer){ 1, frames * (UInt32)sizeof(float), r };
    uint64_t next = mach_absolute_time();
    for (uint32_t i = 0; ok && i < blocks; ++i) {
        uint64_t before = atomic_load_explicit(&h->blocks_rendered, memory_order_acquire);
        AudioUnitRenderActionFlags flags = 0;
        AudioTimeStamp ts = { .mHostTime = mach_absolute_time(), .mFlags = kAudioTimeStampHostTimeValid };
        alloc_watch_begin(1);
        (void)render_cb(e, &flags, &ts, 0, frames, abl);
        uint64_t io = alloc_watch_end(1);
        if (io != 0) WITH_LOCK(e, { e->stats.io_mallocs += io; });
        for (uint32_t k = 0; k < frames; ++k) {
            ok = ok && isfinite(l[k]) && isfinite(r[k]);
            pk = fmaxf(pk, fmaxf(fabsf(l[k]), fabsf(r[k])));
            sq += (double)l[k] * l[k] + (double)r[k] * r[k];
            n += 2;
        }
        for (int w = 0; w < 4000 && atomic_load_explicit(&h->blocks_rendered, memory_order_acquire) == before; ++w) usleep(25);
        if (paced) {
            next += frames_to_ticks(frames, rate);
            uint64_t now = mach_absolute_time();
            if (next > now) usleep((useconds_t)(ticks_to_ns(next - now) / 1000u));
        }
    }
    release_host(e);
    if (peak) *peak = pk;
    if (rms) *rms = n ? sqrt(sq / (double)n) : 0.0;
    return ok;
}

void bp_run_stats(BpEngine *e, BpRunStats *out) {
    memset(out, 0, sizeof(*out));
    WITH_LOCK(e, { *out = e->stats; });
}

typedef struct {
    Config cfg;
    bool from_knobs;
    uint32_t blocks;
    float *l, *r;
    uint64_t allocs;
    bool ok;
} OfflineJob;

// One phrase that exercises touch, release, pedal, and resonance: enough for every knob to matter.
static void *offline_main(void *arg) {
    OfflineJob *j = (OfflineJob *)arg;
    if (bs_rt_thread_enter() != 0) return NULL;
    uint64_t h = j->from_knobs
        ? make_configured_engine(&j->cfg, 48000, 128, 7)
        : bs_piano_create(j->cfg.model, 48000, 128, j->cfg.preset, j->cfg.room, -1.0f, 7);
    j->ok = h != 0;
    alloc_watch_begin(1); // slot 0 belongs to a DspHost that may be playing
    uint64_t heap = bs_piano_heap_allocs();
    for (uint32_t b = 0; j->ok && b < j->blocks; ++b) {
        sounds_live_Event ev[6];
        size_t n = 0;
        if (b == 0) {
            ev[n++] = mk_ev(0, EV_CC, 64, 127, 0);
            ev[n++] = mk_ev(0, EV_NOTE_ON, 43, 96, 0);
            ev[n++] = mk_ev(16, EV_NOTE_ON, 60, 74, 0);
            ev[n++] = mk_ev(32, EV_NOTE_ON, 67, 112, 0);
        } else if (b == j->blocks / 2) {
            ev[n++] = mk_ev(0, EV_CC, 64, 0, 0);
            ev[n++] = mk_ev(0, EV_NOTE_OFF, 60, 80, 0);
            ev[n++] = mk_ev(0, EV_NOTE_OFF, 67, 80, 0);
        }
        float pk = 0.0f;
        j->ok = bs_piano_process(h, n ? ev : NULL, n, j->l + b * 128u, 128, j->r + b * 128u, 128, &pk) == BS_STATUS_OK &&
                bs_rt_last_trap_code() == 0;
    }
    j->allocs = alloc_watch_end(1) + (bs_piano_heap_allocs() - heap);
    if (!bs_destroy_checked(h)) j->ok = false;
    bs_rt_thread_leave();
    return NULL;
}

bool bp_render_offline(const BpSettings *s, const float *knobs, uint32_t blocks, float *l, float *r, uint64_t *allocs) {
    OfflineJob j;
    memset(&j, 0, sizeof(j));
    j.cfg.model = s->model;
    j.cfg.preset = s->preset;
    j.cfg.room = s->room;
    j.cfg.room_mix = -1.0f;
    j.cfg.gain_db = s->gain_db;
    j.cfg.vel_gamma = s->vel_gamma;
    j.from_knobs = knobs != NULL;
    for (int i = 0; knobs && i < KNOB_COUNT; ++i) { j.cfg.knob_set[i] = true; j.cfg.knob_val[i] = knobs[i]; }
    j.blocks = blocks;
    j.l = l;
    j.r = r;
    pthread_t th;
    bool counting = bs_malloc_hook_begin();
    bool ran = pthread_create(&th, NULL, offline_main, &j) == 0 && pthread_join(th, NULL) == 0;
    if (allocs) *allocs = counting && bs_malloc_hook_is_ours() ? j.allocs : UINT64_MAX;
    bs_malloc_hook_end(counting);
    return ran && j.ok;
}

size_t bp_host_bytes(void) { return sizeof(DspHost); }