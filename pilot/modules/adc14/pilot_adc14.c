#define _GNU_SOURCE
#include "../probe.h"
#include "state.h"
PILOT_DECLARE_MODULE_MODEL();
static void check(PilotUiOption *opt,void *user)
{
    (void)user;
    uint32_t data[16];
    opt->action_text=reader->read(0x220dc0,data,sizeof data)==PILOT_STATUS_OK ? adc_state(data) : "Read failed";
    (void)pilot_ui_show_text(opt->action_text,2500);
}
static PilotUiOption option={.label="ADC14: Read CP Table",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=check};
__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    return register_probe(api,"pilot_adc14.so",&option);
}
