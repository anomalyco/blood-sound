// bridge.h: small C surface between the Swift UI and the shared DspHost worker.
// The UI thread calls every function here; CoreAudio, engine construction, and teardown run on
// one owned control thread, so nothing below blocks the UI on a device. Every call accepts a NULL
// engine and does nothing, so the controller may outlive bp_destroy().
#ifndef BLOOD_PIANO_APP_BRIDGE_H
#define BLOOD_PIANO_APP_BRIDGE_H

#include "dsp_host.h"

typedef struct BpEngine BpEngine;

enum {
    BP_READY = 0,    // nothing opened yet; the first note starts audio
    BP_STARTING = 1,
    BP_ON = 2,
    BP_OFF = 3,      // switched off by the player; incoming MIDI does not restart it
    BP_FAILED = 4,
    BP_SILENT = 5,   // BLOOD_SOUND_SILENT=1: no audio output is ever opened or started
};

enum { BP_UNA_CORDA = 0, BP_SOSTENUTO = 1, BP_SUSTAIN = 2, BP_PEDALS = 3 };

typedef struct BpSettings {
    uint32_t model;
    uint32_t preset;
    uint32_t room;
    float gain_db;
    float vel_gamma;
} BpSettings;

typedef struct BpSnapshot {
    int32_t state;
    uint32_t sample_rate;
    uint32_t buffer_frames;
    float device_ms;       // latency the device reports on top of our own buffers
    float cpu;             // last block, 0..1 of its deadline
    float cpu_max;         // worst block since the last engine was installed
    uint64_t late_blocks;
    uint64_t underruns;
    uint64_t drops;
    uint64_t allocs;       // malloc/free calls made by the DSP thread since it went live
    bool allocs_counted;   // false while another tool owns the malloc hook: `allocs` means nothing
    float peak_l;
    float peak_r;
    float pedal[BP_PEDALS];
    uint32_t midi_activity;
    uint32_t midi_sources;
    uint32_t swaps;        // engines installed so far, counted once the DSP thread is playing them
    uint32_t silence_seq;  // every note and pedal was let go (panic, CC 120/123, lost source, stop)
    int32_t program;       // last Program Change model
    uint32_t program_seq;
    float mod;             // CC1
    float bright;          // CC74
    uint32_t mod_seq;
    uint32_t bright_seq;
    bool midi_wake;        // a MIDI note arrived while audio was Ready
} BpSnapshot;

typedef struct BpDevice {
    uint32_t id;
    uint32_t buffer_frames;
    double sample_rate;
    bool is_default;
    char name[128];
    char uid[192];
} BpDevice;

typedef struct BpMidiSource {
    int32_t uid;
    char name[128];
} BpMidiSource;

// Counters captured when the DSP worker stops.
typedef struct BpRunStats {
    uint64_t dsp_mallocs;
    uint64_t heap_allocs;
    uint64_t buffer_copies;
    uint64_t io_mallocs;
    uint64_t created;
    uint64_t destroyed;
    uint64_t destroy_errors;
    uint64_t unreleased;
    uint64_t errors;
    uint32_t held;         // strikes the last engine still held when it stopped
} BpRunStats;

BpEngine *bp_create(void);
void bp_destroy(BpEngine *e);

// Settings. Knobs and gain also reach a running engine as events. bp_rebuild() replaces the engine
// if the model or room configured since the last one differs.
void bp_configure(BpEngine *e, const BpSettings *s, const float *knobs);
void bp_rebuild(BpEngine *e);
void bp_set_knob(BpEngine *e, uint32_t idx, float value);
void bp_set_gain(BpEngine *e, float gain_db);
void bp_set_touch(BpEngine *e, float gamma);
void bp_resync(BpEngine *e);

// Audio. An empty uid follows the system default; buffer 0 leaves the device's own size alone.
void bp_set_output(BpEngine *e, const char *uid, uint32_t buffer_frames);
void bp_start(BpEngine *e);
void bp_stop(BpEngine *e);
int32_t bp_state(BpEngine *e);
int bp_devices(BpDevice *out, int cap);
void bp_device_name(BpEngine *e, char *buf, size_t cap);
void bp_error_text(BpEngine *e, char *buf, size_t cap);

// Playing. A note played while audio is starting waits for it, so call bp_start() first; with audio
// off or failed a note goes nowhere.
void bp_note_on(BpEngine *e, uint8_t key, float velocity);
void bp_note_off(BpEngine *e, uint8_t key);
void bp_pedal(BpEngine *e, int which, float value);
void bp_panic(BpEngine *e);

// MIDI. uid 0 listens to every source.
bool bp_midi_open(BpEngine *e);
void bp_midi_select(BpEngine *e, int32_t uid);
int bp_midi_sources(BpMidiSource *out, int cap);
// Stands in for the CoreMIDI callback, so it does nothing once bp_midi_open() has succeeded.
void bp_midi_inject(BpEngine *e, uint8_t status, uint8_t d1, uint8_t d2);
void bp_midi_inject_at(BpEngine *e, uint64_t host_ts, uint8_t status, uint8_t d1, uint8_t d2);

// Called from the UI timer. `vel` and `hits` are 128-byte arrays: held velocity, strike counter.
void bp_poll(BpEngine *e, BpSnapshot *out, uint8_t *vel, uint8_t *hits);

// Silent verification: the same start path with a simulated IO callback in place of CoreAudio.
// A sample rate the engine refuses makes the next start fail; bp_set_output()'s buffer still applies.
bool bp_use_sim(BpEngine *e, uint32_t sample_rate, uint32_t buffer_frames);
bool bp_sim_pump(BpEngine *e, uint32_t blocks, bool paced, float *peak, double *rms);
// Plays one MIDI message at the worst moment of the next start: after the waiting notes have been
// handed to the engine and before new ones can reach it.
void bp_sim_at_handoff(BpEngine *e, uint8_t status, uint8_t d1, uint8_t d2);
void bp_run_stats(BpEngine *e, BpRunStats *out);
int bp_engine_count(void); // BpEngines alive in this process
// NULL knobs renders the engine's own preset, at its own gain and touch. `allocs` is UINT64_MAX when
// another tool owns the malloc hook.
bool bp_render_offline(const BpSettings *s, const float *knobs, uint32_t blocks,
                       float *l, float *r, uint64_t *allocs);
size_t bp_host_bytes(void);

#endif // BLOOD_PIANO_APP_BRIDGE_H