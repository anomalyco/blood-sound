/*
 * bs_clap.c: pure C11 CLAP factory and plugin wrapper over libbs_plugins.a (bs_plugin_*).
 *
 * Exposes every plugin in sounds.plugins from a single BloodSound.clap binary and
 * serves as the shared implementation for clap-wrapper (VST3, AUv2, Standalone).
 *
 * Threading & RT safety:
 * - Zero heap allocations in process(), reset(), and active params.flush().
 * - Parameter shadow values are stored as atomic 64-bit IEEE-754 bit patterns so
 *   main-thread params.get_value() and state.save() never contend with the audio
 *   thread's std.hot lease.
 * - state.load() while active/processing validates the BSP1 blob completely before
 *   updating the atomic shadows and sets a 64-bit dirty bitmask drained at the top
 *   of the next process() or flush() call.
 * - In-place host buffers (any overlap between input and output channel pointers)
 *   are copied into pre-allocated scratch buffers so Blood slices never alias.
 */

#include "bs_clap.h"
#include "bs_plugins.h"

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#  include <dlfcn.h>
#endif
#if defined(__SSE__) || defined(_M_X64) || defined(_M_AMD64)
#  include <xmmintrin.h>
#  define BS_HAS_MXCSR 1
#endif

static inline uint32_t bs_ftz_enter(void) {
#if defined(BS_HAS_MXCSR)
    uint32_t prev = _mm_getcsr();
    /* Set FTZ (bit 15) and DAZ (bit 6) to avoid x86 denormal stalls in DSP. */
    _mm_setcsr(prev | 0x8040u);
    return prev;
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
    uint64_t prev = 0;
    __asm__ volatile("mrs %0, fpcr" : "=r"(prev));
    uint64_t next = prev | (1ULL << 24);
    if (next != prev) __asm__ volatile("msr fpcr, %0" : : "r"(next));
    return (uint32_t)prev;
#else
    return 0u;
#endif
}

static inline void bs_ftz_leave(uint32_t prev) {
#if defined(BS_HAS_MXCSR)
    _mm_setcsr(prev);
#elif defined(__aarch64__) && (defined(__GNUC__) || defined(__clang__))
    uint64_t cur = 0;
    __asm__ volatile("mrs %0, fpcr" : "=r"(cur));
    uint64_t want = (cur & ~(1ULL << 24)) | ((uint64_t)prev & (1ULL << 24));
    if (want != cur) __asm__ volatile("msr fpcr, %0" : : "r"(want));
#else
    (void)prev;
#endif
}

#if defined(_MSC_VER)
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  define BS_TLS __declspec(thread)
typedef volatile LONG64 bs_atomic_u64;
typedef volatile LONG bs_atomic_i32;
static inline uint64_t bs_au64_load(const bs_atomic_u64 *p) {
    return (uint64_t)InterlockedCompareExchange64((volatile LONG64 *)p, 0, 0);
}
static inline void bs_au64_store(bs_atomic_u64 *p, uint64_t v) {
    (void)InterlockedExchange64(p, (LONG64)v);
}
static inline uint64_t bs_au64_or(bs_atomic_u64 *p, uint64_t v) {
    return (uint64_t)InterlockedOr64(p, (LONG64)v);
}
static inline uint64_t bs_au64_xchg(bs_atomic_u64 *p, uint64_t v) {
    return (uint64_t)InterlockedExchange64(p, (LONG64)v);
}
static inline int32_t bs_ai32_load(const bs_atomic_i32 *p) {
    return (int32_t)InterlockedCompareExchange((volatile LONG *)p, 0, 0);
}
static inline void bs_ai32_store(bs_atomic_i32 *p, int32_t v) {
    (void)InterlockedExchange(p, (LONG)v);
}
static inline int32_t bs_ai32_add(bs_atomic_i32 *p, int32_t d) {
    return (int32_t)InterlockedExchangeAdd(p, (LONG)d);
}
#else
#  include <stdatomic.h>
#  define BS_TLS _Thread_local
typedef _Atomic uint64_t bs_atomic_u64;
typedef _Atomic int32_t bs_atomic_i32;
static inline uint64_t bs_au64_load(const bs_atomic_u64 *p) {
    return atomic_load_explicit((bs_atomic_u64 *)p, memory_order_acquire);
}
static inline void bs_au64_store(bs_atomic_u64 *p, uint64_t v) {
    atomic_store_explicit(p, v, memory_order_release);
}
static inline uint64_t bs_au64_or(bs_atomic_u64 *p, uint64_t v) {
    return atomic_fetch_or_explicit(p, v, memory_order_acq_rel);
}
static inline uint64_t bs_au64_xchg(bs_atomic_u64 *p, uint64_t v) {
    return atomic_exchange_explicit(p, v, memory_order_acq_rel);
}
static inline int32_t bs_ai32_load(const bs_atomic_i32 *p) {
    return atomic_load_explicit((bs_atomic_i32 *)p, memory_order_acquire);
}
static inline void bs_ai32_store(bs_atomic_i32 *p, int32_t v) {
    atomic_store_explicit(p, v, memory_order_release);
}
static inline int32_t bs_ai32_add(bs_atomic_i32 *p, int32_t d) {
    return atomic_fetch_add_explicit(p, d, memory_order_acq_rel);
}
#endif

/* ABI constants mirrored from plugins/types.blood. */
enum {
    BS_STATUS_OK = 0,
    BS_KIND_INSTRUMENT = 0,
    BS_KIND_EFFECT = 1,

    BS_PARAM_AUTOMATABLE = 1u,
    BS_PARAM_STEPPED = 2u,
    BS_PARAM_BYPASS = 4u,
    BS_PARAM_HIDDEN = 8u,
    BS_PARAM_ENUM = 16u,

    BS_FEAT_SYNTH = 1u,
    BS_FEAT_PIANO = 2u,
    BS_FEAT_DRUM = 4u,
    BS_FEAT_EQ = 8u,
    BS_FEAT_COMPRESSOR = 16u,
    BS_FEAT_LIMITER = 32u,
    BS_FEAT_DISTORTION = 64u,
    BS_FEAT_REVERB = 128u,
    BS_FEAT_DELAY = 256u,
    BS_FEAT_CHORUS = 512u,
    BS_FEAT_FLANGER = 1024u,
    BS_FEAT_PHASER = 2048u,
    BS_FEAT_FILTER = 4096u,
    BS_FEAT_UTILITY = 8192u,
    BS_FEAT_MASTERING = 16384u,
    BS_FEAT_TRANSIENT = 32768u,
    BS_FEAT_DEESSER = 65536u,
    BS_FEAT_GATE = 131072u,
    BS_FEAT_TAPE = 262144u,
    BS_FEAT_STEREO_FX = 524288u,

    BS_EV_NOTE_OFF = 0,
    BS_EV_NOTE_ON = 1,
    BS_EV_NOTE_CHOKE = 2,
    BS_EV_CC = 3,
    BS_EV_PITCH_BEND = 4,
    BS_EV_CHANNEL_PRESSURE = 5,
    BS_EV_POLY_PRESSURE = 6,
    BS_EV_PARAM_VALUE = 7,
    BS_EV_ALL_NOTES_OFF = 8,
    BS_EV_ALL_SOUND_OFF = 9,
    BS_EV_TRANSPORT = 10,

    BS_EV_FLAG_FLOAT = 1u,
    BS_EV_FLAG_SEMITONES = 2u,

    BS_MAX_PLUGINS = 256,
    BS_MAX_PARAMS = 48,
    BS_MAX_FEATURES = 10,
    BS_MAX_EVENTS = 512,
    BS_DEFAULT_SCRATCH = 4096,
    BS_STATE_HEADER = 16,
    BS_STATE_ENTRY = 12,
    BS_STATE_TRAILER = 4,
    BS_STATE_VERSION = 1,
    BS_STATE_MAX_BYTES = BS_STATE_HEADER + BS_MAX_PARAMS * BS_STATE_ENTRY + BS_STATE_TRAILER
};

