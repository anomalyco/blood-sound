/*
 * bs_lv2.c: pure C11 LV2 wrapper over libbs_plugins.a (bs_plugin_*).
 *
 * Port layout for each plugin (matches bs_lv2_gen_ttl.c):
 *   Instruments:
 *     0: midi_in (LV2 Atom Sequence input, MIDI events)
 *     1: out_l   (Audio output)
 *     2: out_r   (Audio output)
 *     3: latency (Control output, lv2:reportsLatency; present when has_latency)
 *     N..: control input ports for params 0..param_count-1
 *   Effects:
 *     0: in_l    (Audio input)
 *     1: in_r    (Audio input)
 *     2: out_l   (Audio output)
 *     3: out_r   (Audio output)
 *     4: latency (Control output, lv2:reportsLatency; present when has_latency)
 *     N..: control input ports for params 0..param_count-1
 */

#include "bs_plugins.h"

#include <lv2/atom/atom.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#  include <dlfcn.h>
#endif

#define BS_LV2_URI_PREFIX "https://anoma.ly/plugins/blood-sound/"
#define BS_CLAP_ID_PREFIX "ly.anoma.blood-sound."
#define BS_FEAT_HAS_LATENCY 1048576u
#define BS_LV2_MAX_PLUGINS 256
#define BS_LV2_MAX_PARAMS 48
#define BS_LV2_MAX_EVENTS 512
#define BS_LV2_SCRATCH 4096

enum {
    BS_EV_NOTE_OFF = 0,
    BS_EV_NOTE_ON = 1,
    BS_EV_CC = 3,
    BS_EV_PITCH_BEND = 4,
    BS_EV_CHANNEL_PRESSURE = 5,
    BS_EV_POLY_PRESSURE = 6,
    BS_EV_PARAM_VALUE = 7,
    BS_EV_ALL_NOTES_OFF = 8,
    BS_EV_ALL_SOUND_OFF = 9,
    BS_EV_FLAG_FLOAT = 1u
};

typedef struct {
    uint32_t index;
    uint32_t kind;
    uint32_t param_count;
    uint32_t param_ids[BS_LV2_MAX_PARAMS];
    float param_defs[BS_LV2_MAX_PARAMS];
    bool has_latency;
    char uri[160];
    LV2_Descriptor desc;
} BsLv2Meta;

typedef struct {
    const BsLv2Meta *meta;
    uint64_t handle;
    uint32_t latency_frames;
    LV2_URID midi_event_urid;
    const LV2_Atom_Sequence *midi_in;
    const float *in_l;
    const float *in_r;
    float *out_l;
    float *out_r;
    float *latency_out;
    const float *ctrl[BS_LV2_MAX_PARAMS];
    float last_ctrl[BS_LV2_MAX_PARAMS];
    bool ctrl_init;
    float scratch_il[BS_LV2_SCRATCH];
    float scratch_ir[BS_LV2_SCRATCH];
    float scratch_ol[BS_LV2_SCRATCH];
    float scratch_or[BS_LV2_SCRATCH];
    sounds_plugins_PluginEvent ev_buf[BS_LV2_MAX_EVENTS];
} BsLv2Inst;

static BsLv2Meta g_lv2_metas[BS_LV2_MAX_PLUGINS];
static uint32_t g_lv2_count = 0;
static bool g_lv2_ready = false;
static _Thread_local bool g_lv2_tls_entered = false;

static inline bool lv2_ensure_thread(void) {
    if (g_lv2_tls_entered) return true;
    if (bs_plug_rt_thread_enter() == 0) {
        g_lv2_tls_entered = true;
        return true;
    }
    return false;
}

static inline bool lv2_ranges_overlap(const float *a, const float *b, uint32_t n) {
    if (!a || !b || n == 0u) return false;
    uintptr_t pa = (uintptr_t)a;
    uintptr_t pb = (uintptr_t)b;
    uintptr_t sz = (uintptr_t)n * sizeof(float);
    return !(pa + sz <= pb || pb + sz <= pa);
}

