// cli.c: strict CLI argument parsing and usage text for blood-piano.
#include "host_common.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <strings.h>

static bool parse_strict_float(const char *s, float *out) {
    if (!s || !*s || isspace((unsigned char)s[0])) return false;
    char *end = NULL;
    errno = 0;
    float v = strtof(s, &end);
    if (errno != 0 || end == s || *end != '\0' || !isfinite(v)) return false;
    *out = v;
    return true;
}

static int find_name(const char *const *table, int count, const char *name) {
    for (int i = 0; i < count; ++i) {
        if (strcasecmp(table[i], name) == 0) return i;
    }
    return -1;
}

// ---------- Strict CLI parsing ----------

void print_usage(void) {
    printf(
        "usage: blood-piano [options]\n"
        "  --list                  list CoreMIDI sources and CoreAudio outputs (silent)\n"
        "  --piano <name>          jazz_grand|felt_upright|modal_grand|waveguide_grand|rhodes_mk1|wurlitzer_200|close_grand\n"
        "  --preset <name>         nominal|jazz_club|concert|felt_intimate|felt_midnight|giant_20ft|suitcase|jazz_rhodes|wurli_vibrato\n"
        "  --room <name>           dry|builtin|maida_vale|st_margarets|guildhall|heslington|york_minster|lady_chapel|dixon_studio|hamilton_mausoleum (default: builtin)\n"
        "  --room-mix <0..1>       override room wet mix\n"
        "  --buffer <frames>       requested CoreAudio buffer size, 16..4096 (default: 128)\n"
        "  --gain <db>             master gain in dB, -60..+24 (default: 0)\n"
        "  --vel-curve <val>       soft|normal|hard or gamma 0.25..4.0 (default: 1.0)\n"
        "  --knob <name=val>       set one of the 16 piano.* knobs (repeatable)\n"
        "  --midi <name|idx>       connect only matching CoreMIDI source (default: all)\n"
        "  --device <name|idx>     select CoreAudio output device (default: system default)\n"
        "  --channel <1..16|all>   MIDI channel filter (default: all)\n"
        "  --no-tty                disable interactive terminal keys/status\n"
        "  --selftest              run silent RT-thread verification suite\n"
        "  --bench                 run silent single-block latency benchmark\n"
        "  --render-wav <out.wav>  render silent 8 s 24-bit stereo demo WAV\n"
        "  BLOOD_SOUND_SILENT=1   refuse to start live audio (exit 2)\n"
    );
}

static bool is_option_token(const char *s) {
    if (!s || !*s) return true;
    return (strncmp(s, "--", 2) == 0) || (strcmp(s, "-h") == 0);
}

static const char *take_val(int argc, char **argv, int *i, const char *flag, FILE *err) {
    if (*i + 1 >= argc || is_option_token(argv[*i + 1])) {
        if (err) fprintf(err, "blood-piano: missing value for %s\n", flag);
        return NULL;
    }
    return argv[++(*i)];
}

static bool parse_knob(Config *cfg, const char *arg) {
    const char *eq = strchr(arg, '=');
    if (!eq) return false;
    size_t kl = (size_t)(eq - arg);
    if (kl == 0 || kl >= 64) return false;
    char key[64];
    memcpy(key, arg, kl);
    key[kl] = '\0';
    const char *bare = (strncmp(key, "piano.", 6) == 0) ? (key + 6) : key;
    int idx = find_name(k_knobs, KNOB_COUNT, bare);
    float v = 0.0f;
    if (idx < 0 || !parse_strict_float(eq + 1, &v)) return false;
    cfg->knob_set[idx] = true;
    cfg->knob_val[idx] = v;
    return true;
}

