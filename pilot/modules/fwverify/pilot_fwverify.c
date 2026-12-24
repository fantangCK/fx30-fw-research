#include "pilot.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

PILOT_DECLARE_MODULE_MODEL();
static const PilotApi *api;

static void log_line(const char *s) {
    if (api && api->log && api->log->print) (void)api->log->print(s);
}

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *p)
{
    uint8_t cpb[4] = {0};
    if (!p || p->abi_version < PILOT_ABI_VERSION || p->struct_size < sizeof(*p))
        return PILOT_STATUS_INVALID_ARGUMENT;
    api = p;
    if (!(p->feature_flags & PILOT_FEATURE_APPFW_MEMORY) || !p->memory_read)
        return PILOT_STATUS_UNSUPPORTED;
    log_line("fwverify: AP memory API ready");
    if (p->cp_mem && p->cp_mem->read &&
        p->cp_mem->read(0x128000u, cpb, sizeof(cpb)) == PILOT_STATUS_OK)
        log_line("fwverify: CP code readable");
    return PILOT_STATUS_OK;
}
