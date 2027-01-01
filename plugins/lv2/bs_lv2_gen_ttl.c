/*
 * bs_lv2_gen_ttl.c: tiny C11 generator emitting BloodSound.lv2/manifest.ttl and
 * per-plugin .ttl files directly from libbs_plugins.a (zero Python).
 *
 * Usage: bs_lv2_gen_ttl <out_bundle_dir> <binary_filename>
 */

#include "bs_plugins.h"

#include <ctype.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define BS_LV2_URI_PREFIX "https://anoma.ly/plugins/blood-sound/"
#define BS_CLAP_ID_PREFIX "ly.anoma.blood-sound."

static bool slug_has_latency(const char *slug) {
    return strcmp(slug, "linear-eq") == 0 ||
           strcmp(slug, "mb-sat") == 0 ||
           strcmp(slug, "clipper") == 0 ||
           strcmp(slug, "color") == 0;
}

static void write_escaped(FILE *f, const char *s) {
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p == '"' || *p == '\\') fputc('\\', f);
        if (*p == '\n' || *p == '\r') fputc(' ', f);
        else fputc((int)*p, f);
    }
}

static void make_symbol(const char *name, uint32_t idx, char *out, size_t cap) {
    size_t n = 0;
    if (cap < 8) return;
    if (!isalpha((unsigned char)name[0])) {
        out[n++] = 'p';
        out[n++] = '_';
    }
    bool prev_us = false;
    for (const unsigned char *p = (const unsigned char *)name; *p && n + 6 < cap; ++p) {
        if (isalnum(*p)) {
            out[n++] = (char)tolower(*p);
            prev_us = false;
        } else if (!prev_us && n > 0) {
            out[n++] = '_';
            prev_us = true;
        }
    }
    while (n > 0 && out[n - 1] == '_') --n;
    out[n] = '\0';
    if (n == 0) snprintf(out, cap, "param_%u", idx);
}