typedef struct {
    uint32_t id;
    uint32_t flags;
    double min_val;
    double max_val;
    double def_val;
    char name[CLAP_NAME_SIZE];
    char unit[32];
    char module[CLAP_PATH_SIZE];
} BsParamMeta;

typedef struct {
    uint32_t index;
    uint32_t kind;
    uint32_t in_ch;
    uint32_t out_ch;
    uint32_t has_midi;
    uint32_t param_count;
    uint32_t preset_count;
    uint32_t au_type;
    uint32_t au_subtype;
    uint32_t au_mfr;
    uint32_t feature_flags;
    uint32_t id_hash;
    char id[128];
    char name[128];
    char cat[64];
    char desc_text[256];
    const char *features[BS_MAX_FEATURES];
    clap_plugin_descriptor_t desc;
    BsParamMeta params[BS_MAX_PARAMS];
} BsPluginMeta;

typedef struct {
    clap_plugin_t plugin;
    const clap_host_t *host;
    const clap_host_params_t *host_params;
    const clap_host_latency_t *host_latency;
    const BsPluginMeta *meta;
    uint64_t handle;
    uint64_t seed;
    uint32_t sample_rate;
    uint32_t scratch_cap;
    float *scratch_in_l;
    float *scratch_in_r;
    float *scratch_out_l;
    float *scratch_out_r;
    sounds_plugins_PluginEvent *ev_buf;
    bs_atomic_u64 param_bits[BS_MAX_PARAMS];
    bs_atomic_u64 param_dirty_mask;
    bs_atomic_i32 active;
    bs_atomic_i32 processing;
    bs_atomic_i32 cached_latency;
    bs_atomic_i32 cached_tail;
    double last_tempo;
    uint8_t last_playing;
    bool has_transport;
} BsClapPlugin;

static BsPluginMeta g_metas[BS_MAX_PLUGINS];
static uint32_t g_plugin_count = 0;
static int32_t g_init_count = 0;
static bs_atomic_i32 g_seed_seq = 1;
static BS_TLS bool g_tls_rt_entered = false;

static inline bool bs_ensure_rt_thread(void) {
    if (g_tls_rt_entered) {
        return true;
    }
    if (bs_plug_rt_thread_enter() == 0) {
        g_tls_rt_entered = true;
        return true;
    }
    return false;
}

static inline uint64_t bs_f64_to_bits(double v) {
    uint64_t b = 0;
    memcpy(&b, &v, sizeof(b));
    return b;
}

static inline double bs_bits_to_f64(uint64_t b) {
    double v = 0.0;
    memcpy(&v, &b, sizeof(v));
    return v;
}

static inline double bs_load_param(const BsClapPlugin *p, uint32_t idx) {
    return bs_bits_to_f64(bs_au64_load(&p->param_bits[idx]));
}

static inline void bs_store_param(BsClapPlugin *p, uint32_t idx, double v) {
    bs_au64_store(&p->param_bits[idx], bs_f64_to_bits(v));
}

static double bs_snap_param(const BsParamMeta *pm, double raw) {
    if (!isfinite(raw)) {
        return pm->def_val;
    }
    double c = raw < pm->min_val ? pm->min_val : (raw > pm->max_val ? pm->max_val : raw);
    if ((pm->flags & BS_PARAM_STEPPED) != 0u) {
        double r = c >= 0.0 ? floor(c + 0.5) : ceil(c - 0.5);
        if (r < pm->min_val) r = pm->min_val;
        if (r > pm->max_val) r = pm->max_val;
        return r;
    }
    return c;
}

static int32_t bs_find_param_idx(const BsPluginMeta *m, uint32_t param_id) {
    if (param_id < m->param_count && m->params[param_id].id == param_id) {
        return (int32_t)param_id;
    }
    for (uint32_t i = 0; i < m->param_count; ++i) {
        if (m->params[i].id == param_id) {
            return (int32_t)i;
        }
    }
    return -1;
}

static uint32_t bs_fnv1a_32(const char *s) {
    uint32_t h = 0x811C9DC5u;
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        h = (h ^ (uint32_t)(*p)) * 0x01000193u;
    }
    return h;
}

