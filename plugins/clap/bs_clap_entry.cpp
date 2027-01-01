/* bs_clap_entry.cpp: CLAP entry point and clap-wrapper AUv2/VST3 factory metadata. */
#include "bs_clap.h"

#include <clap/clap.h>
#include <clapwrapper/auv2.h>
#include <clapwrapper/vst3.h>
#include <cstring>

namespace {

bool CLAP_ABI bs_auv2_get_info(const clap_plugin_factory_as_auv2 * /*factory*/,
                               uint32_t index,
                               clap_plugin_info_as_auv2_t *info) {
    if (!info) {
        return false;
    }
    std::memset(info, 0, sizeof(*info));
    return bs_clap_get_auv2_codes(index, info->au_type, info->au_subt);
}

const clap_plugin_factory_as_auv2_t g_auv2_factory = {
    "Anml",
    "Anomaly",
    bs_auv2_get_info,
};

const void *CLAP_ABI bs_entry_get_factory(const char *factory_id) {
    if (!factory_id) {
        return nullptr;
    }
    if (std::strcmp(factory_id, CLAP_PLUGIN_FACTORY_INFO_AUV2) == 0) {
        return &g_auv2_factory;
    }
    return bs_clap_entry_get_factory(factory_id);
}

} // namespace

extern "C" {

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wattributes"
#endif

const CLAP_EXPORT struct clap_plugin_entry clap_entry = {
    CLAP_VERSION,
    bs_clap_entry_init,
    bs_clap_entry_deinit,
    bs_entry_get_factory,
};

#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

} // extern "C"
