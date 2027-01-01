// host_common.h: shared C11 host-support utilities for blood-piano and Blood Piano.app.
// Only included by C translation units (not bridge.h/dsp_host.h) to keep Swift bridging minimal.
//
// RT safety: k_ump_words, bs_ump_step, bs_ump_decode_midi1, bs_ump_walk_midi1, and the installed
// malloc_logger callback perform zero allocations, zero locks, and zero ObjC calls. All other
// helpers (parsing, CFString/CoreMIDI naming, CoreAudio queries, hook begin/end, destroy) are
// strictly non-RT.
#ifndef BLOOD_PIANO_HOST_COMMON_H
#define BLOOD_PIANO_HOST_COMMON_H

#include "ring.h"

#include <CoreAudio/CoreAudio.h>
#include <CoreFoundation/CoreFoundation.h>
#include <CoreMIDI/CoreMIDI.h>

#ifdef __cplusplus
extern "C" {
#endif

// UMP word length indexed by 4-bit message type (MIDI 2.0 / CoreMIDI UMP spec).
extern const uint8_t k_ump_words[16];

typedef struct BsUmpMidi1 {
    uint8_t cmd; // status & 0xF0
    uint8_t ch;  // 1..16
    uint8_t d1;  // 0..127
    uint8_t d2;  // 0..127
} BsUmpMidi1;

static inline uint32_t bs_ump_step(uint32_t word) {
    return k_ump_words[(word >> 28) & 0xFu];
}

// Decodes a UMP MIDI 1.0 Channel Voice message (message type 0x2). RT-safe.
static inline bool bs_ump_decode_midi1(uint32_t word, BsUmpMidi1 *out) {
    if ((word >> 28) != 0x2u) return false;
    uint8_t status = (uint8_t)((word >> 16) & 0xFFu);
    out->cmd = (uint8_t)(status & 0xF0u);
    out->ch = (uint8_t)((status & 0x0Fu) + 1u);
    out->d1 = (uint8_t)((word >> 8) & 0x7Fu);
    out->d2 = (uint8_t)(word & 0x7Fu);
    return true;
}

typedef void (*BsUmpMidi1Fn)(void *ctx, uint64_t ts, BsUmpMidi1 msg);

// Walks every UMP MIDI 1.0 Channel Voice message in `list`, stepping over all other UMP types.
// RT-safe (zero allocations, zero locks).
void bs_ump_walk_midi1(const MIDIEventList *list, BsUmpMidi1Fn fn, void *ctx);

// Strict base-10 integer parsing (rejects leading whitespace, trailing junk, and overflow).
bool bs_parse_strict_long(const char *s, long *out);
bool bs_parse_index(const char *s, long *out);

// CFString UTF-8 conversion and CoreMIDI endpoint display naming (non-RT).
void bs_cfstr_to_c(CFStringRef s, char *buf, size_t cap);
void bs_midi_endpoint_name(MIDIEndpointRef ep, char *buf, size_t cap, const char *fallback);

// CoreAudio device property queries and output-device enumeration (non-RT).
bool bs_audio_get_prop(AudioObjectID obj, AudioObjectPropertySelector sel,
                       AudioObjectPropertyScope scope, void *out, UInt32 size);
void bs_audio_get_string(AudioObjectID obj, AudioObjectPropertySelector sel, char *buf, size_t cap);
AudioDeviceID bs_audio_default_output(void);
uint32_t bs_audio_output_channels(AudioDeviceID dev);
UInt32 bs_audio_output_devices(AudioDeviceID *out, UInt32 cap);
double bs_audio_device_rate(AudioDeviceID dev);

// Process-wide Darwin libsystem_malloc logging hook feeding g_alloc_watch_{tid,calls}[0..1].
// Refcounted with CAS ownership: if another tool already owns malloc_logger, begin() leaves it
// untouched and returns false; end(true) restores NULL only when the last user exits and our
// callback is still installed. Non-RT (call before/after RT threads run).
bool bs_malloc_hook_begin(void);
void bs_malloc_hook_end(bool begun);
bool bs_malloc_hook_is_ours(void);

// Destroys a non-zero engine handle on a non-RT thread, returning true on 0 or BS_STATUS_OK.
static inline bool bs_destroy_checked(uint64_t h) {
    return h == 0 || bs_piano_destroy(h) == BS_STATUS_OK;
}

#ifdef __cplusplus
}
#endif

#endif // BLOOD_PIANO_HOST_COMMON_H
