#pragma once
#include "pilot_ui.h"
static const PilotCpMemApi *reader;
static PilotStatus register_probe(const PilotApi *api,const char *name,PilotUiOption *option)
{
    if (!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags&PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size<sizeof(*reader) || !api->cp_mem->read) return PILOT_STATUS_UNSUPPORTED;
    reader=api->cp_mem;
    return pilot_ui_register_options(name,option,1);
}
