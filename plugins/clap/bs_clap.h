/* bs_clap.h: internal C linkage interface between bs_clap.c and bs_clap_entry.cpp. */
#ifndef BS_CLAP_H
#define BS_CLAP_H

#include <clap/clap.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool CLAP_ABI bs_clap_entry_init(const char *plugin_path);
void CLAP_ABI bs_clap_entry_deinit(void);
const void *CLAP_ABI bs_clap_entry_get_factory(const char *factory_id);
bool bs_clap_get_auv2_codes(uint32_t index, char au_type[5], char au_subt[5]);

#ifdef __cplusplus
}
#endif

#endif /* BS_CLAP_H */
