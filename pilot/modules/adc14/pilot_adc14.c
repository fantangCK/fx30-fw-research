#include "../probe.h"
#include "pilot.h"
#include "pilot_ui.h"
#include <string.h>

PILOT_DECLARE_MODULE_MODEL();

static const PilotCpMemApi *cp;
static const uint32_t ADC_ADDR = 0x220dc0u;
static const unsigned char guard[32] = {
    1,0xa0,0,0, 2,0xa0,0,0, 1,0xa1,0,0, 2,0xa1,0,0,
    0xf0,0xb5,3,0xaf,0x2d,0xe9,0,7,5,0x46,0x0c,0x46,0xe9,0x6d,0x8e,0x68
};
static const unsigned char suffix[20] = {
    8,0x68,0x31,0x88,0x6f,0xf2,0x8c,0xf4,0x40,0xf2,
    0x6e,0x18,0,0x28,0xe0,0x60,0xc0,0xf2,0xa3,0x28
};
static const char *last = "Not probed";

static int decode(const unsigned char *data)
{
    if (!data) return -2;
    if (data[0] != 0x70 || data[1] != 0x47 || data[2] || data[3] ||
        memcmp(data + 12, guard, sizeof guard) ||
        memcmp(data + 44, suffix, sizeof suffix)) return -3;
    for (unsigned i = 4; i <= 8; i += 4)
        if (data[i] || data[i + 2] || data[i + 3] ||
            (data[i + 1] != 0xa0 && data[i + 1] != 0xa1)) return -4;
    return (data[5] == 0xa1) * 2 + (data[9] == 0xa1);
}

static const char *state_name(int state)
{
    static const char *names[] = {
        "Table A000/A000", "Stock A000/A100", "Mixed A100/A000", "Table A100/A100"
    };
    return state >= 0 && state < 4 ? names[state] : "Unknown CP table";
}

static int read_table(unsigned char out[64])
{
    return cp->read(ADC_ADDR, out, 64) == PILOT_STATUS_OK ? 0 : -1;
}

static void show(PilotUiOption *opt, const char *text)
{
    last = text;
    opt->action_text = text;
    (void)pilot_ui_show_text(text, 3000);
}

static void probe(PilotUiOption *opt, void *user)
{
    (void)user;
    unsigned char data[64];
    if (read_table(data)) { show(opt, "CP read failed"); return; }
    int state = decode(data);
    show(opt, state >= 0 ? state_name(state) :
         state == -3 ? "CP guard mismatch" : "Unknown CP table");
}

static void change(PilotUiOption *opt, void *user)
{
    unsigned mode = (unsigned)(uintptr_t)user;
    unsigned char before[64], after[64], actual[64];
    if (mode < 1 || mode > 3 || read_table(before)) { show(opt, "CP read failed"); return; }
    int state = decode(before);
    if (state < 0) { show(opt, "CP guard mismatch"); return; }
    int target = mode == 1 ? 3 : mode == 2 ? 0 : 1;
    if (state == target) { show(opt, "Already selected"); return; }
    if (state == 2 && target != 1) { show(opt, "Restore Stock first"); return; }
    if (state != 1 && target != 1) { show(opt, "Restore Stock first"); return; }
    memcpy(after, before, sizeof after);
    after[5] = (unsigned char)(0xa0 + (target >> 1));
    after[9] = (unsigned char)(0xa0 + (target & 1));
    if (cp->patch(ADC_ADDR, before, after, 64) != PILOT_STATUS_OK ||
        read_table(actual) || memcmp(actual, after, 64)) {
        show(opt, "Unverified: probe again");
        return;
    }
    show(opt, state_name(target));
}

static void restore(PilotUiOption *opt, void *user)
{
    (void)user;
    unsigned char before[64], after[64], actual[64];
    if (read_table(before)) { show(opt, "CP read failed"); return; }
    int state = decode(before);
    if (state < 0) { show(opt, "CP guard mismatch"); return; }
    if (state == 1) { show(opt, "Stock already"); return; }
    memcpy(after, before, sizeof after);
    after[5] = 0xa0; after[9] = 0xa1;
    if (cp->patch(ADC_ADDR, before, after, 64) != PILOT_STATUS_OK ||
        read_table(actual) || memcmp(actual, after, 64)) {
        show(opt, "Restore unverified");
        return;
    }
    show(opt, "Stock table restored");
}

static PilotUiOption options[] = {
    {.label="ADC14: Probe CP Table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Read", .on_change=probe},
    {.label="Select A100/A100 table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Apply", .on_change=change, .user=(void *)(uintptr_t)1},
    {.label="Select A000/A000 table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Apply", .on_change=change, .user=(void *)(uintptr_t)2},
    {.label="Select A000/A100 mixed table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Apply", .on_change=change, .user=(void *)(uintptr_t)3},
    {.label="Restore Stock ADC table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Restore", .on_change=restore},
};

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version != PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < sizeof(*api->cp_mem) ||
        !api->cp_mem->read || !api->cp_mem->patch)
        return PILOT_STATUS_UNSUPPORTED;
    cp = api->cp_mem;
    return pilot_ui_register_options("pilot_adc14.so", options,
                                     sizeof(options) / sizeof(options[0]));
}
