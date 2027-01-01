// blood_piano.c: minimal, zero-IO-allocation macOS CoreAudio/CoreMIDI host for sounds.live.
// Audio rendering runs on an owned, pre-registered DSP worker thread (dsp_worker.c);
// CoreAudio's IO callback only pops from a lock-free SPSC ring and signals a Mach semaphore.

#include "host_common.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <strings.h>
#include <termios.h>
#include <unistd.h>

static atomic_int g_midi_channel = 0;
static atomic_bool g_midi_rescan = false;
static volatile sig_atomic_t g_quit = 0;
static volatile sig_atomic_t g_suspend = 0;

static bool g_tty_raw = false;
static bool g_tty_atexit = false;
static struct termios g_tty_orig;

static void on_quit_signal(int sig) { (void)sig; g_quit = 1; }
static void on_tstp_signal(int sig) { (void)sig; g_suspend = 1; }

static void install_signals(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sigemptyset(&sa.sa_mask);
    sa.sa_handler = on_quit_signal;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
    (void)sigaction(SIGQUIT, &sa, NULL);
    (void)sigaction(SIGHUP, &sa, NULL);
    (void)sigaction(SIGPIPE, &sa, NULL);
    sa.sa_handler = on_tstp_signal;
    (void)sigaction(SIGTSTP, &sa, NULL);
}

static void restore_tty(void) {
    if (g_tty_raw) {
        (void)tcsetattr(STDIN_FILENO, TCSANOW, &g_tty_orig);
        g_tty_raw = false;
    }
}

static bool enable_raw_tty(void) {
    if (!isatty(STDIN_FILENO)) return false;
    if (tcgetattr(STDIN_FILENO, &g_tty_orig) != 0) return false;
    struct termios raw = g_tty_orig;
    raw.c_lflag &= (tcflag_t)~(ICANON | ECHO);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) return false;
    g_tty_raw = true;
    if (!g_tty_atexit) { atexit(restore_tty); g_tty_atexit = true; }
    return true;
}

static void handle_suspend(bool *tty) {
    g_suspend = 0;
    bool was_raw = *tty;
    if (was_raw) restore_tty();
    struct sigaction dfl;
    memset(&dfl, 0, sizeof(dfl));
    sigemptyset(&dfl.sa_mask);
    dfl.sa_handler = SIG_DFL;
    (void)sigaction(SIGTSTP, &dfl, NULL);
    (void)raise(SIGTSTP);
    // Resumed after SIGCONT: reinstall handler and reapply raw termios.
    dfl.sa_handler = on_tstp_signal;
    (void)sigaction(SIGTSTP, &dfl, NULL);
    if (was_raw) *tty = enable_raw_tty();
}

static bool ci_contains(const char *hay, const char *needle) {
    if (!hay || !needle || !*needle) return true;
    size_t nl = strlen(needle);
    for (const char *p = hay; *p; ++p) {
        if (strncasecmp(p, needle, nl) == 0) return true;
    }
    return false;
}

// ---------- CoreMIDI (UMP MIDI 1.0 protocol, macOS 11+) ----------

typedef struct {
    MIDIUniqueID uids[MAX_MIDI_SRCS];
    size_t count;
} MidiTracker;

static bool tracker_has(const MidiTracker *t, MIDIUniqueID uid) {
    for (size_t i = 0; i < t->count; ++i) {
        if (t->uids[i] == uid) return true;
    }
    return false;
}

typedef struct {
    DspHost *host;
    SpscRing *ring;
    int want_ch;
} UmpDispatchCtx;

