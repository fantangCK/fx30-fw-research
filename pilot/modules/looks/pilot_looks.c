#define _GNU_SOURCE
#include "../probe.h"
#include "state.h"
PILOT_DECLARE_MODULE_MODEL();
static void check(PilotUiOption *opt,void *user)
{
    (void)user;
    uint8_t data[128];
    opt->action_text=reader->read(0x1329a40,data,sizeof data)==PILOT_STATUS_OK ? looks_state(data) : "Read failed";
    (void)pilot_ui_show_text(opt->action_text,2500);
}
static PilotUiOption option={.label="Looks: Check Index",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=check};
__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    return register_probe(api,"pilot_looks.so",&option);
}
