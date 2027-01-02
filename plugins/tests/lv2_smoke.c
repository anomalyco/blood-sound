/*
 * lv2_smoke.c: silent offline dlopen smoke test for BloodSound.lv2.
 * Verifies manifest.ttl, per-plugin .ttl files, lv2_descriptor() enumeration,
 * instantiation, MIDI/audio processing, finite non-silent output, and cleanup.
 */

#include <lv2/atom/atom.h>
#include <lv2/core/lv2.h>
#include <lv2/midi/midi.h>
#include <lv2/urid/urid.h>

#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static LV2_URID dummy_map(LV2_URID_Map_Handle handle, const char *uri) {
    (void)handle;
    if (strcmp(uri, LV2_MIDI__MidiEvent) == 0) return 1u;
    return 2u;
}

static bool ttl_scan_flags(const char *path, bool *is_inst, bool *has_lat) {
    FILE *tf = fopen(path, "r");
    if (!tf) return false;
    *is_inst = false;
    *has_lat = false;
    char line[512];
    while (fgets(line, sizeof(line), tf)) {
        if (strstr(line, "lv2:InstrumentPlugin")) *is_inst = true;
        if (strstr(line, "lv2:reportsLatency")) *has_lat = true;
    }
    fclose(tf);
    return true;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s <BloodSound.lv2_dir> <binary_path>\n", argv[0]);
        return 2;
    }
    const char *bundle = argv[1];
    const char *so_path = argv[2];

    char mpath[1024];
    snprintf(mpath, sizeof(mpath), "%s/manifest.ttl", bundle);
    FILE *mf = fopen(mpath, "r");
    if (!mf) { fprintf(stderr, "lv2_smoke: missing %s\n", mpath); return 1; }
    fclose(mf);

    void *dl = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!dl) { fprintf(stderr, "lv2_smoke: dlopen failed: %s\n", dlerror()); return 1; }
    LV2_Descriptor_Function fn = (LV2_Descriptor_Function)dlsym(dl, "lv2_descriptor");
    if (!fn) { fprintf(stderr, "lv2_smoke: missing lv2_descriptor\n"); return 1; }

    LV2_URID_Map map = { NULL, dummy_map };
    LV2_Feature map_feat = { LV2_URID__map, &map };
    const LV2_Feature *feats[] = { &map_feat, NULL };

    struct {
        LV2_Atom_Sequence seq;
        uint8_t pad[64];
    } midi_buf;
    LV2_Atom_Sequence empty_seq;
    memset(&empty_seq, 0, sizeof(empty_seq));
    empty_seq.atom.size = sizeof(LV2_Atom_Sequence_Body);

    float in_l[256], in_r[256], out_l[256], out_r[256];
    for (int i = 0; i < 256; ++i) {
        in_l[i] = 0.4f * sinf((float)i * 0.11f);
        in_r[i] = 0.4f * cosf((float)i * 0.11f);
    }

    uint32_t count = 0;
    for (uint32_t i = 0;; ++i) {
        const LV2_Descriptor *d = fn(i);
        if (!d) break;
        ++count;
        const char *slug = strrchr(d->URI, '/');
        if (!slug) { fprintf(stderr, "lv2_smoke: bad URI %s\n", d->URI); return 1; }
        char tpath[1024];
        snprintf(tpath, sizeof(tpath), "%s/%s.ttl", bundle, slug + 1);
        bool inst = false;
        bool has_lat = false;
        if (!ttl_scan_flags(tpath, &inst, &has_lat)) {
            fprintf(stderr, "lv2_smoke: missing %s\n", tpath);
            return 1;
        }

        LV2_Handle h = d->instantiate(d, 48000.0, bundle, feats);
        if (!h) { fprintf(stderr, "lv2_smoke: instantiate failed for %s\n", d->URI); return 1; }

        float lat_val = -1.0f;
        if (inst) {
            memset(&midi_buf, 0, sizeof(midi_buf));
            LV2_Atom_Event *ev = (LV2_Atom_Event *)midi_buf.pad;
            ev->time.frames = 0;
            ev->body.size = 3;
            ev->body.type = 1u;
            uint8_t *msg = (uint8_t *)(ev + 1);
            msg[0] = 0x90u;
            msg[1] = (strstr(slug + 1, "drums") != NULL || strcmp(slug + 1, "sfx") == 0 ||
                      strcmp(slug + 1, "blackwater") == 0 || strcmp(slug + 1, "fault") == 0 ||
                      strcmp(slug + 1, "shear") == 0) ? 36u : 60u;
            msg[2] = 110u;
            midi_buf.seq.atom.size = (uint32_t)(sizeof(LV2_Atom_Sequence_Body) + sizeof(LV2_Atom_Event) + 8u);
            d->connect_port(h, 0, &midi_buf.seq);
            d->connect_port(h, 1, out_l);
            d->connect_port(h, 2, out_r);
            if (has_lat) d->connect_port(h, 3, &lat_val);
        } else {
            d->connect_port(h, 0, in_l);
            d->connect_port(h, 1, in_r);
            d->connect_port(h, 2, out_l);
            d->connect_port(h, 3, out_r);
            if (has_lat) d->connect_port(h, 4, &lat_val);
        }
        d->activate(h);
        float peak = 0.0f;
        int nblocks = 8;
        for (int b = 0; b < nblocks; ++b) {
            if (inst && b == 1) d->connect_port(h, 0, &empty_seq);
            d->run(h, 256);
            if (b == 0 && has_lat && !inst && isfinite(lat_val) && lat_val > 0.0f) {
                int need = (lat_val >= 16384.0f) ? 64 : ((int)(((uint32_t)lat_val + 255u) / 256u) + 2);
                if (need > nblocks) nblocks = (need < 64) ? need : 64;
            }
            for (int s = 0; s < 256; ++s) {
                if (!isfinite(out_l[s]) || !isfinite(out_r[s])) {
                    fprintf(stderr, "lv2_smoke: non-finite output in %s\n", d->URI);
                    return 1;
                }
                if (fabsf(out_l[s]) > peak) peak = fabsf(out_l[s]);
                if (fabsf(out_r[s]) > peak) peak = fabsf(out_r[s]);
            }
        }
        if (peak <= 1e-4f) {
            fprintf(stderr, "lv2_smoke: silent output in %s (peak=%g)\n", d->URI, (double)peak);
            return 1;
        }
        if (has_lat && (lat_val < 0.0f || (!inst && lat_val <= 0.0f))) {
            fprintf(stderr, "lv2_smoke: unexpected latency for %s, got %g\n", d->URI, (double)lat_val);
            return 1;
        }
        d->deactivate(h);
        d->cleanup(h);
    }
    dlclose(dl);
    if (count == 0) { fprintf(stderr, "lv2_smoke: 0 plugins\n"); return 1; }
    printf("lv2_smoke: PASS (%u plugins verified, finite & non-silent, manifest + .ttl present)\n", count);
    return 0;
}