bool parse_args(int argc, char **argv, Config *cfg, FILE *err) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->model = 0;
    cfg->preset = 1; // jazz_club
    cfg->room = 1;   // builtin
    cfg->room_mix = -1.0f;
    cfg->buffer_frames = 128;
    cfg->gain_db = 0.0f;
    cfg->vel_gamma = 1.0f;

    for (int i = 1; i < argc; ++i) {
        const char *a = argv[i];
        if (strcmp(a, "--help") == 0 || strcmp(a, "-h") == 0) { cfg->do_help = true; }
        else if (strcmp(a, "--list") == 0) cfg->do_list = true;
        else if (strcmp(a, "--no-tty") == 0) cfg->no_tty = true;
        else if (strcmp(a, "--selftest") == 0) cfg->do_selftest = true;
        else if (strcmp(a, "--bench") == 0) cfg->do_bench = true;
        else if (strcmp(a, "--piano") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            int v = find_name(k_models, MODEL_COUNT, s);
            if (v < 0) { if (err) fprintf(err, "blood-piano: unknown piano: %s\n", s); return false; }
            cfg->model = (uint32_t)v;
        } else if (strcmp(a, "--preset") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            int v = find_name(k_presets, PRESET_COUNT, s);
            if (v < 0) { if (err) fprintf(err, "blood-piano: unknown preset: %s\n", s); return false; }
            cfg->preset = (uint32_t)v;
        } else if (strcmp(a, "--room") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            int v = find_name(k_rooms, ROOM_COUNT, s);
            if (v < 0) { if (err) fprintf(err, "blood-piano: unknown room: %s\n", s); return false; }
            cfg->room = (uint32_t)v;
        } else if (strcmp(a, "--room-mix") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            if (!parse_strict_float(s, &cfg->room_mix) || cfg->room_mix < 0.0f || cfg->room_mix > 1.0f) {
                if (err) fprintf(err, "blood-piano: --room-mix must be in 0..1\n");
                return false;
            }
        } else if (strcmp(a, "--buffer") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            long v = 0;
            if (!bs_parse_index(s, &v) || v < 16 || v > 4096) {
                if (err) fprintf(err, "blood-piano: --buffer must be in 16..4096\n");
                return false;
            }
            cfg->buffer_frames = (uint32_t)v;
        } else if (strcmp(a, "--gain") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            if (!parse_strict_float(s, &cfg->gain_db) || cfg->gain_db < -60.0f || cfg->gain_db > 24.0f) {
                if (err) fprintf(err, "blood-piano: --gain must be in -60..24\n");
                return false;
            }
        } else if (strcmp(a, "--vel-curve") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            if (strcasecmp(s, "soft") == 0) cfg->vel_gamma = 0.65f;
            else if (strcasecmp(s, "normal") == 0) cfg->vel_gamma = 1.0f;
            else if (strcasecmp(s, "hard") == 0) cfg->vel_gamma = 1.5f;
            else if (!parse_strict_float(s, &cfg->vel_gamma) || cfg->vel_gamma < 0.25f || cfg->vel_gamma > 4.0f) {
                if (err) fprintf(err, "blood-piano: --vel-curve must be soft|normal|hard or 0.25..4.0\n");
                return false;
            }
        } else if (strcmp(a, "--knob") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            if (!parse_knob(cfg, s)) {
                if (err) fprintf(err, "blood-piano: invalid --knob (expected name=val): %s\n", s);
                return false;
            }
        } else if (strcmp(a, "--midi") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            cfg->midi_filter = s;
        } else if (strcmp(a, "--device") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            cfg->device_filter = s;
        } else if (strcmp(a, "--channel") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            if (strcasecmp(s, "all") == 0) cfg->channel = 0;
            else {
                long v = 0;
                if (!bs_parse_index(s, &v) || v < 1 || v > 16) {
                    if (err) fprintf(err, "blood-piano: --channel must be 1..16 or all\n");
                    return false;
                }
                cfg->channel = (int)v;
            }
        } else if (strcmp(a, "--render-wav") == 0) {
            const char *s = take_val(argc, argv, &i, a, err); if (!s) return false;
            cfg->render_wav = s;
        } else {
            if (err) fprintf(err, "blood-piano: unknown flag: %s\n", a);
            return false;
        }
    }
    return true;
}