static LV2_Handle lv2_instantiate(const LV2_Descriptor *descriptor,
                                  double rate,
                                  const char *bundle_path,
                                  const LV2_Feature *const *features) {
    (void)bundle_path;
    if (!descriptor || !isfinite(rate) || rate <= 0.0) return NULL;
    if (rate < 8000.0) rate = 8000.0;
    if (rate > 768000.0) rate = 768000.0;
    if (!lv2_ensure_thread()) return NULL;

    const BsLv2Meta *meta = NULL;
    for (uint32_t i = 0; i < g_lv2_count; ++i) {
        if (strcmp(g_lv2_metas[i].uri, descriptor->URI) == 0) {
            meta = &g_lv2_metas[i];
            break;
        }
    }
    if (!meta) return NULL;

    LV2_URID_Map *map = NULL;
    if (features) {
        for (int i = 0; features[i]; ++i) {
            if (strcmp(features[i]->URI, LV2_URID__map) == 0) {
                map = (LV2_URID_Map *)features[i]->data;
            }
        }
    }

    uint32_t sr = (uint32_t)floor(rate + 0.5);
    uint64_t h = bs_plugin_create(meta->index, sr, BS_LV2_SCRATCH, 0x1F2000ULL + meta->index);
    if (h == 0u) return NULL;

    BsLv2Inst *inst = (BsLv2Inst *)calloc(1, sizeof(BsLv2Inst));
    if (!inst) {
        (void)bs_plugin_destroy(h);
        return NULL;
    }
    inst->meta = meta;
    inst->handle = h;
    inst->latency_frames = bs_plugin_latency(h);
    if (map && map->map) {
        inst->midi_event_urid = map->map(map->handle, LV2_MIDI__MidiEvent);
    }
    for (uint32_t i = 0; i < meta->param_count; ++i) {
        inst->last_ctrl[i] = meta->param_defs[i];
    }
    return (LV2_Handle)inst;
}

static void lv2_connect_port(LV2_Handle instance, uint32_t port, void *data) {
    BsLv2Inst *inst = (BsLv2Inst *)instance;
    const BsLv2Meta *m = inst->meta;
    uint32_t base = 0u;
    if (m->kind == 0u) {
        if (port == 0u) { inst->midi_in = (const LV2_Atom_Sequence *)data; return; }
        if (port == 1u) { inst->out_l = (float *)data; return; }
        if (port == 2u) { inst->out_r = (float *)data; return; }
        base = 3u;
    } else {
        if (port == 0u) { inst->in_l = (const float *)data; return; }
        if (port == 1u) { inst->in_r = (const float *)data; return; }
        if (port == 2u) { inst->out_l = (float *)data; return; }
        if (port == 3u) { inst->out_r = (float *)data; return; }
        base = 4u;
    }
    if (m->has_latency) {
        if (port == base) { inst->latency_out = (float *)data; return; }
        ++base;
    }
    if (port >= base && (port - base) < m->param_count) {
        inst->ctrl[port - base] = (const float *)data;
    }
}

static void lv2_activate(LV2_Handle instance) {
    BsLv2Inst *inst = (BsLv2Inst *)instance;
    if (!lv2_ensure_thread()) return;
    (void)bs_plugin_reset(inst->handle);
    inst->ctrl_init = false;
}

static void lv2_push_ev(BsLv2Inst *inst, size_t *cnt, uint32_t off, uint8_t kind,
                        uint8_t ch, uint8_t d1, uint8_t d2, uint32_t pid,
                        uint32_t flags, double val) {
    if (*cnt >= BS_LV2_MAX_EVENTS) return;
    sounds_plugins_PluginEvent *e = &inst->ev_buf[(*cnt)++];
    e->offset = off;
    e->kind = kind;
    e->channel = ch;
    e->data1 = d1;
    e->data2 = d2;
    e->param_id = pid;
    e->flags = flags;
    e->value = val;
}