static uint32_t bs_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; ++b) {
            uint32_t mask = (crc & 1u) ? 0xEDB88320u : 0u;
            crc = (crc >> 1) ^ mask;
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static void bs_put_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xFFu);
    dst[1] = (uint8_t)((v >> 8) & 0xFFu);
    dst[2] = (uint8_t)((v >> 16) & 0xFFu);
    dst[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint32_t bs_get_u32_le(const uint8_t *src) {
    return (uint32_t)src[0]
        | ((uint32_t)src[1] << 8)
        | ((uint32_t)src[2] << 16)
        | ((uint32_t)src[3] << 24);
}

static void bs_put_u64_le(uint8_t *dst, uint64_t v) {
    bs_put_u32_le(dst, (uint32_t)(v & 0xFFFFFFFFu));
    bs_put_u32_le(dst + 4, (uint32_t)((v >> 32) & 0xFFFFFFFFu));
}

static uint64_t bs_get_u64_le(const uint8_t *src) {
    return (uint64_t)bs_get_u32_le(src) | ((uint64_t)bs_get_u32_le(src + 4) << 32);
}

static int bs_strcasecmp_ascii(const char *a, const char *b) {
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        ++a;
        ++b;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

static void bs_fill_features(BsPluginMeta *m) {
    size_t n = 0;
    uint32_t f = m->feature_flags;
    if (m->kind == BS_KIND_INSTRUMENT) {
        m->features[n++] = CLAP_PLUGIN_FEATURE_INSTRUMENT;
        if ((f & BS_FEAT_DRUM) != 0u && n + 2 < BS_MAX_FEATURES) {
            m->features[n++] = CLAP_PLUGIN_FEATURE_DRUM_MACHINE;
        }
        if ((f & (BS_FEAT_SYNTH | BS_FEAT_PIANO)) != 0u && n + 2 < BS_MAX_FEATURES) {
            m->features[n++] = CLAP_PLUGIN_FEATURE_SYNTHESIZER;
        }
    } else {
        m->features[n++] = CLAP_PLUGIN_FEATURE_AUDIO_EFFECT;
        if ((f & BS_FEAT_EQ) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_EQUALIZER;
        if ((f & BS_FEAT_COMPRESSOR) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_COMPRESSOR;
        if ((f & BS_FEAT_LIMITER) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_LIMITER;
        if ((f & (BS_FEAT_DISTORTION | BS_FEAT_TAPE)) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_DISTORTION;
        if ((f & BS_FEAT_REVERB) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_REVERB;
        if ((f & BS_FEAT_DELAY) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_DELAY;
        if ((f & BS_FEAT_CHORUS) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_CHORUS;
        if ((f & BS_FEAT_FLANGER) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_FLANGER;
        if ((f & BS_FEAT_PHASER) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_PHASER;
        if ((f & BS_FEAT_FILTER) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_FILTER;
        if ((f & BS_FEAT_TRANSIENT) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_TRANSIENT_SHAPER;
        if ((f & BS_FEAT_DEESSER) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_DEESSER;
        if ((f & BS_FEAT_GATE) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_GATE;
        if ((f & BS_FEAT_MASTERING) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_MASTERING;
        if ((f & BS_FEAT_UTILITY) && n + 2 < BS_MAX_FEATURES) m->features[n++] = CLAP_PLUGIN_FEATURE_UTILITY;
    }
    if (n + 1 < BS_MAX_FEATURES) {
        m->features[n++] = CLAP_PLUGIN_FEATURE_STEREO;
    }
    m->features[n] = NULL;
}

static inline void bs_push_ev(sounds_plugins_PluginEvent *buf, size_t *count,
                              uint32_t offset, uint8_t kind, uint8_t ch,
                              uint8_t d1, uint8_t d2, uint32_t param_id,
                              uint32_t flags, double value) {
    if (*count >= BS_MAX_EVENTS) {
        return;
    }
    sounds_plugins_PluginEvent *e = &buf[(*count)++];
    e->offset = offset;
    e->kind = kind;
    e->channel = ch;
    e->data1 = d1;
    e->data2 = d2;
    e->param_id = param_id;
    e->flags = flags;
    e->value = value;
}

static void bs_translate_clap_event(BsClapPlugin *p, const clap_event_header_t *hdr,
                                    uint32_t offset, sounds_plugins_PluginEvent *buf,
                                    size_t *count) {
    if (!hdr || hdr->space_id != CLAP_CORE_EVENT_SPACE_ID) {
        return;
    }
    switch (hdr->type) {
    case CLAP_EVENT_NOTE_ON: {
        const clap_event_note_t *ne = (const clap_event_note_t *)hdr;
        if (ne->key < 0 || ne->key > 127) return;
        uint8_t ch = (ne->channel >= 0 && ne->channel < 16) ? (uint8_t)ne->channel : 0u;
        double vel = isfinite(ne->velocity) ? ne->velocity : 0.0;
        if (vel <= 0.0) {
            bs_push_ev(buf, count, offset, BS_EV_NOTE_OFF, ch, (uint8_t)ne->key, 64u, 0u, BS_EV_FLAG_FLOAT, 0.5);
        } else {
            if (vel > 1.0) vel = 1.0;
            bs_push_ev(buf, count, offset, BS_EV_NOTE_ON, ch, (uint8_t)ne->key, 0u, 0u, BS_EV_FLAG_FLOAT, vel);
        }
        break;
    }
    case CLAP_EVENT_NOTE_OFF: {
        const clap_event_note_t *ne = (const clap_event_note_t *)hdr;
        if (ne->key < 0) {
            bs_push_ev(buf, count, offset, BS_EV_ALL_NOTES_OFF, 0u, 0u, 0u, 0u, 0u, 0.0);
            return;
        }
        if (ne->key > 127) return;
        uint8_t ch = (ne->channel >= 0 && ne->channel < 16) ? (uint8_t)ne->channel : 0u;
        double vel = isfinite(ne->velocity) ? ne->velocity : 0.5;
        if (vel < 0.0) vel = 0.0;
        if (vel > 1.0) vel = 1.0;
        bs_push_ev(buf, count, offset, BS_EV_NOTE_OFF, ch, (uint8_t)ne->key, 0u, 0u, BS_EV_FLAG_FLOAT, vel);
        break;
    }
    case CLAP_EVENT_NOTE_CHOKE: {
        const clap_event_note_t *ne = (const clap_event_note_t *)hdr;
        if (ne->key < 0) {
            bs_push_ev(buf, count, offset, BS_EV_ALL_SOUND_OFF, 0u, 0u, 0u, 0u, 0u, 0.0);
            return;
        }
        if (ne->key > 127) return;
        uint8_t ch = (ne->channel >= 0 && ne->channel < 16) ? (uint8_t)ne->channel : 0u;
        bs_push_ev(buf, count, offset, BS_EV_NOTE_CHOKE, ch, (uint8_t)ne->key, 0u, 0u, 0u, 0.0);
        break;
    }
    case CLAP_EVENT_NOTE_EXPRESSION: {
        const clap_event_note_expression_t *ex = (const clap_event_note_expression_t *)hdr;
        if (!isfinite(ex->value)) return;
        uint8_t ch = (ex->channel >= 0 && ex->channel < 16) ? (uint8_t)ex->channel : 0u;
        if (ex->expression_id == CLAP_NOTE_EXPRESSION_PRESSURE) {
            double v = ex->value < 0.0 ? 0.0 : (ex->value > 1.0 ? 1.0 : ex->value);
            if (ex->key >= 0 && ex->key <= 127) {
                bs_push_ev(buf, count, offset, BS_EV_POLY_PRESSURE, ch, (uint8_t)ex->key, 0u, 0u, BS_EV_FLAG_FLOAT, v);
            } else {
                bs_push_ev(buf, count, offset, BS_EV_CHANNEL_PRESSURE, ch, 0u, 0u, 0u, BS_EV_FLAG_FLOAT, v);
            }
        } else if (ex->expression_id == CLAP_NOTE_EXPRESSION_TUNING) {
            bs_push_ev(buf, count, offset, BS_EV_PITCH_BEND, ch, 0u, 0u, 0u, BS_EV_FLAG_SEMITONES, ex->value);
        }
        break;
    }
    case CLAP_EVENT_MIDI: {
        const clap_event_midi_t *me = (const clap_event_midi_t *)hdr;
        uint8_t status = me->data[0] & 0xF0u;
        uint8_t ch = me->data[0] & 0x0Fu;
        uint8_t d1 = me->data[1] & 0x7Fu;
        uint8_t d2 = me->data[2] & 0x7Fu;
        if (status == 0x80u) {
            bs_push_ev(buf, count, offset, BS_EV_NOTE_OFF, ch, d1, d2, 0u, 0u, (double)d2 / 127.0);
        } else if (status == 0x90u) {
            if (d2 == 0u) {
                bs_push_ev(buf, count, offset, BS_EV_NOTE_OFF, ch, d1, 64u, 0u, 0u, 0.5);
            } else {
                bs_push_ev(buf, count, offset, BS_EV_NOTE_ON, ch, d1, d2, 0u, 0u, (double)d2 / 127.0);
            }
        } else if (status == 0xA0u) {
            bs_push_ev(buf, count, offset, BS_EV_POLY_PRESSURE, ch, d1, d2, 0u, BS_EV_FLAG_FLOAT, (double)d2 / 127.0);
        } else if (status == 0xB0u) {
            if (d1 == 120u) {
                bs_push_ev(buf, count, offset, BS_EV_ALL_SOUND_OFF, ch, d1, d2, 0u, 0u, 0.0);
            } else if (d1 == 123u) {
                bs_push_ev(buf, count, offset, BS_EV_ALL_NOTES_OFF, ch, d1, d2, 0u, 0u, 0.0);
            } else {
                bs_push_ev(buf, count, offset, BS_EV_CC, ch, d1, d2, 0u, BS_EV_FLAG_FLOAT, (double)d2 / 127.0);
            }
        } else if (status == 0xD0u) {
            bs_push_ev(buf, count, offset, BS_EV_CHANNEL_PRESSURE, ch, 0u, d1, 0u, BS_EV_FLAG_FLOAT, (double)d1 / 127.0);
        } else if (status == 0xE0u) {
            int32_t bend14 = (int32_t)d1 | ((int32_t)d2 << 7);
            double norm = (double)(bend14 - 8192) / 8192.0;
            bs_push_ev(buf, count, offset, BS_EV_PITCH_BEND, ch, 0u, 0u, 0u, BS_EV_FLAG_FLOAT, norm);
        }
        break;
    }
    case CLAP_EVENT_PARAM_VALUE: {
        const clap_event_param_value_t *pe = (const clap_event_param_value_t *)hdr;
        int32_t idx = bs_find_param_idx(p->meta, pe->param_id);
        if (idx < 0 || !isfinite(pe->value)) return;
        double v = bs_snap_param(&p->meta->params[idx], pe->value);
        bs_store_param(p, (uint32_t)idx, v);
        bs_push_ev(buf, count, offset, BS_EV_PARAM_VALUE, 0u, 0u, 0u, pe->param_id, BS_EV_FLAG_FLOAT, v);
        break;
    }
    case CLAP_EVENT_TRANSPORT: {
        const clap_event_transport_t *te = (const clap_event_transport_t *)hdr;
        if ((te->flags & CLAP_TRANSPORT_HAS_TEMPO) != 0u && isfinite(te->tempo) && te->tempo >= 20.0 && te->tempo <= 400.0) {
            uint8_t playing = (te->flags & CLAP_TRANSPORT_IS_PLAYING) != 0u ? 1u : 0u;
            p->last_tempo = te->tempo;
            p->last_playing = playing;
            p->has_transport = true;
            bs_push_ev(buf, count, offset, BS_EV_TRANSPORT, 0u, playing, 0u, 0u, BS_EV_FLAG_FLOAT, te->tempo);
        }
        break;
    }
    default:
        break;
    }
}

static void bs_drain_dirty_params(BsClapPlugin *p, sounds_plugins_PluginEvent *buf, size_t *count) {
    uint64_t mask = bs_au64_xchg(&p->param_dirty_mask, 0u);
    if (mask == 0u) return;
    for (uint32_t i = 0; i < p->meta->param_count && i < 64u; ++i) {
        if ((mask & (1ULL << i)) != 0u) {
            double v = bs_load_param(p, i);
            bs_push_ev(buf, count, 0u, BS_EV_PARAM_VALUE, 0u, 0u, 0u,
                       p->meta->params[i].id, BS_EV_FLAG_FLOAT, v);
        }
    }
}

/* ---- Extension: audio-ports ---- */

static uint32_t CLAP_ABI ext_audio_ports_count(const clap_plugin_t *plugin, bool is_input) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (is_input) {
        return p->meta->in_ch > 0u ? 1u : 0u;
    }
    return p->meta->out_ch > 0u ? 1u : 0u;
}

static bool CLAP_ABI ext_audio_ports_get(const clap_plugin_t *plugin, uint32_t index,
                                         bool is_input, clap_audio_port_info_t *info) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!info || index != 0u) return false;
    if (is_input && p->meta->in_ch == 0u) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0u;
    snprintf(info->name, sizeof(info->name), "%s", is_input ? "Main In" : "Main Out");
    info->flags = CLAP_AUDIO_PORT_IS_MAIN;
    info->channel_count = 2u;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = (p->meta->in_ch > 0u && p->meta->out_ch > 0u) ? 0u : CLAP_INVALID_ID;
    return true;
}

static const clap_plugin_audio_ports_t g_ext_audio_ports = {
    ext_audio_ports_count,
    ext_audio_ports_get,
};

/* ---- Extension: note-ports (instruments only) ---- */

static uint32_t CLAP_ABI ext_note_ports_count(const clap_plugin_t *plugin, bool is_input) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    return (is_input && p->meta->has_midi != 0u) ? 1u : 0u;
}

static bool CLAP_ABI ext_note_ports_get(const clap_plugin_t *plugin, uint32_t index,
                                        bool is_input, clap_note_port_info_t *info) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!info || !is_input || index != 0u || p->meta->has_midi == 0u) return false;
    memset(info, 0, sizeof(*info));
    info->id = 0u;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    snprintf(info->name, sizeof(info->name), "%s", "MIDI In");
    return true;
}

static const clap_plugin_note_ports_t g_ext_note_ports = {
    ext_note_ports_count,
    ext_note_ports_get,
};

/* ---- Extension: params ---- */

static uint32_t CLAP_ABI ext_params_count(const clap_plugin_t *plugin) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    return p->meta->param_count;
}

static bool CLAP_ABI ext_params_get_info(const clap_plugin_t *plugin, uint32_t param_index,
                                         clap_param_info_t *info) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!info || param_index >= p->meta->param_count) return false;
    const BsParamMeta *pm = &p->meta->params[param_index];
    memset(info, 0, sizeof(*info));
    info->id = pm->id;
    uint32_t cf = 0u;
    if ((pm->flags & BS_PARAM_AUTOMATABLE) != 0u) cf |= CLAP_PARAM_IS_AUTOMATABLE;
    if ((pm->flags & BS_PARAM_STEPPED) != 0u) cf |= CLAP_PARAM_IS_STEPPED;
    if ((pm->flags & BS_PARAM_BYPASS) != 0u) cf |= CLAP_PARAM_IS_BYPASS;
    if ((pm->flags & BS_PARAM_HIDDEN) != 0u) cf |= CLAP_PARAM_IS_HIDDEN;
    if ((pm->flags & BS_PARAM_ENUM) != 0u) cf |= CLAP_PARAM_IS_ENUM;
    info->flags = cf;
    info->cookie = NULL;
    snprintf(info->name, sizeof(info->name), "%s", pm->name);
    snprintf(info->module, sizeof(info->module), "%s", pm->module);
    info->min_value = pm->min_val;
    info->max_value = pm->max_val;
    info->default_value = pm->def_val;
    return true;
}

static bool CLAP_ABI ext_params_get_value(const clap_plugin_t *plugin, clap_id param_id, double *out_value) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!out_value) return false;
    int32_t idx = bs_find_param_idx(p->meta, param_id);
    if (idx < 0) return false;
    *out_value = bs_load_param(p, (uint32_t)idx);
    return true;
}

static bool CLAP_ABI ext_params_value_to_text(const clap_plugin_t *plugin, clap_id param_id,
                                              double value, char *out_buffer, uint32_t out_buffer_capacity) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!out_buffer || out_buffer_capacity == 0u) return false;
    int32_t idx = bs_find_param_idx(p->meta, param_id);
    if (idx < 0) return false;
    if (!bs_ensure_rt_thread()) return false;
    int32_t rc = bs_plugin_param_text(p->meta->index, (uint32_t)idx, value,
                                      (uint8_t *)out_buffer, (size_t)out_buffer_capacity);
    return rc == BS_STATUS_OK;
}

static bool CLAP_ABI ext_params_text_to_value(const clap_plugin_t *plugin, clap_id param_id,
                                              const char *param_value_text, double *out_value) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!param_value_text || !out_value) return false;
    int32_t idx = bs_find_param_idx(p->meta, param_id);
    if (idx < 0) return false;
    const BsParamMeta *pm = &p->meta->params[idx];

    while (*param_value_text && isspace((unsigned char)*param_value_text)) {
        ++param_value_text;
    }
    if (*param_value_text == '\0') return false;

    char trimmed[128];
    size_t tlen = strlen(param_value_text);
    if (tlen >= sizeof(trimmed)) tlen = sizeof(trimmed) - 1;
    memcpy(trimmed, param_value_text, tlen);
    trimmed[tlen] = '\0';
    while (tlen > 0 && isspace((unsigned char)trimmed[tlen - 1])) {
        trimmed[--tlen] = '\0';
    }
    if (tlen == 0) return false;

    if ((pm->flags & BS_PARAM_ENUM) != 0u && (pm->max_val - pm->min_val) <= 64.0) {
        if (bs_ensure_rt_thread()) {
            char label[128];
            int32_t lo = (int32_t)floor(pm->min_val + 0.5);
            int32_t hi = (int32_t)floor(pm->max_val + 0.5);
            for (int32_t k = lo; k <= hi; ++k) {
                label[0] = '\0';
                if (bs_plugin_param_text(p->meta->index, (uint32_t)idx, (double)k,
                                         (uint8_t *)label, sizeof(label)) == BS_STATUS_OK) {
                    if (bs_strcasecmp_ascii(trimmed, label) == 0) {
                        *out_value = (double)k;
                        return true;
                    }
                }
            }
        }
    }

    /* Pan display format: "C", "L50", "R50". */
    if (pm->min_val == -1.0 && pm->max_val == 1.0 &&
        (bs_strcasecmp_ascii(pm->name, "Pan") == 0 || strstr(pm->name, " Pan") != NULL)) {
        if (bs_strcasecmp_ascii(trimmed, "C") == 0) {
            *out_value = 0.0;
            return true;
        }
        if ((trimmed[0] == 'L' || trimmed[0] == 'l' || trimmed[0] == 'R' || trimmed[0] == 'r') &&
            isdigit((unsigned char)trimmed[1])) {
            char *endp = NULL;
            double pct = strtod(trimmed + 1, &endp);
            if (endp != trimmed + 1 && isfinite(pct)) {
                double sign = (trimmed[0] == 'L' || trimmed[0] == 'l') ? -1.0 : 1.0;
                *out_value = bs_snap_param(pm, sign * pct * 0.01);
                return true;
            }
        }
    }

    char *endp = NULL;
    double v = strtod(trimmed, &endp);
    if (endp == trimmed || !isfinite(v)) return false;
    while (*endp && isspace((unsigned char)*endp)) ++endp;
    if (bs_strcasecmp_ascii(endp, "khz") == 0) {
        v *= 1000.0;
    } else if (strcmp(endp, "%") == 0 && strcmp(pm->unit, "%") == 0 && pm->max_val <= 4.0) {
        v *= 0.01;
    } else if (*endp != '\0' &&
               bs_strcasecmp_ascii(endp, "hz") != 0 &&
               bs_strcasecmp_ascii(endp, "db") != 0 &&
               bs_strcasecmp_ascii(endp, "ms") != 0 &&
               bs_strcasecmp_ascii(endp, "s") != 0 &&
               bs_strcasecmp_ascii(endp, "st") != 0 &&
               strcmp(endp, ":1") != 0 &&
               strcmp(endp, "%") != 0 &&
               (pm->unit[0] == '\0' || bs_strcasecmp_ascii(endp, pm->unit) != 0)) {
        return false;
    }
    *out_value = bs_snap_param(pm, v);
    return true;
}

static void CLAP_ABI ext_params_flush(const clap_plugin_t *plugin,
                                      const clap_input_events_t *in,
                                      const clap_output_events_t *out) {
    (void)out;
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (!in) return;
    uint32_t nev = in->size(in);
    if (p->handle != 0u && bs_ai32_load(&p->active) != 0 && p->ev_buf != NULL) {
        if (!bs_ensure_rt_thread()) return;
        size_t count = 0;
        bs_drain_dirty_params(p, p->ev_buf, &count);
        for (uint32_t i = 0; i < nev; ++i) {
            const clap_event_header_t *hdr = in->get(in, i);
            if (hdr && hdr->space_id == CLAP_CORE_EVENT_SPACE_ID && hdr->type == CLAP_EVENT_PARAM_VALUE) {
                bs_translate_clap_event(p, hdr, 0u, p->ev_buf, &count);
            }
        }
        if (count > 0) {
            float dil = 0.0f, dir = 0.0f, dol = 0.0f, dor = 0.0f;
            float meters[3] = { 0.0f, 0.0f, 0.0f };
            (void)bs_plugin_process(p->handle, p->ev_buf, count,
                                    &dil, 0u, &dir, 0u,
                                    &dol, 0u, &dor, 0u,
                                    meters, 3u);
        }
        return;
    }
    for (uint32_t i = 0; i < nev; ++i) {
        const clap_event_header_t *hdr = in->get(in, i);
        if (!hdr || hdr->space_id != CLAP_CORE_EVENT_SPACE_ID || hdr->type != CLAP_EVENT_PARAM_VALUE) {
            continue;
        }
        const clap_event_param_value_t *pe = (const clap_event_param_value_t *)hdr;
        int32_t idx = bs_find_param_idx(p->meta, pe->param_id);
        if (idx < 0 || !isfinite(pe->value)) continue;
        double v = bs_snap_param(&p->meta->params[idx], pe->value);
        bs_store_param(p, (uint32_t)idx, v);
    }
}

static const clap_plugin_params_t g_ext_params = {
    ext_params_count,
    ext_params_get_info,
    ext_params_get_value,
    ext_params_value_to_text,
    ext_params_text_to_value,
    ext_params_flush,
};

/* ---- Extension: state (BSP1) ---- */

static size_t bs_encode_state_shadow(const BsClapPlugin *p, uint8_t *buf) {
    uint32_t n = p->meta->param_count;
    size_t body = BS_STATE_HEADER + (size_t)n * BS_STATE_ENTRY;
    buf[0] = 'B';
    buf[1] = 'S';
    buf[2] = 'P';
    buf[3] = '1';
    bs_put_u32_le(buf + 4, BS_STATE_VERSION);
    bs_put_u32_le(buf + 8, p->meta->id_hash);
    bs_put_u32_le(buf + 12, n);
    for (uint32_t i = 0; i < n; ++i) {
        size_t off = BS_STATE_HEADER + (size_t)i * BS_STATE_ENTRY;
        bs_put_u32_le(buf + off, p->meta->params[i].id);
        bs_put_u64_le(buf + off + 4, bs_au64_load(&p->param_bits[i]));
    }
    bs_put_u32_le(buf + body, bs_crc32(buf, body));
    return body + BS_STATE_TRAILER;
}

static bool CLAP_ABI ext_state_save(const clap_plugin_t *plugin, const clap_ostream_t *stream) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!stream || !stream->write) return false;
    uint8_t buf[BS_STATE_MAX_BYTES];
    size_t total = 0;
    if (p->handle != 0u && bs_ai32_load(&p->active) != 0 && bs_ai32_load(&p->processing) == 0 &&
        bs_au64_load(&p->param_dirty_mask) == 0u && bs_ensure_rt_thread()) {
        uint32_t sz = bs_plugin_state_size(p->handle);
        if (sz > 0u && sz <= sizeof(buf) && bs_plugin_state_save(p->handle, buf, sz) == BS_STATUS_OK) {
            total = sz;
        }
    }
    if (total == 0u) {
        total = bs_encode_state_shadow(p, buf);
    }
    size_t written = 0;
    while (written < total) {
        int64_t r = stream->write(stream, buf + written, total - written);
        if (r <= 0) return false;
        written += (size_t)r;
    }
    return true;
}

