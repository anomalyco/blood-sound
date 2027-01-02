// dsp_host.h: C11 / Objective-C / C++ / Swift-bridging-friendly public declarations
// for the owned real-time DspHost worker (no <stdatomic.h> or _Alignas in this header).
#ifndef BLOOD_PIANO_DSP_HOST_H
#define BLOOD_PIANO_DSP_HOST_H

#include "bs_piano.h"

#include <AudioToolbox/AudioToolbox.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Compile-time ABI layout checks matching sounds.live.Event (live/engine.blood, @repr(C)).
#if defined(__cplusplus) && (__cplusplus >= 201103L || (defined(_MSVC_LANG) && _MSVC_LANG >= 201103L))
static_assert(sizeof(sounds_live_Event) == 12, "sounds_live_Event must be 12 bytes");
static_assert(alignof(sounds_live_Event) == 4, "sounds_live_Event must be 4-byte aligned");
static_assert(offsetof(sounds_live_Event, offset) == 0, "Event.offset offset");
static_assert(offsetof(sounds_live_Event, kind) == 4, "Event.kind offset");
static_assert(offsetof(sounds_live_Event, data1) == 5, "Event.data1 offset");
static_assert(offsetof(sounds_live_Event, data2) == 6, "Event.data2 offset");
static_assert(offsetof(sounds_live_Event, flags) == 7, "Event.flags offset");
static_assert(offsetof(sounds_live_Event, value) == 8, "Event.value offset");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(sounds_live_Event) == 12, "sounds_live_Event must be 12 bytes");
_Static_assert(_Alignof(sounds_live_Event) == 4, "sounds_live_Event must be 4-byte aligned");
_Static_assert(offsetof(sounds_live_Event, offset) == 0, "Event.offset offset");
_Static_assert(offsetof(sounds_live_Event, kind) == 4, "Event.kind offset");
_Static_assert(offsetof(sounds_live_Event, data1) == 5, "Event.data1 offset");
_Static_assert(offsetof(sounds_live_Event, data2) == 6, "Event.data2 offset");
_Static_assert(offsetof(sounds_live_Event, flags) == 7, "Event.flags offset");
_Static_assert(offsetof(sounds_live_Event, value) == 8, "Event.value offset");
#endif

// Event kinds matching sounds.live (live/engine.blood).
enum {
    EV_NOTE_OFF = 0,
    EV_NOTE_ON = 1,
    EV_CC = 2,
    EV_SET_KNOB = 3,
    EV_SET_GAIN_DB = 4,
    EV_SET_VEL_CURVE = 5,
    EV_ALL_NOTES_OFF = 6,
    EV_ALL_SOUND_OFF = 7,
    EV_SET_ROOM_MIX = 8,
    // Host-only timestamped MIDI Program Change (intercepted on DSP thread; never passed to Blood).
    EV_HOST_PROG_CHANGE = 255,
};

enum {
    EV_FLAG_FLOAT = 1,
};

// Status codes matching sounds.live (live/engine.blood).
enum {
    BS_STATUS_OK = 0,
    BS_STATUS_INVALID = -1,
    BS_STATUS_BUSY = -2,
    BS_STATUS_BAD_ARG = -3,
    BS_STATUS_FAULT = -4,
};

enum {
    MODEL_COUNT = 7,
    PRESET_COUNT = 9,
    ROOM_COUNT = 10,
    KNOB_COUNT = 16,
    RING_CAP = 1024,
    RING_MASK = RING_CAP - 1,
    RING_PRIO_RESERVE = 128,
    MAX_BLOCK_EVENTS = 256,
    FUTURE_CAP = 256,
    PC_HOLD_CAP = 256,
    RETIRED_CAP = 64,
    RETIRED_MASK = RETIRED_CAP - 1,
    RETRY_CAP = 64,
    MAX_IO_FRAMES = 4096,
    MAX_MIDI_SRCS = 128,
};

extern const char *const k_models[MODEL_COUNT];
extern const char *const k_presets[PRESET_COUNT];
extern const char *const k_rooms[ROOM_COUNT];
extern const char *const k_knobs[KNOB_COUNT];

typedef struct Config {
    uint32_t model;
    uint32_t preset;
    uint32_t room;
    float room_mix; // < 0 means preset/default
    uint32_t buffer_frames;
    float gain_db;
    float vel_gamma;
    bool knob_set[KNOB_COUNT];
    float knob_val[KNOB_COUNT];
    const char *midi_filter;
    const char *device_filter;
    int channel; // 0 = all, 1..16 = specific
    bool no_tty;
    bool do_list;
    bool do_selftest;
    bool do_bench;
    bool do_help;
    const char *render_wav;
} Config;

typedef struct DspHost DspHost;

// Timebase & RT scheduling (dsp_worker.c).
void init_timebase(void);
uint64_t ticks_to_ns(uint64_t ticks);
uint64_t ns_to_ticks(uint64_t ns);
double ticks_to_us(uint64_t ticks);
uint64_t ticks_to_frames(uint64_t ticks, uint32_t sr);
uint64_t frames_to_ticks(uint64_t frames, uint32_t sr);
bool set_rt_thread_policy(uint32_t sr, uint32_t buf);

// Engine construction & DSP-side timestamp/event helpers (dsp_worker.c).
DspHost *dsp_host_alloc(void);
uint64_t make_configured_engine(const Config *cfg, uint32_t sr, uint32_t max_block, uint64_t seed);
uint64_t dsp_next_block_ts(const DspHost *h, uint64_t now_ticks);
size_t dsp_collect_events(DspHost *h, sounds_live_Event *dst, uint64_t block_ts,
                          bool has_ts, uint32_t frames);

// Owned DSP worker lifecycle, coordinated Program Change swap, & CoreAudio IO callback.
void dsp_host_init_state(DspHost *h, const Config *cfg, uint32_t sr, uint32_t block_frames);
bool dsp_host_start(DspHost *h, const Config *cfg, uint64_t init_handle,
                    uint32_t sr, uint32_t block_frames);
void dsp_host_stop(DspHost *h);
void dsp_host_swap(DspHost *h, uint64_t new_handle);
void dsp_host_swap_prog(DspHost *h, uint64_t new_handle, int model, uint64_t prog_seq);
bool dsp_host_take_prog(DspHost *h, uint32_t *model_out, uint64_t *seq_out);
void dsp_host_prog_fail(DspHost *h, uint64_t prog_seq);
void dsp_host_prog_noop(DspHost *h, uint64_t prog_seq);
void dsp_host_reap(DspHost *h);
void dsp_host_panic(DspHost *h);
void dsp_host_all_notes_off(DspHost *h);
OSStatus io_render_cb(void *inRefCon, AudioUnitRenderActionFlags *ioActionFlags,
                      const AudioTimeStamp *inTimeStamp, UInt32 inBusNumber,
                      UInt32 inNumberFrames, AudioBufferList *ioData);

#ifdef __cplusplus
}
#endif

#endif // BLOOD_PIANO_DSP_HOST_H
