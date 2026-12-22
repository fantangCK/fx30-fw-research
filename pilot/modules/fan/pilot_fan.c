#define _GNU_SOURCE
#include "pilot_ui.h"
#include "../app_base.h"
#include "../fx30_abi.h"
PILOT_DECLARE_MODULE_MODEL();
static uint32_t (*policy)(void);
static void (*set_row)(uint32_t);
static unsigned baseline=4, last=4;
static const char *const labels[]={"Read current","Auto","Minimum","Off in Rec","Always Off"};
static void change(PilotUiOption *, void *);
static PilotUiOption confirm[]={
    {.label="Cancel",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
    {.label="Overheat risk: confirm",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
};
static PilotUiOption options[]={
    {.label="Fan Policy",.kind=PILOT_UI_OPT_ENUM,.choices=labels,.choice_count=4,.on_change=change},
    {.label="Always Off",.kind=PILOT_UI_OPT_SUBMENU,.sub_options=confirm,.sub_count=2},
    {.label="Restore Fan",.kind=PILOT_UI_OPT_ACTION,.on_change=change},
};
static const char *apply(unsigned before, unsigned target, int restore)
{
    if (before>3 || target>3) return "Fan unavailable";
    if (restore && before!=last) return "External change, refused";
    if (before!=target) {
        set_row(0x9fd+target);
        unsigned after=policy();
        if (after!=target) {
            if (after!=before && after<4) set_row(0x9fd+before);
            return policy()==before ? "Fan change rejected" : "Check fan manually";
        }
        if (before!=last) baseline=before;
        last=target;
    }
    if (restore) baseline=last=4;
    return labels[target+1];
}
static void change(PilotUiOption *opt, void *user)
{
    (void)user;
    unsigned v=policy();
    const char *msg="Cancelled";
    if (opt==options) {
        if (!opt->value) msg=v<4 ? labels[v+1] : "Fan unavailable";
        else msg=(unsigned)opt->value<=3 ? apply(v,opt->value-1,0) : "Invalid policy";
    } else if (opt==confirm+1) msg=apply(v,3,0);
    else if (opt==options+2) msg=baseline<4 ? apply(v,baseline,1) : "No saved changes";
    v=policy();
    options->value=v<3 ? (int)v+1 : 0;
    options[1].action_text=v==3 ? "Active" : "Confirm";
    (void)pilot_ui_show_text(msg,2500);
}
__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    uintptr_t base=0, ops[3];
    dl_iterate_phdr(find_app,&base);
    const struct fx_anchor funcs[]={{0x1dfdf6c,0x47464a80},{0x1e4f048,0x139c2461}};
    if (!fx_check_anchors(api,base,funcs,2) || api->memory_read(base+0x432a900,ops,sizeof ops)!=PILOT_STATUS_OK ||
        ops[0]!=base+funcs[0].off || ops[2]!=base+funcs[1].off) return PILOT_STATUS_UNSUPPORTED;
    policy=(uint32_t (*)(void))ops[0];
    set_row=(void (*)(uint32_t))ops[2];
    return pilot_ui_register_options("pilot_fan.so",options,3);
}
