#include "pilot_ui.h"

static PilotApi fan_reader;
static const struct fx_anchor funcs[]={{0x1dfdf6c,0x47464a80},{0x1e4f048,0x139c2461}};
static void fan_policy(PilotUiOption *o,void *user)
{
    (void)user;
    static const char *const names[]={"Auto","Minimum","Off in Rec","Always Off"};
    uintptr_t base=0;
    o->action_text="Unavailable";
    dl_iterate_phdr(find_app,&base);
    if (!fx_check_anchors(&fan_reader,base,funcs,2) ||
        !match(&fan_reader,base+FAN_PARENT+0x64,0x603,4) ||
        !match(&fan_reader,base+FAN_PARENT+0x78,base+funcs[0].off,8)) return;
    unsigned value=((unsigned (*)(void))(base+funcs[0].off))();
    if (value<4) o->action_text=names[value];
}
static PilotUiOption cooling[]={
    {.label="Sony Fan Policy",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=fan_policy},
};
static PilotUiOption fan_page[]={
    {.label="Burst Cooling",.kind=PILOT_UI_OPT_SUBMENU,.action_text="Read only",
     .sub_options=cooling,.sub_count=sizeof cooling/sizeof *cooling},
};