static void lv2_run(LV2_Handle instance, uint32_t n_samples) {
    BsLv2Inst *inst = (BsLv2Inst *)instance;
    const BsLv2Meta *m = inst->meta;
    if (inst->latency_out) {
        *inst->latency_out = (float)inst->latency_frames;
    }
    if (!lv2_ensure_thread()) return;

    const bool is_fx = m->kind != 0u;
    uint32_t pos = 0u;
    bool first = true;
    do {
        uint32_t n = n_samples - pos;
        if (n > BS_LV2_SCRATCH) n = BS_LV2_SCRATCH;
        size_t cnt = 0;
        if (first) {
            for (uint32_t i = 0; i < m->param_count; ++i) {
                if (!inst->ctrl[i]) continue;
                float v = *inst->ctrl[i];
                if (!isfinite(v)) continue;
                if (!inst->ctrl_init || v != inst->last_ctrl[i]) {
                    inst->last_ctrl[i] = v;
                    lv2_push_ev(inst, &cnt, 0u, BS_EV_PARAM_VALUE, 0u, 0u, 0u,
                                m->param_ids[i], BS_EV_FLAG_FLOAT, (double)v);
                }
            }
            inst->ctrl_init = true;
            first = false;
        }
        if (!is_fx && inst->midi_in && inst->midi_event_urid != 0u && n > 0u) {
            LV2_ATOM_SEQUENCE_FOREACH(inst->midi_in, ev) {
                if (ev->body.type != inst->midi_event_urid || ev->body.size < 2u) continue;
                int64_t f = ev->time.frames;
                if (f < (int64_t)pos || f >= (int64_t)(pos + n)) continue;
                uint32_t off = (uint32_t)(f - (int64_t)pos);
                const uint8_t *msg = (const uint8_t *)(ev + 1);
                uint8_t st = msg[0] & 0xF0u;
                uint8_t ch = msg[0] & 0x0Fu;
                uint8_t d1 = msg[1] & 0x7Fu;
                uint8_t d2 = ev->body.size >= 3u ? (msg[2] & 0x7Fu) : 0u;
                if (st == 0x80u || (st == 0x90u && d2 == 0u)) {
                    lv2_push_ev(inst, &cnt, off, BS_EV_NOTE_OFF, ch, d1, d2, 0u, 0u, (double)d2 / 127.0);
                } else if (st == 0x90u) {
                    lv2_push_ev(inst, &cnt, off, BS_EV_NOTE_ON, ch, d1, d2, 0u, 0u, (double)d2 / 127.0);
                } else if (st == 0xA0u) {
                    lv2_push_ev(inst, &cnt, off, BS_EV_POLY_PRESSURE, ch, d1, d2, 0u, BS_EV_FLAG_FLOAT, (double)d2 / 127.0);
                } else if (st == 0xB0u) {
                    if (d1 == 120u) lv2_push_ev(inst, &cnt, off, BS_EV_ALL_SOUND_OFF, ch, d1, d2, 0u, 0u, 0.0);
                    else if (d1 == 123u) lv2_push_ev(inst, &cnt, off, BS_EV_ALL_NOTES_OFF, ch, d1, d2, 0u, 0u, 0.0);
                    else lv2_push_ev(inst, &cnt, off, BS_EV_CC, ch, d1, d2, 0u, BS_EV_FLAG_FLOAT, (double)d2 / 127.0);
                } else if (st == 0xD0u) {
                    lv2_push_ev(inst, &cnt, off, BS_EV_CHANNEL_PRESSURE, ch, 0u, d1, 0u, BS_EV_FLAG_FLOAT, (double)d1 / 127.0);
                } else if (st == 0xE0u) {
                    int32_t b = (int32_t)d1 | ((int32_t)d2 << 7);
                    lv2_push_ev(inst, &cnt, off, BS_EV_PITCH_BEND, ch, 0u, 0u, 0u, BS_EV_FLAG_FLOAT, (double)(b - 8192) / 8192.0);
                }
            }
        }

        float meters[3] = { 0.0f, 0.0f, 0.0f };
        if (n == 0u) {
            if (cnt > 0u) {
                (void)bs_plugin_process(inst->handle, inst->ev_buf, cnt,
                                        inst->scratch_il, 0u, inst->scratch_ir, 0u,
                                        inst->scratch_ol, 0u, inst->scratch_or, 0u,
                                        meters, 3u);
            }
            break;
        }
        if (!inst->out_l || !inst->out_r) break;

        float *hol = inst->out_l + pos;
        float *hor = inst->out_r + pos;
        const float *hil = (is_fx && inst->in_l) ? (inst->in_l + pos) : NULL;
        const float *hir = (is_fx && inst->in_r) ? (inst->in_r + pos) : NULL;
        bool out_alias = lv2_ranges_overlap(hol, hor, n);
        bool io_alias = is_fx && (!hil || !hir ||
                                  lv2_ranges_overlap(hil, hol, n) || lv2_ranges_overlap(hil, hor, n) ||
                                  lv2_ranges_overlap(hir, hol, n) || lv2_ranges_overlap(hir, hor, n));
        const float *il = inst->scratch_il;
        const float *ir = inst->scratch_ir;
        size_t in_len = 0u;
        if (is_fx) {
            in_len = n;
            if (io_alias) {
                if (hil) memcpy(inst->scratch_il, hil, n * sizeof(float));
                else memset(inst->scratch_il, 0, n * sizeof(float));
                if (hir) memcpy(inst->scratch_ir, hir, n * sizeof(float));
                else memset(inst->scratch_ir, 0, n * sizeof(float));
            } else {
                il = hil;
                ir = hir;
            }
        }
        float *ol = out_alias ? inst->scratch_ol : hol;
        float *or_ = out_alias ? inst->scratch_or : hor;
        int32_t rc = bs_plugin_process(inst->handle, inst->ev_buf, cnt,
                                       il, in_len, ir, in_len,
                                       ol, n, or_, n, meters, 3u);
        if (rc != 0 || bs_plug_rt_last_trap_code() != 0) {
            memset(hol, 0, n * sizeof(float));
            if (!out_alias) memset(hor, 0, n * sizeof(float));
        } else if (out_alias) {
            memcpy(hol, inst->scratch_ol, n * sizeof(float));
        }
        pos += n;
    } while (pos < n_samples);
}

