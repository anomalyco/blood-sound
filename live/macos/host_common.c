// host_common.c: shared C11 host-support utilities for blood-piano and Blood Piano.app.
#include "host_common.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>

const char *const k_models[MODEL_COUNT] = {
    "jazz_grand", "felt_upright", "modal_grand",
    "waveguide_grand", "rhodes_mk1", "wurlitzer_200",
    "close_grand",
};

const char *const k_presets[PRESET_COUNT] = {
    "nominal", "jazz_club", "concert", "felt_intimate", "felt_midnight",
    "giant_20ft", "suitcase", "jazz_rhodes", "wurli_vibrato",
};

const char *const k_rooms[ROOM_COUNT] = {
    "dry", "builtin", "maida_vale", "st_margarets", "guildhall", "heslington",
    "york_minster", "lady_chapel", "dixon_studio", "hamilton_mausoleum",
};

const char *const k_knobs[KNOB_COUNT] = {
    "hammer_hardness", "felt", "lid", "body",
    "unison_detune", "inharmonicity", "string_length", "age_wear",
    "mech_noise", "sympathetic", "stereo_width", "room_mix",
    "drive", "tremolo_depth", "tremolo_hz", "tuning_hz",
};

const uint8_t k_ump_words[16] = {
    1, 1, 1, 2, 2, 4, 1, 1, 2, 2, 2, 3, 3, 4, 4, 4,
};

void bs_ump_walk_midi1(const MIDIEventList *list, BsUmpMidi1Fn fn, void *ctx) {
    const MIDIEventPacket *pkt = &list->packet[0];
    for (UInt32 p = 0; p < list->numPackets; ++p) {
        uint64_t ts = pkt->timeStamp;
        for (UInt32 i = 0; i < pkt->wordCount; ) {
            uint32_t w = pkt->words[i];
            BsUmpMidi1 msg;
            if (bs_ump_decode_midi1(w, &msg)) fn(ctx, ts, msg);
            i += bs_ump_step(w);
        }
        pkt = MIDIEventPacketNext(pkt);
    }
}

bool bs_parse_strict_long(const char *s, long *out) {
    if (!s || !*s || isspace((unsigned char)s[0])) return false;
    char *end = NULL;
    errno = 0;
    long v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0') return false;
    *out = v;
    return true;
}

bool bs_parse_index(const char *s, long *out) {
    long v = 0;
    if (!bs_parse_strict_long(s, &v) || v < 0) return false;
    *out = v;
    return true;
}

void bs_cfstr_to_c(CFStringRef s, char *buf, size_t cap) {
    if (cap == 0) return;
    if (!s || !CFStringGetCString(s, buf, (CFIndex)cap, kCFStringEncodingUTF8)) buf[0] = '\0';
}

void bs_midi_endpoint_name(MIDIEndpointRef ep, char *buf, size_t cap, const char *fallback) {
    if (cap == 0) return;
    CFStringRef name = NULL;
    if (MIDIObjectGetStringProperty(ep, kMIDIPropertyDisplayName, &name) != noErr || !name) {
        (void)MIDIObjectGetStringProperty(ep, kMIDIPropertyName, &name);
    }
    bs_cfstr_to_c(name, buf, cap);
    if (name) CFRelease(name);
    if (!buf[0] && fallback) snprintf(buf, cap, "%s", fallback);
}

bool bs_audio_get_prop(AudioObjectID obj, AudioObjectPropertySelector sel,
                       AudioObjectPropertyScope scope, void *out, UInt32 size) {
    AudioObjectPropertyAddress addr = { sel, scope, kAudioObjectPropertyElementMain };
    return AudioObjectGetPropertyData(obj, &addr, 0, NULL, &size, out) == noErr;
}

void bs_audio_get_string(AudioObjectID obj, AudioObjectPropertySelector sel, char *buf, size_t cap) {
    if (cap == 0) return;
    CFStringRef s = NULL;
    buf[0] = '\0';
    if (bs_audio_get_prop(obj, sel, kAudioObjectPropertyScopeGlobal, &s, (UInt32)sizeof(s)) && s) {
        bs_cfstr_to_c(s, buf, cap);
        CFRelease(s);
    }
}

AudioDeviceID bs_audio_default_output(void) {
    AudioDeviceID dev = kAudioObjectUnknown;
    (void)bs_audio_get_prop(kAudioObjectSystemObject, kAudioHardwarePropertyDefaultOutputDevice,
                            kAudioObjectPropertyScopeGlobal, &dev, (UInt32)sizeof(dev));
    return dev;
}