static bool CLAP_ABI ext_state_load(const clap_plugin_t *plugin, const clap_istream_t *stream) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (!stream || !stream->read) return false;
    uint8_t buf[BS_STATE_MAX_BYTES + 1];
    size_t got = 0;
    while (got < sizeof(buf)) {
        int64_t r = stream->read(stream, buf + got, sizeof(buf) - got);
        if (r < 0) return false;
        if (r == 0) break;
        got += (size_t)r;
    }
    if (got > BS_STATE_MAX_BYTES || got < BS_STATE_HEADER + BS_STATE_TRAILER) return false;
    if (buf[0] != 'B' || buf[1] != 'S' || buf[2] != 'P' || buf[3] != '1') return false;
    if (bs_get_u32_le(buf + 4) != BS_STATE_VERSION) return false;
    if (bs_get_u32_le(buf + 8) != p->meta->id_hash) return false;
    uint32_t count = bs_get_u32_le(buf + 12);
    if (count > BS_MAX_PARAMS) return false;
    size_t body = BS_STATE_HEADER + (size_t)count * BS_STATE_ENTRY;
    if (got != body + BS_STATE_TRAILER) return false;
    if (bs_crc32(buf, body) != bs_get_u32_le(buf + body)) return false;

    double staged[BS_MAX_PARAMS];
    bool has_staged[BS_MAX_PARAMS];
    memset(has_staged, 0, sizeof(has_staged));
    for (uint32_t i = 0; i < count; ++i) {
        size_t off = BS_STATE_HEADER + (size_t)i * BS_STATE_ENTRY;
        uint32_t pid = bs_get_u32_le(buf + off);
        double val = bs_bits_to_f64(bs_get_u64_le(buf + off + 4));
        if (!isfinite(val)) return false;
        int32_t idx = bs_find_param_idx(p->meta, pid);
        if (idx < 0) return false;
        staged[idx] = bs_snap_param(&p->meta->params[idx], val);
        has_staged[idx] = true;
    }

    if (p->handle != 0u && bs_ai32_load(&p->active) != 0 && bs_ai32_load(&p->processing) == 0 && bs_ensure_rt_thread()) {
        if (bs_plugin_state_load(p->handle, buf, got) != BS_STATUS_OK) {
            return false;
        }
        for (uint32_t i = 0; i < p->meta->param_count; ++i) {
            double v = 0.0;
            if (bs_plugin_get_param(p->handle, p->meta->params[i].id, &v) == BS_STATUS_OK) {
                bs_store_param(p, i, v);
            }
        }
        bs_au64_store(&p->param_dirty_mask, 0u);
        bs_ai32_store(&p->cached_latency, (int32_t)bs_plugin_latency(p->handle));
        bs_ai32_store(&p->cached_tail, (int32_t)bs_plugin_tail(p->handle));
    } else {
        uint64_t dirty = 0u;
        for (uint32_t i = 0; i < p->meta->param_count; ++i) {
            if (has_staged[i]) {
                bs_store_param(p, i, staged[i]);
                dirty |= (1ULL << i);
            }
        }
        if (dirty != 0u) {
            (void)bs_au64_or(&p->param_dirty_mask, dirty);
        }
    }
    if (p->host_params && p->host_params->rescan) {
        p->host_params->rescan(p->host, CLAP_PARAM_RESCAN_VALUES);
    }
    return true;
}