static void on_ump_midi1(void *raw, uint64_t ts, BsUmpMidi1 m) {
    UmpDispatchCtx *ctx = (UmpDispatchCtx *)raw;
    if (ctx->want_ch != 0 && ctx->want_ch != (int)m.ch) return;
    bool send = false;
    sounds_live_Event ev = {0, 0, m.d1, m.d2, 0, 0.0f};
    if (m.cmd == 0x80u) {
        ev.kind = EV_NOTE_OFF; send = true;
    } else if (m.cmd == 0x90u) {
        ev.kind = (m.d2 == 0) ? EV_NOTE_OFF : EV_NOTE_ON;
        if (m.d2 == 0) ev.data2 = 64;
        send = true;
    } else if (m.cmd == 0xB0u) {
        ev.kind = EV_CC;
        if (m.d1 == 120u) { dsp_host_panic(ctx->host); }
        else if (m.d1 == 123u) { dsp_host_all_notes_off(ctx->host); }
        else { send = true; }
    } else if (m.cmd == 0xC0u && m.d1 < MODEL_COUNT) {
        // Route Program Change through the timestamped event path so it
        // triggers only when due (and obeys panic_epoch cutoffs).
        ev.kind = EV_HOST_PROG_CHANGE;
        send = true;
    }
    if (send && !dsp_host_push(ctx->host, ctx->ring, ts, ev)) {
        dsp_host_record_drop(ctx->host);
    }
}

static void handle_ump_list(const MIDIEventList *list, DspHost *host, SpscRing *ring) {
    UmpDispatchCtx ctx = {
        .host = host,
        .ring = ring,
        .want_ch = atomic_load_explicit(&g_midi_channel, memory_order_relaxed),
    };
    bs_ump_walk_midi1(list, on_ump_midi1, &ctx);
}

static int sync_midi_sources(MIDIPortRef port, const char *filter, MidiTracker *tr,
                             bool verbose, bool *any_lost) {
    MidiTracker next = { .count = 0 };
    ItemCount n = MIDIGetNumberOfSources();
    long want_idx = -1;
    bool is_idx = bs_parse_index(filter, &want_idx);
    for (ItemCount i = 0; i < n && next.count < MAX_MIDI_SRCS; ++i) {
        MIDIEndpointRef src = MIDIGetSource(i);
        if (!src) continue;
        char name[256];
        bs_midi_endpoint_name(src, name, sizeof(name), "(unnamed)");
        bool match = !filter || (is_idx ? ((long)i == want_idx) : ci_contains(name, filter));
        if (!match) continue;
        MIDIUniqueID uid = kMIDIInvalidUniqueID;
        (void)MIDIObjectGetIntegerProperty(src, kMIDIPropertyUniqueID, &uid);
        if (uid != kMIDIInvalidUniqueID && tracker_has(tr, uid)) {
            next.uids[next.count++] = uid;
            continue;
        }
        if (MIDIPortConnectSource(port, src, NULL) == noErr) {
            if (uid != kMIDIInvalidUniqueID) next.uids[next.count++] = uid;
            if (verbose) printf("  midi[%lu]: %s\n", (unsigned long)i, name);
        } else if (verbose) {
            fprintf(stderr, "  warning: failed to connect midi[%lu]: %s\n", (unsigned long)i, name);
        }
    }
    bool lost = false;
    for (size_t i = 0; i < tr->count; ++i) {
        if (!tracker_has(&next, tr->uids[i])) { lost = true; break; }
    }
    *tr = next;
    if (any_lost) *any_lost = lost;
    return (int)next.count;
}

// ---------- CoreAudio helpers ----------

static void audio_device_name(AudioDeviceID dev, char *buf, size_t cap) {
    bs_audio_get_string(dev, kAudioObjectPropertyName, buf, cap);
    if (!buf[0]) snprintf(buf, cap, "device-%u", (unsigned)dev);
}

static int cmd_list(void) {
    printf("CoreMIDI sources:\n");
    ItemCount mn = MIDIGetNumberOfSources();
    if (mn == 0) printf("  (none)\n");
    for (ItemCount i = 0; i < mn; ++i) {
        char name[256];
        bs_midi_endpoint_name(MIDIGetSource(i), name, sizeof(name), "(unnamed)");
        printf("  [%lu] %s\n", (unsigned long)i, name);
    }
    printf("CoreAudio output devices:\n");
    AudioDeviceID def_dev = bs_audio_default_output();
    AudioDeviceID devs[64];
    UInt32 dn = bs_audio_output_devices(devs, 64);
    if (dn == 0) printf("  (none)\n");
    for (UInt32 i = 0; i < dn; ++i) {
        char name[256];
        audio_device_name(devs[i], name, sizeof(name));
        printf("  [%u] %s (%.0f Hz)%s\n", i, name, bs_audio_device_rate(devs[i]),
               devs[i] == def_dev ? " [default]" : "");
    }
    return 0;
}