uint32_t bs_audio_output_channels(AudioDeviceID dev) {
    AudioObjectPropertyAddress addr = {
        kAudioDevicePropertyStreamConfiguration,
        kAudioObjectPropertyScopeOutput,
        kAudioObjectPropertyElementMain,
    };
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(dev, &addr, 0, NULL, &bytes) != noErr || bytes == 0) return 0;
    AudioBufferList *abl = (AudioBufferList *)malloc(bytes);
    if (!abl) return 0;
    uint32_t ch = 0;
    if (AudioObjectGetPropertyData(dev, &addr, 0, NULL, &bytes, abl) == noErr) {
        for (UInt32 b = 0; b < abl->mNumberBuffers; ++b) ch += abl->mBuffers[b].mNumberChannels;
    }
    free(abl);
    return ch;
}

UInt32 bs_audio_output_devices(AudioDeviceID *out, UInt32 cap) {
    if (!out || cap == 0) return 0;
    AudioObjectPropertyAddress addr = {
        kAudioHardwarePropertyDevices,
        kAudioObjectPropertyScopeGlobal,
        kAudioObjectPropertyElementMain,
    };
    UInt32 bytes = 0;
    if (AudioObjectGetPropertyDataSize(kAudioObjectSystemObject, &addr, 0, NULL, &bytes) != noErr || bytes == 0) {
        return 0;
    }
    AudioDeviceID *all = (AudioDeviceID *)malloc(bytes);
    if (!all) return 0;
    UInt32 count = 0;
    if (AudioObjectGetPropertyData(kAudioObjectSystemObject, &addr, 0, NULL, &bytes, all) == noErr) {
        UInt32 total = bytes / (UInt32)sizeof(AudioDeviceID);
        for (UInt32 i = 0; i < total && count < cap; ++i) {
            if (bs_audio_output_channels(all[i]) > 0) out[count++] = all[i];
        }
    }
    free(all);
    return count;
}

double bs_audio_device_rate(AudioDeviceID dev) {
    Float64 sr = 0.0;
    bool ok = bs_audio_get_prop(dev, kAudioDevicePropertyNominalSampleRate,
                                kAudioObjectPropertyScopeGlobal, &sr, (UInt32)sizeof(sr));
    return ok && isfinite(sr) && sr >= 8000.0 && sr <= 768000.0 ? (double)sr : 48000.0;
}

// ---------- Darwin libsystem_malloc transient hook ----------

typedef void (bs_malloc_logger_t)(uint32_t type, uintptr_t arg1, uintptr_t arg2,
                                  uintptr_t arg3, uintptr_t result, uint32_t skip);
extern bs_malloc_logger_t *malloc_logger;

static pthread_mutex_t g_hook_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_hook_users = 0;

static void bs_count_mallocs(uint32_t type, uintptr_t a1, uintptr_t a2,
                             uintptr_t a3, uintptr_t res, uint32_t skip) {
    (void)type; (void)a1; (void)a2; (void)a3; (void)res; (void)skip;
    uintptr_t me = (uintptr_t)pthread_self();
    for (int s = 0; s < 2; ++s) {
        if (atomic_load_explicit(&g_alloc_watch_tid[s], memory_order_relaxed) == me) {
            atomic_fetch_add_explicit(&g_alloc_watch_calls[s], 1, memory_order_relaxed);
        }
    }
}

static bool bs_swap_hook(bs_malloc_logger_t *from, bs_malloc_logger_t *to) {
    return __atomic_compare_exchange_n(&malloc_logger, &from, to, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

bool bs_malloc_hook_is_ours(void) {
    return __atomic_load_n(&malloc_logger, __ATOMIC_ACQUIRE) == bs_count_mallocs;
}

bool bs_malloc_hook_begin(void) {
    pthread_mutex_lock(&g_hook_mu);
    bool ours = g_hook_users > 0 ? bs_malloc_hook_is_ours() : bs_swap_hook(NULL, bs_count_mallocs);
    if (ours) g_hook_users++;
    pthread_mutex_unlock(&g_hook_mu);
    return ours;
}

void bs_malloc_hook_end(bool begun) {
    if (!begun) return;
    pthread_mutex_lock(&g_hook_mu);
    if (g_hook_users > 0 && --g_hook_users == 0) {
        (void)bs_swap_hook(bs_count_mallocs, NULL);
    }
    pthread_mutex_unlock(&g_hook_mu);
}