static const clap_plugin_state_t g_ext_state = {
    ext_state_save,
    ext_state_load,
};

/* ---- Extension: latency, tail, render ---- */

static uint32_t CLAP_ABI ext_latency_get(const clap_plugin_t *plugin) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    int32_t v = bs_ai32_load(&p->cached_latency);
    return v > 0 ? (uint32_t)v : 0u;
}

static const clap_plugin_latency_t g_ext_latency = { ext_latency_get };

static uint32_t CLAP_ABI ext_tail_get(const clap_plugin_t *plugin) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    int32_t v = bs_ai32_load(&p->cached_tail);
    return v > 0 ? (uint32_t)v : 0u;
}

static const clap_plugin_tail_t g_ext_tail = { ext_tail_get };

static bool CLAP_ABI ext_render_has_hard_rt(const clap_plugin_t *plugin) {
    (void)plugin;
    return false;
}

static bool CLAP_ABI ext_render_set(const clap_plugin_t *plugin, clap_plugin_render_mode mode) {
    (void)plugin;
    return mode == CLAP_RENDER_REALTIME || mode == CLAP_RENDER_OFFLINE;
}

static const clap_plugin_render_t g_ext_render = {
    ext_render_has_hard_rt,
    ext_render_set,
};

/* ---- Plugin lifecycle ---- */