static int qwerty_semitone(char c) {
    static const char *const row = "awsedftgyhujk";
    const char *p = strchr(row, c);
    return p ? (int)(p - row) : -1;
}

static int run_live(Config *cfg) {
    const char *silent = getenv("BLOOD_SOUND_SILENT");
    if (silent && strcmp(silent, "1") == 0) {
        fprintf(stderr, "blood-piano: refusing to start live audio (BLOOD_SOUND_SILENT=1)\n");
        return 2;
    }
    init_timebase();
    install_signals();
    atomic_store_explicit(&g_midi_channel, cfg->channel, memory_order_relaxed);

    AudioComponentDescription desc = {
        .componentType = kAudioUnitType_Output,
        .componentSubType = cfg->device_filter ? kAudioUnitSubType_HALOutput : kAudioUnitSubType_DefaultOutput,
        .componentManufacturer = kAudioUnitManufacturer_Apple,
    };
    AudioComponent comp = AudioComponentFindNext(NULL, &desc);
    AudioUnit unit = NULL;
    if (!comp || AudioComponentInstanceNew(comp, &unit) != noErr) {
        fprintf(stderr, "blood-piano: failed to open output AudioUnit\n");
        return 1;
    }

    AudioDeviceID dev = kAudioObjectUnknown;
    if (cfg->device_filter) {
        AudioDeviceID devs[64];
        UInt32 dn = bs_audio_output_devices(devs, 64);
        long want_idx = -1;
        bool is_idx = bs_parse_index(cfg->device_filter, &want_idx);
        for (UInt32 i = 0; i < dn; ++i) {
            char name[256];
            audio_device_name(devs[i], name, sizeof(name));
            if (is_idx ? ((long)i == want_idx) : ci_contains(name, cfg->device_filter)) { dev = devs[i]; break; }
        }
        if (dev == kAudioObjectUnknown ||
            AudioUnitSetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                 kAudioUnitScope_Global, 0, &dev, sizeof(dev)) != noErr) {
            fprintf(stderr, "blood-piano: output device not found or unavailable: %s\n", cfg->device_filter);
            AudioComponentInstanceDispose(unit);
            return 1;
        }
    } else {
        UInt32 sz = (UInt32)sizeof(dev);
        (void)AudioUnitGetProperty(unit, kAudioOutputUnitProperty_CurrentDevice,
                                   kAudioUnitScope_Global, 0, &dev, &sz);
    }

    UInt32 actual_buf = cfg->buffer_frames;
    if (dev != kAudioObjectUnknown) {
        AudioObjectPropertyAddress ba = {
            kAudioDevicePropertyBufferFrameSize, kAudioObjectPropertyScopeGlobal, kAudioObjectPropertyElementMain,
        };
        UInt32 req = cfg->buffer_frames;
        (void)AudioObjectSetPropertyData(dev, &ba, 0, NULL, sizeof(req), &req);
        UInt32 bsz = (UInt32)sizeof(actual_buf);
        (void)AudioObjectGetPropertyData(dev, &ba, 0, NULL, &bsz, &actual_buf);
    }
    if (actual_buf == 0 || actual_buf > MAX_IO_FRAMES) actual_buf = 128;
    uint32_t sr = (uint32_t)llround(dev != kAudioObjectUnknown ? bs_audio_device_rate(dev) : 48000.0);
    if (sr < 8000 || sr > 768000) sr = 48000;

    AudioStreamBasicDescription asbd = {
        .mSampleRate = (Float64)sr,
        .mFormatID = kAudioFormatLinearPCM,
        .mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved,
        .mBytesPerPacket = sizeof(float), .mFramesPerPacket = 1,
        .mBytesPerFrame = sizeof(float), .mChannelsPerFrame = 2, .mBitsPerChannel = 32,
    };
    if (AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat,
                             kAudioUnitScope_Input, 0, &asbd, sizeof(asbd)) != noErr) {
        fprintf(stderr, "blood-piano: failed to set stereo Float32 ASBD\n");
        AudioComponentInstanceDispose(unit);
        return 1;
    }

    uint64_t seed = 1;
    DspHost *host = dsp_host_alloc();
    uint64_t h = host ? make_configured_engine(cfg, sr, actual_buf, seed++) : 0;
    if (!host || h == 0 || !dsp_host_start(host, cfg, h, sr, actual_buf)) {
        fprintf(stderr, "blood-piano: failed to start DSP worker (sr=%u, buf=%u)\n", sr, actual_buf);
        if (h != 0 && (!host || !host->started)) (void)bs_piano_destroy(h);
        free(host);
        AudioComponentInstanceDispose(unit);
        return 1;
    }
    if (!atomic_load_explicit(&host->policy_ok, memory_order_acquire)) {
        fprintf(stderr, "  warning: THREAD_TIME_CONSTRAINT_POLICY could not be applied to DSP thread\n");
    }

    AURenderCallbackStruct cb = { .inputProc = io_render_cb, .inputProcRefCon = host };
    if (AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback,
                             kAudioUnitScope_Input, 0, &cb, sizeof(cb)) != noErr ||
        AudioUnitInitialize(unit) != noErr) {
        fprintf(stderr, "blood-piano: failed to initialize output AudioUnit\n");
        dsp_host_stop(host); free(host);
        AudioComponentInstanceDispose(unit);
        return 1;
    }

    MIDIClientRef midi_client = 0;
    MIDIPortRef midi_in = 0;
    MIDIEndpointRef midi_dest = 0;
    MidiTracker tracker = { .count = 0 };
    int midi_count = 0;
    bool has_virt = false;
    OSStatus ms = MIDIClientCreateWithBlock(CFSTR("Blood Piano"), &midi_client, ^(const MIDINotification *msg) {
        if (msg && msg->messageID == kMIDIMsgSetupChanged) {
            atomic_store_explicit(&g_midi_rescan, true, memory_order_release);
        }
    });
    if (ms == noErr) {
        if (MIDIInputPortCreateWithProtocol(midi_client, CFSTR("in"), kMIDIProtocol_1_0, &midi_in,
                ^(const MIDIEventList *evtlist, void *srcRef) {
                    (void)srcRef; handle_ump_list(evtlist, host, &host->midi_ring);
                }) == noErr) {
            midi_count = sync_midi_sources(midi_in, cfg->midi_filter, &tracker, true, NULL);
        } else {
            fprintf(stderr, "  warning: failed to create CoreMIDI input port\n");
        }
        has_virt = MIDIDestinationCreateWithProtocol(midi_client, CFSTR("Blood Piano"), kMIDIProtocol_1_0, &midi_dest,
            ^(const MIDIEventList *evtlist, void *srcRef) {
                (void)srcRef; handle_ump_list(evtlist, host, &host->virt_ring);
            }) == noErr;
        if (!has_virt) fprintf(stderr, "  warning: failed to create virtual MIDI destination\n");
    } else {
        fprintf(stderr, "  warning: MIDIClientCreateWithBlock failed (%d)\n", (int)ms);
    }

    char dev_name[256] = "default";
    if (dev != kAudioObjectUnknown) audio_device_name(dev, dev_name, sizeof(dev_name));
    double buf_ms = 1000.0 * (double)actual_buf / (double)sr;
    printf("blood-piano: %s | preset=%s | room=%s | %s @ %u Hz | buf=%u (%.2f ms IO + %.2f ms DSP = %.2f ms%s) | midi=%d%s\n",
           k_models[cfg->model], k_presets[cfg->preset], k_rooms[cfg->room],
           dev_name, sr, actual_buf, buf_ms, buf_ms, 2.0 * buf_ms,
           sr == 48000 ? ", native" : ", resampled +0.33 ms",
           midi_count, has_virt ? " + virtual \"Blood Piano\"" : "");
    if (actual_buf != cfg->buffer_frames) {
        printf("  note: requested --buffer %u, device is using %u frames\n", cfg->buffer_frames, actual_buf);
    }

    if (AudioOutputUnitStart(unit) != noErr) {
        fprintf(stderr, "blood-piano: AudioOutputUnitStart failed\n");
        if (midi_client) MIDIClientDispose(midi_client);
        AudioUnitUninitialize(unit);
        AudioComponentInstanceDispose(unit);
        dsp_host_stop(host); free(host);
        return 1;
    }

    bool tty = !cfg->no_tty && enable_raw_tty();
    if (tty) printf("  keys: [1-6] piano  [r] room  [[/]] gain  [p] panic  [a-k] play  [z/x] oct  [q] quit\n");

    int octave = 4, exit_code = 0;
    uint64_t qwerty_off_ns[128] = {0};
    uint64_t qwerty_panic_ep[128] = {0};
    uint64_t qwerty_ano_ep[128] = {0};
    uint64_t last_ui_ns = 0;
    double budget_us = 1e6 * (double)actual_buf / (double)sr;

    while (!g_quit) {
        if (g_suspend) handle_suspend(&tty);
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.005, true);
        dsp_host_reap(host);

        int fc = atomic_load_explicit(&host->fault_code, memory_order_acquire);
        if (fc != 0) {
            int ft = atomic_load_explicit(&host->fault_trap, memory_order_acquire);
            if (tty) { printf("\n"); restore_tty(); tty = false; }
            fprintf(stderr, "blood-piano: fatal engine fault (status=%d, trap=%d)\n", fc, ft);
            exit_code = 1;
            break;
        }

        if (atomic_exchange_explicit(&g_midi_rescan, false, memory_order_acq_rel) && midi_in) {
            bool lost = false;
            midi_count = sync_midi_sources(midi_in, cfg->midi_filter, &tracker, false, &lost);
            if (lost) dsp_host_all_notes_off(host);
        }

        uint32_t prev_model = cfg->model;
        uint32_t prev_room = cfg->room;
        uint32_t req_model = 0;
        uint64_t req_seq = 0;
        bool has_prog = dsp_host_take_prog(host, &req_model, &req_seq);
        bool need_swap = false;
        if (has_prog && req_model < MODEL_COUNT && req_model != cfg->model) {
            cfg->model = req_model;
            need_swap = true;
        }

        uint64_t now_ns = ticks_to_ns(mach_absolute_time());
        uint64_t cur_pe = atomic_load_explicit(&host->panic_epoch, memory_order_acquire);
        uint64_t cur_ae = atomic_load_explicit(&host->ano_epoch, memory_order_acquire);
        for (int k = 0; k < 128; ++k) {
            if (qwerty_off_ns[k] == 0) continue;
            if (qwerty_panic_ep[k] < cur_pe || qwerty_ano_ep[k] < cur_ae) {
                // Strike is strictly before an active panic/ANO cutoff (discarded or released).
                qwerty_off_ns[k] = 0;
                continue;
            }
            if (now_ns >= qwerty_off_ns[k]) {
                if (dsp_host_push(host, &host->ui_ring, 0, mk_ev(0, EV_NOTE_OFF, (uint8_t)k, 64, 0.0f))) {
                    qwerty_off_ns[k] = 0;
                }
            }
        }

        if (tty) {
            char ch = 0;
            while (read(STDIN_FILENO, &ch, 1) == 1) {
                if (ch == 'q' || ch == 'Q') { g_quit = 1; break; }
                else if (ch >= '1' && ch <= '6') {
                    uint32_t m = (uint32_t)(ch - '1');
                    if (m != cfg->model) { cfg->model = m; need_swap = true; }
                } else if (ch == 'r' || ch == 'R') {
                    cfg->room = (cfg->room + 1u) % ROOM_COUNT;
                    need_swap = true;
                } else if (ch == '[' || ch == ']') {
                    cfg->gain_db += (ch == ']') ? 1.5f : -1.5f;
                    if (cfg->gain_db < -60.0f) cfg->gain_db = -60.0f;
                    if (cfg->gain_db > 24.0f) cfg->gain_db = 24.0f;
                    if (!dsp_host_push(host, &host->ui_ring, 0, mk_ev(0, EV_SET_GAIN_DB, 0, 0, cfg->gain_db))) {
                        dsp_host_record_drop(host);
                    }
                } else if (ch == 'p' || ch == 'P') {
                    dsp_host_panic(host);
                    memset(qwerty_off_ns, 0, sizeof(qwerty_off_ns));
                } else if (ch == 'z' && octave > 1) { --octave; }
                else if (ch == 'x' && octave < 7) { ++octave; }
                else {
                    int semi = qwerty_semitone(ch);
                    int note = (semi >= 0) ? ((octave + 1) * 12 + semi) : -1;
                    if (note >= 0 && note <= 127) {
                        // Suppress duplicate NoteOn on QWERTY auto-repeat; just extend deadline.
                        if (qwerty_off_ns[note] != 0) {
                            qwerty_off_ns[note] = now_ns + 450000000ULL;
                        } else {
                            uint64_t pe = atomic_load_explicit(&host->panic_epoch, memory_order_acquire);
                            uint64_t ae = atomic_load_explicit(&host->ano_epoch, memory_order_acquire);
                            if (ring_push_ep(&host->ui_ring, 0, pe, ae, mk_ev(0, EV_NOTE_ON, (uint8_t)note, 92, 0.0f))) {
                                qwerty_off_ns[note] = now_ns + 450000000ULL;
                                qwerty_panic_ep[note] = pe;
                                qwerty_ano_ep[note] = ae;
                            }
                        }
                    }
                }
            }
        }

        if (need_swap) {
            uint64_t nh = make_configured_engine(cfg, sr, actual_buf, seed++);
            if (nh != 0) {
                // Keep qwerty_off_ns intact so a queued QWERTY NoteOn that lands on the new
                // handle never loses its scheduled release (NoteOff on an unheld key is a no-op).
                dsp_host_swap_prog(host, nh, (int)cfg->model, req_seq);
                atomic_store_explicit(&host->max_ns, 0, memory_order_relaxed);
            } else {
                cfg->model = prev_model;
                cfg->room = prev_room;
                if (has_prog) dsp_host_prog_fail(host, req_seq);
            }
        } else if (has_prog) {
            dsp_host_prog_noop(host, req_seq);
        }

        if (tty && now_ns - last_ui_ns >= 100000000ULL) {
            last_ui_ns = now_ns;
            double last_us = (double)atomic_load_explicit(&host->last_ns, memory_order_relaxed) * 0.001;
            double max_us = (double)atomic_load_explicit(&host->max_ns, memory_order_relaxed) * 0.001;
            uint64_t xruns = atomic_load_explicit(&host->overruns, memory_order_relaxed);
            uint64_t udr = atomic_load_explicit(&host->underruns, memory_order_relaxed);
            uint64_t drops = atomic_load_explicit(&host->midi_drops, memory_order_relaxed);
            uint32_t pb = (uint32_t)atomic_exchange_explicit(&host->peak_bits, 0, memory_order_relaxed);
            float pk = 0.0f;
            memcpy(&pk, &pb, sizeof(pk));
            double pk_db = (pk > 1e-5f) ? (20.0 * log10((double)pk)) : -99.9;
            printf("\r  %-15s room=%-12s gain=%+5.1fdB C%d cpu=%5.1f%% max=%5.0fus xrun=%llu udr=%llu drop=%llu pk=%6.1fdB  ",
                   k_models[cfg->model], k_rooms[cfg->room], cfg->gain_db, octave,
                   100.0 * last_us / budget_us, max_us,
                   (unsigned long long)xruns, (unsigned long long)udr,
                   (unsigned long long)drops, pk_db);
            fflush(stdout);
        }
    }

    if (tty) { printf("\n"); restore_tty(); }
    (void)AudioOutputUnitStop(unit);
    if (midi_client) MIDIClientDispose(midi_client);
    AudioUnitUninitialize(unit);
    AudioComponentInstanceDispose(unit);
    dsp_host_stop(host);
    if (host->unreleased_count > 0 || host->destroy_errors > 0) {
        fprintf(stderr, "blood-piano: shutdown cleanup incomplete (unreleased=%llu, destroy_errors=%llu)\n",
                (unsigned long long)host->unreleased_count, (unsigned long long)host->destroy_errors);
        if (exit_code == 0) exit_code = 1;
    }
    free(host);
    return exit_code;
}

int main(int argc, char **argv) {
    Config cfg;
    if (!parse_args(argc, argv, &cfg, stderr)) return 2;
    if (cfg.do_help) { print_usage(); return 0; }
    if (cfg.do_list) return cmd_list();
    if (cfg.do_selftest) return cmd_selftest();
    if (cfg.do_bench) return cmd_bench();
    if (cfg.render_wav) return cmd_render_wav(&cfg);
    return run_live(&cfg);
}