static void lv2_deactivate(LV2_Handle instance) {
    (void)instance;
}

static void lv2_cleanup(LV2_Handle instance) {
    BsLv2Inst *inst = (BsLv2Inst *)instance;
    if (!inst) return;
    if (inst->handle != 0u && lv2_ensure_thread()) {
        (void)bs_plugin_destroy(inst->handle);
    }
    free(inst);
}

static const void *lv2_extension_data(const char *uri) {
    (void)uri;
    return NULL;
}

static void lv2_init_once(void) {
    if (g_lv2_ready) return;
#if defined(__APPLE__)
    /* Keep this image mapped if host worker threads outlive dlclose():
     * Blood's runtime bs_plug_rt_thread_enter() registers a pthread_key destructor. */
    {
        Dl_info info;
        if (dladdr((const void *)&lv2_init_once, &info) != 0 && info.dli_fname) {
            (void)dlopen(info.dli_fname, RTLD_LAZY | RTLD_NOLOAD | RTLD_NODELETE);
        }
    }
#endif
    if (!lv2_ensure_thread()) return;
    uint32_t n = bs_plugin_count();
    if (n > BS_LV2_MAX_PLUGINS) n = BS_LV2_MAX_PLUGINS;
    size_t pre_len = strlen(BS_CLAP_ID_PREFIX);
    for (uint32_t i = 0; i < n; ++i) {
        BsLv2Meta *m = &g_lv2_metas[i];
        uint32_t d[10] = { 0 };
        char id[128] = { 0 };
        char nm[64] = { 0 };
        char ct[32] = { 0 };
        char ds[64] = { 0 };
        if (bs_plugin_info(i, d, 10u, (uint8_t *)id, sizeof(id),
                           (uint8_t *)nm, sizeof(nm),
                           (uint8_t *)ct, sizeof(ct),
                           (uint8_t *)ds, sizeof(ds)) != 0) {
            continue;
        }
        const char *slug = strncmp(id, BS_CLAP_ID_PREFIX, pre_len) == 0 ? (id + pre_len) : id;
        m->index = i;
        m->kind = d[0];
        m->param_count = d[4] > BS_LV2_MAX_PARAMS ? BS_LV2_MAX_PARAMS : d[4];
        m->has_latency = (d[9] & BS_FEAT_HAS_LATENCY) != 0u;
        snprintf(m->uri, sizeof(m->uri), "%s%s", BS_LV2_URI_PREFIX, slug);
        for (uint32_t pi = 0; pi < m->param_count; ++pi) {
            uint32_t mu[2] = { 0 };
            double mf[3] = { 0.0, 1.0, 0.0 };
            uint8_t pn[8], pu[8], pm[8];
            if (bs_plugin_param_info(i, pi, mu, 2u, mf, 3u, pn, sizeof(pn), pu, sizeof(pu), pm, sizeof(pm)) == 0) {
                m->param_ids[pi] = mu[0];
                m->param_defs[pi] = (float)mf[2];
            }
        }
        m->desc.URI = m->uri;
        m->desc.instantiate = lv2_instantiate;
        m->desc.connect_port = lv2_connect_port;
        m->desc.activate = lv2_activate;
        m->desc.run = lv2_run;
        m->desc.deactivate = lv2_deactivate;
        m->desc.cleanup = lv2_cleanup;
        m->desc.extension_data = lv2_extension_data;
    }
    g_lv2_count = n;
    g_lv2_ready = true;
}

LV2_SYMBOL_EXPORT
const LV2_Descriptor *lv2_descriptor(uint32_t index) {
    lv2_init_once();
    if (index >= g_lv2_count) return NULL;
    return &g_lv2_metas[index].desc;
}