static void bs_free_scratch(BsClapPlugin *p) {
    free(p->scratch_in_l);
    free(p->scratch_in_r);
    free(p->scratch_out_l);
    free(p->scratch_out_r);
    free(p->ev_buf);
    p->scratch_in_l = NULL;
    p->scratch_in_r = NULL;
    p->scratch_out_l = NULL;
    p->scratch_out_r = NULL;
    p->ev_buf = NULL;
    p->scratch_cap = 0u;
}

static bool CLAP_ABI plg_init(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (p->host && p->host->get_extension) {
        p->host_params = (const clap_host_params_t *)p->host->get_extension(p->host, CLAP_EXT_PARAMS);
        p->host_latency = (const clap_host_latency_t *)p->host->get_extension(p->host, CLAP_EXT_LATENCY);
    }
    return true;
}

static void CLAP_ABI plg_destroy(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (!p) return;
    if (p->handle != 0u && bs_ensure_rt_thread()) {
        (void)bs_plugin_destroy(p->handle);
        p->handle = 0u;
    }
    bs_free_scratch(p);
    free(p);
}

static bool CLAP_ABI plg_activate(const clap_plugin_t *plugin, double sample_rate,
                                  uint32_t min_frames_count, uint32_t max_frames_count) {
    (void)min_frames_count;
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (!isfinite(sample_rate) || sample_rate <= 0.0) {
        return false;
    }
    if (!bs_ensure_rt_thread()) return false;
    /* Clamp extreme host/validator probe rates (e.g. 1234.57 Hz) into SampleRate's 8..768 kHz range. */
    double clamped_sr = sample_rate < 8000.0 ? 8000.0 : (sample_rate > 768000.0 ? 768000.0 : sample_rate);
    uint32_t sr = (uint32_t)floor(clamped_sr + 0.5);
    uint32_t cap = max_frames_count > BS_DEFAULT_SCRATCH ? max_frames_count : BS_DEFAULT_SCRATCH;
    if (cap > 65536u) cap = 65536u;

    bool reuse = (p->handle != 0u && p->sample_rate == sr);
    if (p->handle != 0u && !reuse) {
        (void)bs_plugin_destroy(p->handle);
        p->handle = 0u;
    }
    bs_free_scratch(p);

    p->scratch_in_l = (float *)calloc(cap, sizeof(float));
    p->scratch_in_r = (float *)calloc(cap, sizeof(float));
    p->scratch_out_l = (float *)calloc(cap, sizeof(float));
    p->scratch_out_r = (float *)calloc(cap, sizeof(float));
    p->ev_buf = (sounds_plugins_PluginEvent *)calloc(BS_MAX_EVENTS, sizeof(sounds_plugins_PluginEvent));
    if (!p->scratch_in_l || !p->scratch_in_r || !p->scratch_out_l || !p->scratch_out_r || !p->ev_buf) {
        bs_free_scratch(p);
        return false;
    }
    p->scratch_cap = cap;

    uint64_t h = reuse ? p->handle : 0u;
    if (reuse) {
        for (uint32_t i = 0; i < p->meta->param_count; ++i) {
            double v = bs_load_param(p, i);
            double cur = 0.0;
            if (bs_plugin_get_param(h, p->meta->params[i].id, &cur) != BS_STATUS_OK || cur != v) {
                (void)bs_plugin_set_param(h, p->meta->params[i].id, v);
            }
        }
        if (bs_plugin_reset(h) != BS_STATUS_OK) {
            (void)bs_plugin_destroy(h);
            p->handle = 0u;
            h = 0u;
            reuse = false;
        }
    }
    if (!reuse) {
        h = bs_plugin_create(p->meta->index, sr, cap, p->seed);
        if (h == 0u) {
            bs_free_scratch(p);
            return false;
        }
        for (uint32_t i = 0; i < p->meta->param_count; ++i) {
            double v = bs_load_param(p, i);
            if (v != p->meta->params[i].def_val) {
                (void)bs_plugin_set_param(h, p->meta->params[i].id, v);
            }
        }
    }
    bs_au64_store(&p->param_dirty_mask, 0u);
    p->handle = h;
    p->sample_rate = sr;
    p->has_transport = false;
    uint32_t lat = bs_plugin_latency(h);
    uint32_t tl = bs_plugin_tail(h);
    int32_t prev_lat = bs_ai32_load(&p->cached_latency);
    bs_ai32_store(&p->cached_latency, (int32_t)lat);
    bs_ai32_store(&p->cached_tail, (int32_t)tl);
    bs_ai32_store(&p->active, 1);
    if ((int32_t)lat != prev_lat && p->host_latency && p->host_latency->changed) {
        p->host_latency->changed(p->host);
    }
    return true;
}

static void CLAP_ABI plg_deactivate(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    bs_ai32_store(&p->processing, 0);
    bs_ai32_store(&p->active, 0);
    /* Retain p->handle across same-rate deactivate/activate cycles so prepared
     * DSP tables (such as FFT-partitioned IRs) are reset instead of rebuilt;
     * plg_activate destroys it on sample-rate change and plg_destroy frees it. */
    bs_free_scratch(p);
}