static const char *lv2_class_for(uint32_t kind, const char *cat) {
    if (kind == 0u) return "lv2:InstrumentPlugin";
    if (strstr(cat, "EQ")) return "lv2:EQPlugin";
    if (strstr(cat, "Reverb")) return "lv2:ReverbPlugin";
    if (strstr(cat, "Delay")) return "lv2:DelayPlugin";
    if (strstr(cat, "Modulation")) return "lv2:ModulatorPlugin";
    if (strstr(cat, "Distortion")) return "lv2:DistortionPlugin";
    if (strstr(cat, "Dynamics")) return "lv2:DynamicsPlugin";
    if (strstr(cat, "Spatial")) return "lv2:SpatialPlugin";
    return "lv2:UtilityPlugin";
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: %s <out_bundle_dir> <binary_filename>\n", argv[0]);
        return 2;
    }
    const char *out_dir = argv[1];
    const char *bin_name = argv[2];
    if (bs_plug_rt_thread_enter() != 0) {
        fprintf(stderr, "bs_lv2_gen_ttl: thread enter failed\n");
        return 1;
    }

    char mpath[1024];
    snprintf(mpath, sizeof(mpath), "%s/manifest.ttl", out_dir);
    FILE *mf = fopen(mpath, "w");
    if (!mf) {
        fprintf(stderr, "bs_lv2_gen_ttl: cannot open %s\n", mpath);
        return 1;
    }
    fprintf(mf, "@prefix lv2:  <http://lv2plug.in/ns/lv2core#> .\n");
    fprintf(mf, "@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .\n\n");

    uint32_t count = bs_plugin_count();
    size_t pre_len = strlen(BS_CLAP_ID_PREFIX);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t d[10] = { 0 };
        char id[128] = { 0 }, name[128] = { 0 }, cat[64] = { 0 }, desc[256] = { 0 };
        if (bs_plugin_info(i, d, 10u, (uint8_t *)id, sizeof(id),
                           (uint8_t *)name, sizeof(name),
                           (uint8_t *)cat, sizeof(cat),
                           (uint8_t *)desc, sizeof(desc)) != 0) {
            fclose(mf);
            return 1;
        }
        const char *slug = strncmp(id, BS_CLAP_ID_PREFIX, pre_len) == 0 ? (id + pre_len) : id;
        bool is_inst = d[0] == 0u;
        bool has_lat = slug_has_latency(slug);

        fprintf(mf, "<%s%s>\n    a lv2:Plugin ;\n    lv2:binary <%s> ;\n    rdfs:seeAlso <%s.ttl> .\n\n",
                BS_LV2_URI_PREFIX, slug, bin_name, slug);

        char ppath[1024];
        snprintf(ppath, sizeof(ppath), "%s/%s.ttl", out_dir, slug);
        FILE *pf = fopen(ppath, "w");
        if (!pf) {
            fprintf(stderr, "bs_lv2_gen_ttl: cannot open %s\n", ppath);
            fclose(mf);
            return 1;
        }
        fprintf(pf, "@prefix atom: <http://lv2plug.in/ns/ext/atom#> .\n");
        fprintf(pf, "@prefix doap: <http://usefulinc.com/ns/doap#> .\n");
        fprintf(pf, "@prefix foaf: <http://xmlns.com/foaf/0.1/> .\n");
        fprintf(pf, "@prefix lv2:  <http://lv2plug.in/ns/lv2core#> .\n");
        fprintf(pf, "@prefix midi: <http://lv2plug.in/ns/ext/midi#> .\n");
        fprintf(pf, "@prefix rdf:  <http://www.w3.org/1999/02/22-rdf-syntax-ns#> .\n");
        fprintf(pf, "@prefix rdfs: <http://www.w3.org/2000/01/rdf-schema#> .\n");
        fprintf(pf, "@prefix urid: <http://lv2plug.in/ns/ext/urid#> .\n\n");

        fprintf(pf, "<%s%s>\n", BS_LV2_URI_PREFIX, slug);
        fprintf(pf, "    a lv2:Plugin , %s ;\n", lv2_class_for(d[0], cat));
        fprintf(pf, "    doap:name \""); write_escaped(pf, name); fprintf(pf, "\" ;\n");
        fprintf(pf, "    rdfs:comment \""); write_escaped(pf, desc); fprintf(pf, "\" ;\n");
        fprintf(pf, "    doap:license <https://opensource.org/licenses/MIT> ;\n");
        fprintf(pf, "    doap:maintainer [ foaf:name \"Anomaly\" ; foaf:homepage <https://github.com/anomalyco/blood-sound> ] ;\n");
        fprintf(pf, "    lv2:minorVersion 1 ;\n");
        fprintf(pf, "    lv2:microVersion 0 ;\n");
        fprintf(pf, "    lv2:optionalFeature lv2:hardRTCapable ;\n");
        if (is_inst) {
            fprintf(pf, "    lv2:requiredFeature urid:map ;\n");
        }
        fprintf(pf, "    lv2:port ");

        uint32_t p = 0;
        if (is_inst) {
            fprintf(pf, "[\n        a lv2:InputPort , atom:AtomPort ;\n"
                        "        atom:bufferType atom:Sequence ;\n"
                        "        atom:supports midi:MidiEvent ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"midi_in\" ;\n        lv2:name \"MIDI In\" ;\n    ]", p++);
            fprintf(pf, " , [\n        a lv2:AudioPort , lv2:OutputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"out_l\" ;\n        lv2:name \"Out L\" ;\n    ]", p++);
            fprintf(pf, " , [\n        a lv2:AudioPort , lv2:OutputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"out_r\" ;\n        lv2:name \"Out R\" ;\n    ]", p++);
        } else {
            fprintf(pf, "[\n        a lv2:AudioPort , lv2:InputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"in_l\" ;\n        lv2:name \"In L\" ;\n    ]", p++);
            fprintf(pf, " , [\n        a lv2:AudioPort , lv2:InputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"in_r\" ;\n        lv2:name \"In R\" ;\n    ]", p++);
            fprintf(pf, " , [\n        a lv2:AudioPort , lv2:OutputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"out_l\" ;\n        lv2:name \"Out L\" ;\n    ]", p++);
            fprintf(pf, " , [\n        a lv2:AudioPort , lv2:OutputPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"out_r\" ;\n        lv2:name \"Out R\" ;\n    ]", p++);
        }
        if (has_lat) {
            fprintf(pf, " , [\n        a lv2:OutputPort , lv2:ControlPort ;\n"
                        "        lv2:index %u ;\n        lv2:symbol \"latency\" ;\n        lv2:name \"Latency\" ;\n"
                        "        lv2:portProperty lv2:reportsLatency , lv2:integer ;\n    ]", p++);
        }

        for (uint32_t pi = 0; pi < d[4]; ++pi) {
            uint32_t mu[2] = { 0 };
            double mf64[3] = { 0.0, 1.0, 0.0 };
            char pn[128] = { 0 }, pu[32] = { 0 }, pm[64] = { 0 };
            if (bs_plugin_param_info(i, pi, mu, 2u, mf64, 3u,
                                     (uint8_t *)pn, sizeof(pn),
                                     (uint8_t *)pu, sizeof(pu),
                                     (uint8_t *)pm, sizeof(pm)) != 0) {
                fclose(pf);
                fclose(mf);
                return 1;
            }
            char sym[96];
            make_symbol(pn, pi, sym, sizeof(sym));
            fprintf(pf, " , [\n        a lv2:InputPort , lv2:ControlPort ;\n");
            fprintf(pf, "        lv2:index %u ;\n", p++);
            fprintf(pf, "        lv2:symbol \"%s\" ;\n", sym);
            fprintf(pf, "        lv2:name \""); write_escaped(pf, pn); fprintf(pf, "\" ;\n");
            fprintf(pf, "        lv2:default %.6g ;\n", mf64[2]);
            fprintf(pf, "        lv2:minimum %.6g ;\n", mf64[0]);
            fprintf(pf, "        lv2:maximum %.6g ;\n", mf64[1]);
            if ((mu[1] & 2u) != 0u) {
                fprintf(pf, "        lv2:portProperty lv2:integer ;\n");
                if (mf64[0] == 0.0 && mf64[1] == 1.0 && (mu[1] & 4u) != 0u) {
                    fprintf(pf, "        lv2:portProperty lv2:toggled ;\n");
                }
            }
            if ((mu[1] & 16u) != 0u && (mf64[1] - mf64[0]) <= 32.0) {
                int lo = (int)floor(mf64[0] + 0.5);
                int hi = (int)floor(mf64[1] + 0.5);
                fprintf(pf, "        lv2:portProperty lv2:enumeration ;\n");
                for (int k = lo; k <= hi; ++k) {
                    char lbl[96] = { 0 };
                    if (bs_plugin_param_text(i, pi, (double)k, (uint8_t *)lbl, sizeof(lbl)) == 0 && lbl[0]) {
                        fprintf(pf, "        lv2:scalePoint [ rdfs:label \"");
                        write_escaped(pf, lbl);
                        fprintf(pf, "\" ; rdf:value %d ] ;\n", k);
                    }
                }
            }
            fprintf(pf, "    ]");
        }
        fprintf(pf, " .\n");
        fclose(pf);
    }
    fclose(mf);
    return 0;
}