static bool CLAP_ABI plg_start_processing(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (p->handle == 0u || bs_ai32_load(&p->active) == 0) return false;
    if (!bs_ensure_rt_thread()) return false;
    bs_ai32_store(&p->processing, 1);
    return true;
}

static void CLAP_ABI plg_stop_processing(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    bs_ai32_store(&p->processing, 0);
}

static void CLAP_ABI plg_reset(const clap_plugin_t *plugin) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (p->handle == 0u || bs_ai32_load(&p->active) == 0) return;
    if (!bs_ensure_rt_thread()) return;
    (void)bs_plugin_reset(p->handle);
}

static clap_process_status CLAP_ABI plg_process(const clap_plugin_t *plugin,
                                                const clap_process_t *process) {
    BsClapPlugin *p = (BsClapPlugin *)plugin->plugin_data;
    if (!process || p->handle == 0u || bs_ai32_load(&p->active) == 0 || !p->ev_buf) return CLAP_PROCESS_ERROR;
    if (!bs_ensure_rt_thread()) return CLAP_PROCESS_ERROR;

    const uint32_t frames = process->frames_count;
    const bool is_fx = p->meta->in_ch > 0u;

    float *host_out_l = NULL;
    float *host_out_r = NULL;
    if (frames > 0u) {
        if (process->audio_outputs_count < 1u || !process->audio_outputs ||
            process->audio_outputs[0].channel_count < 2u || !process->audio_outputs[0].data32) {
            return CLAP_PROCESS_ERROR;
        }
        host_out_l = process->audio_outputs[0].data32[0];
        host_out_r = process->audio_outputs[0].data32[1];
        if (!host_out_l || !host_out_r) return CLAP_PROCESS_ERROR;
    }

    const float *host_in_l = NULL;
    const float *host_in_r = NULL;
    if (is_fx && frames > 0u) {
        if (process->audio_inputs_count >= 1u && process->audio_inputs &&
            process->audio_inputs[0].channel_count >= 2u && process->audio_inputs[0].data32) {
            host_in_l = process->audio_inputs[0].data32[0];
            host_in_r = process->audio_inputs[0].data32[1];
        }
    }

    const clap_input_events_t *in_ev = process->in_events;
    const uint32_t total_ev = in_ev ? in_ev->size(in_ev) : 0u;
    uint32_t ev_cursor = 0u;

    if (frames == 0u) {
        size_t count = 0;
        bs_drain_dirty_params(p, p->ev_buf, &count);
        for (uint32_t i = 0; i < total_ev; ++i) {
            bs_translate_clap_event(p, in_ev->get(in_ev, i), 0u, p->ev_buf, &count);
        }
        float dil = 0.0f, dir = 0.0f, dol = 0.0f, dor = 0.0f;
        float meters[3] = { 0.0f, 0.0f, 0.0f };
        int32_t rc = bs_plugin_process(p->handle, p->ev_buf, count,
                                       &dil, 0u, &dir, 0u,
                                       &dol, 0u, &dor, 0u,
                                       meters, 3u);
        if (rc != BS_STATUS_OK || bs_plug_rt_last_trap_code() != 0) {
            return CLAP_PROCESS_ERROR;
        }
        return CLAP_PROCESS_CONTINUE;
    }

    const uintptr_t span = (uintptr_t)frames * sizeof(float);
    const uintptr_t pol = (uintptr_t)host_out_l, por = (uintptr_t)host_out_r;
    const bool out_aliased = !(pol + span <= por || por + span <= pol);
    bool io_aliased = false;
    if (is_fx) {
        if (!host_in_l || !host_in_r) {
            io_aliased = true;
        } else {
            const uintptr_t pil = (uintptr_t)host_in_l, pir = (uintptr_t)host_in_r;
            io_aliased = !(pil + span <= pol || pol + span <= pil) ||
                         !(pil + span <= por || por + span <= pil) ||
                         !(pir + span <= pol || pol + span <= pir) ||
                         !(pir + span <= por || por + span <= pir);
        }
    }

    uint32_t pos = 0u;
    bool first_chunk = true;
    while (pos < frames) {
        uint32_t n = frames - pos;
        if (n > p->scratch_cap) n = p->scratch_cap;

        size_t count = 0;
        if (first_chunk) {
            bs_drain_dirty_params(p, p->ev_buf, &count);
            if (process->transport &&
                (process->transport->flags & CLAP_TRANSPORT_HAS_TEMPO) != 0u &&
                isfinite(process->transport->tempo) &&
                process->transport->tempo >= 20.0 && process->transport->tempo <= 400.0) {
                uint8_t playing = (process->transport->flags & CLAP_TRANSPORT_IS_PLAYING) != 0u ? 1u : 0u;
                if (!p->has_transport ||
                    fabs(process->transport->tempo - p->last_tempo) > 1e-4 ||
                    playing != p->last_playing) {
                    p->last_tempo = process->transport->tempo;
                    p->last_playing = playing;
                    p->has_transport = true;
                    bs_push_ev(p->ev_buf, &count, 0u, BS_EV_TRANSPORT, 0u, playing, 0u, 0u,
                               BS_EV_FLAG_FLOAT, process->transport->tempo);
                }
            }
            first_chunk = false;
        }

        while (ev_cursor < total_ev) {
            const clap_event_header_t *hdr = in_ev->get(in_ev, ev_cursor);
            if (!hdr) { ++ev_cursor; continue; }
            if (hdr->time >= pos + n && pos + n < frames) break;
            uint32_t off = hdr->time <= pos ? 0u : (hdr->time - pos);
            if (off >= n) off = n - 1u;
            bs_translate_clap_event(p, hdr, off, p->ev_buf, &count);
            ++ev_cursor;
        }

        const float *in_l = p->scratch_in_l;
        const float *in_r = p->scratch_in_r;
        size_t in_len = 0u;
        if (is_fx) {
            in_len = n;
            if (io_aliased) {
                if (host_in_l) memcpy(p->scratch_in_l, host_in_l + pos, n * sizeof(float));
                else memset(p->scratch_in_l, 0, n * sizeof(float));
                if (host_in_r) memcpy(p->scratch_in_r, host_in_r + pos, n * sizeof(float));
                else memset(p->scratch_in_r, 0, n * sizeof(float));
            } else {
                in_l = host_in_l + pos;
                in_r = host_in_r + pos;
            }
        }

        float *out_l = out_aliased ? p->scratch_out_l : (host_out_l + pos);
        float *out_r = out_aliased ? p->scratch_out_r : (host_out_r + pos);
        float meters[3] = { 0.0f, 0.0f, 0.0f };
        uint32_t saved_fp = bs_ftz_enter();
        int32_t rc = bs_plugin_process(p->handle, p->ev_buf, count,
                                       in_l, in_len, in_r, in_len,
                                       out_l, n, out_r, n,
                                       meters, 3u);
        bs_ftz_leave(saved_fp);
        if (rc != BS_STATUS_OK || bs_plug_rt_last_trap_code() != 0) {
            memset(host_out_l + pos, 0, n * sizeof(float));
            if (!out_aliased) memset(host_out_r + pos, 0, n * sizeof(float));
            return CLAP_PROCESS_ERROR;
        }
        if (out_aliased) {
            memcpy(host_out_l + pos, p->scratch_out_l, n * sizeof(float));
        }
        pos += n;
    }
    return CLAP_PROCESS_CONTINUE;
}

static const void *CLAP_ABI plg_get_extension(const clap_plugin_t *plugin, const char *id) {
    const BsClapPlugin *p = (const BsClapPlugin *)plugin->plugin_data;
    if (!id) return NULL;
    if (strcmp(id, CLAP_EXT_AUDIO_PORTS) == 0) return &g_ext_audio_ports;
    if (strcmp(id, CLAP_EXT_NOTE_PORTS) == 0 && p->meta->has_midi != 0u) return &g_ext_note_ports;
    if (strcmp(id, CLAP_EXT_PARAMS) == 0) return &g_ext_params;
    if (strcmp(id, CLAP_EXT_STATE) == 0) return &g_ext_state;
    if (strcmp(id, CLAP_EXT_LATENCY) == 0) return &g_ext_latency;
    if (strcmp(id, CLAP_EXT_TAIL) == 0) return &g_ext_tail;
    if (strcmp(id, CLAP_EXT_RENDER) == 0) return &g_ext_render;
    return NULL;
}

static void CLAP_ABI plg_on_main_thread(const clap_plugin_t *plugin) {
    (void)plugin;
}

/* ---- Factory ---- */

static uint32_t CLAP_ABI fac_get_plugin_count(const clap_plugin_factory_t *factory) {
    (void)factory;
    return g_plugin_count;
}

static const clap_plugin_descriptor_t *CLAP_ABI fac_get_plugin_descriptor(
    const clap_plugin_factory_t *factory, uint32_t index) {
    (void)factory;
    if (index >= g_plugin_count) return NULL;
    return &g_metas[index].desc;
}

static const clap_plugin_t *CLAP_ABI fac_create_plugin(const clap_plugin_factory_t *factory,
                                                       const clap_host_t *host,
                                                       const char *plugin_id) {
    (void)factory;
    if (!host || !plugin_id || !clap_version_is_compatible(host->clap_version)) {
        return NULL;
    }
    const BsPluginMeta *meta = NULL;
    for (uint32_t i = 0; i < g_plugin_count; ++i) {
        if (strcmp(g_metas[i].id, plugin_id) == 0) {
            meta = &g_metas[i];
            break;
        }
    }
    if (!meta) return NULL;

    BsClapPlugin *p = (BsClapPlugin *)calloc(1, sizeof(BsClapPlugin));
    if (!p) return NULL;
    p->host = host;
    p->meta = meta;
    uint32_t seq = (uint32_t)bs_ai32_add(&g_seed_seq, 1);
    p->seed = 0xB500D000ULL ^ ((uint64_t)meta->id_hash << 16) ^ (uint64_t)seq;
    for (uint32_t i = 0; i < meta->param_count; ++i) {
        bs_store_param(p, i, meta->params[i].def_val);
    }
    p->plugin.desc = &meta->desc;
    p->plugin.plugin_data = p;
    p->plugin.init = plg_init;
    p->plugin.destroy = plg_destroy;
    p->plugin.activate = plg_activate;
    p->plugin.deactivate = plg_deactivate;
    p->plugin.start_processing = plg_start_processing;
    p->plugin.stop_processing = plg_stop_processing;
    p->plugin.reset = plg_reset;
    p->plugin.process = plg_process;
    p->plugin.get_extension = plg_get_extension;
    p->plugin.on_main_thread = plg_on_main_thread;
    return &p->plugin;
}

static const clap_plugin_factory_t g_plugin_factory = {
    fac_get_plugin_count,
    fac_get_plugin_descriptor,
    fac_create_plugin,
};

/* ---- Entry hooks ---- */

bool CLAP_ABI bs_clap_entry_init(const char *plugin_path) {
    (void)plugin_path;
    if (g_init_count > 0) {
        ++g_init_count;
        return true;
    }
#if defined(__APPLE__)
    /* Keep this image mapped if host worker threads outlive dlclose():
     * Blood's runtime bs_plug_rt_thread_enter() registers a pthread_key destructor. */
    {
        Dl_info info;
        if (dladdr((const void *)&bs_clap_entry_init, &info) != 0 && info.dli_fname) {
            (void)dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE);
        }
    }
#endif
    if (!bs_ensure_rt_thread()) return false;
    if (bs_plugin_abi_version() != 1u) return false;

    uint32_t n = bs_plugin_count();
    if (n > BS_MAX_PLUGINS) n = BS_MAX_PLUGINS;
    memset(g_metas, 0, sizeof(g_metas));

    for (uint32_t i = 0; i < n; ++i) {
        BsPluginMeta *m = &g_metas[i];
        uint32_t d[10] = { 0 };
        if (bs_plugin_info(i, d, 10u,
                           (uint8_t *)m->id, sizeof(m->id),
                           (uint8_t *)m->name, sizeof(m->name),
                           (uint8_t *)m->cat, sizeof(m->cat),
                           (uint8_t *)m->desc_text, sizeof(m->desc_text)) != BS_STATUS_OK) {
            return false;
        }
        m->index = i;
        m->kind = d[0];
        m->in_ch = d[1];
        m->out_ch = d[2];
        m->has_midi = d[3];
        m->param_count = d[4] > BS_MAX_PARAMS ? BS_MAX_PARAMS : d[4];
        m->preset_count = d[5];
        m->au_type = d[6];
        m->au_subtype = d[7];
        m->au_mfr = d[8];
        m->feature_flags = d[9];
        m->id_hash = bs_fnv1a_32(m->id);
        bs_fill_features(m);

        for (uint32_t pi = 0; pi < m->param_count; ++pi) {
            BsParamMeta *pm = &m->params[pi];
            uint32_t mu[2] = { 0 };
            double mf[3] = { 0.0, 1.0, 0.0 };
            if (bs_plugin_param_info(i, pi, mu, 2u, mf, 3u,
                                     (uint8_t *)pm->name, sizeof(pm->name),
                                     (uint8_t *)pm->unit, sizeof(pm->unit),
                                     (uint8_t *)pm->module, sizeof(pm->module)) != BS_STATUS_OK) {
                return false;
            }
            pm->id = mu[0];
            pm->flags = mu[1];
            pm->min_val = mf[0];
            pm->max_val = mf[1];
            pm->def_val = mf[2];
        }

        m->desc.clap_version = (clap_version_t)CLAP_VERSION;
        m->desc.id = m->id;
        m->desc.name = m->name;
        m->desc.vendor = "Anomaly";
        m->desc.url = "https://github.com/anomalyco/blood-sound";
        m->desc.manual_url = "https://github.com/anomalyco/blood-sound/blob/main/plugins/README.md";
        m->desc.support_url = "https://github.com/anomalyco/blood-sound/issues";
        m->desc.version = "0.5.0";
        m->desc.description = m->desc_text;
        m->desc.features = m->features;
    }

    g_plugin_count = n;
    g_init_count = 1;
    return true;
}

void CLAP_ABI bs_clap_entry_deinit(void) {
    if (g_init_count <= 0) return;
    --g_init_count;
    if (g_init_count == 0) {
        g_plugin_count = 0;
        memset(g_metas, 0, sizeof(g_metas));
    }
}

const void *CLAP_ABI bs_clap_entry_get_factory(const char *factory_id) {
    if (!factory_id) return NULL;
    if (strcmp(factory_id, CLAP_PLUGIN_FACTORY_ID) == 0) {
        return &g_plugin_factory;
    }
    return NULL;
}

bool bs_clap_get_auv2_codes(uint32_t index, char au_type[5], char au_subt[5]) {
    if (index >= g_plugin_count || !au_type || !au_subt) return false;
    uint32_t t = g_metas[index].au_type;
    uint32_t s = g_metas[index].au_subtype;
    au_type[0] = (char)((t >> 24) & 0xFFu);
    au_type[1] = (char)((t >> 16) & 0xFFu);
    au_type[2] = (char)((t >> 8) & 0xFFu);
    au_type[3] = (char)(t & 0xFFu);
    au_type[4] = '\0';
    au_subt[0] = (char)((s >> 24) & 0xFFu);
    au_subt[1] = (char)((s >> 16) & 0xFFu);
    au_subt[2] = (char)((s >> 8) & 0xFFu);
    au_subt[3] = (char)(s & 0xFFu);
    au_subt[4] = '\0';
    return true;
}
