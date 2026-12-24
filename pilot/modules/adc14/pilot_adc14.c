/* FX30 6.01 ADC14 selector table, ported from the RAMFX formal line.
 * Enum table, not a measurement of ADC bit depth. Verify-before-write;
 * mixed tables are refused outright; a failed transfer may have landed,
 * so nothing is ever blindly retried or rolled back.
 *
 * Cross-module API (visibility default, resolved lazily via dlsym):
 *   int pilot_adc14_probe(void)         state 0..3 or negative
 *   int pilot_adc14_change(unsigned)    mode 3 = restore stock, 4 = force A000
 * Modes 1/2 (control/candidate matrix writes) are not part of the formal
 * user surface; they remain reachable only through the exported function. */
#define _GNU_SOURCE
#include "pilot.h"
#include "pilot_ui.h"
#include <pthread.h>
#include <string.h>
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
#endif
PILOT_DECLARE_MODULE_MODEL();

static const PilotCpMemApi *cp;
static const uint32_t ADC_ADDR = 0x220dc0u;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

/* selector immediates: two CP code sites choosing the table row */
static const uint32_t SEL_ADDR[2] = {0x457314u, 0x4aaa9cu};
static const unsigned char SEL_STOCK[8] = {0x4f,0xf4,0x21,0x45, 0x4f,0xf4,0x21,0x46};
static const unsigned char SEL_A000[8]  = {0x4f,0xf4,0x20,0x45, 0x4f,0xf4,0x20,0x46};

static const unsigned char guard[32] = {
    1,0xa0,0,0, 2,0xa0,0,0, 1,0xa1,0,0, 2,0xa1,0,0,
    0xf0,0xb5,3,0xaf,0x2d,0xe9,0,7,5,0x46,0x0c,0x46,0xe9,0x6d,0x8e,0x68
};
static const unsigned char suffix[20] = {
    8,0x68,0x31,0x88,0x6f,0xf2,0x8c,0xf4,0x40,0xf2,
    0x6e,0x18,0,0x28,0xe0,0x60,0xc0,0xf2,0xa3,0x28
};
static const char *last = "Not probed";

/* byte layout matches cpapp-b-stock.bin offset 0x118dc0 (tail 70 47 00 bf). */
static int decode(const unsigned char *data)
{
    if (!data) return -2;
    if (data[0] != 0x70 || data[1] != 0x47 || data[2] != 0 || data[3] != 0xbf ||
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

/* stable read: two matching transfers of the whole line */
static int read_stable(uint32_t addr, unsigned char *out, unsigned len)
{
    unsigned char again[64];
    if (len > sizeof again) return -1;
    if (cp->read(addr, out, len) != PILOT_STATUS_OK) return -1;
    if (cp->read(addr, again, len) != PILOT_STATUS_OK) return -1;
    return memcmp(out, again, len) == 0 ? 0 : -1;
}

/* matrix table transaction: modes 1..3, exact ramfx semantics.
 * target = mode1->3 (A100 control), mode2->0 (A000 candidate), mode3->1 (stock). */
static int matrix_transaction(unsigned mode)
{
    unsigned char before[64], after[64], actual[64];
    if (mode < 1 || mode > 3) return -1;
    if (read_stable(ADC_ADDR, before, 64)) return -2;
    int state = decode(before);
    if (state < 0) return state;
    if (state == 2) return -5;               /* mixed: always refused */
    int target = mode == 1 ? 3 : mode == 2 ? 0 : 1;
    if (state == target) return target;
    if (state != 1 && target != 1) return -6; /* only via stock */
    memcpy(after, before, sizeof after);
    after[5] = (unsigned char)(0xa0 + (target >> 1));
    after[9] = (unsigned char)(0xa0 + (target & 1));
    if (cp->patch(ADC_ADDR, before, after, 64) != PILOT_STATUS_OK) return -7;
    if (read_stable(ADC_ADDR, actual, 64) || memcmp(actual, after, 64)) return -7;
    return target;
}

/* force the selector immediates to the A000 row. idempotent: both
 * uncompressed and lossless request the same patch. */
static int force_selector(void)
{
    unsigned char line[4];
    int wrote = 0;
    for (unsigned i = 0; i < 2; ++i) {
        if (read_stable(SEL_ADDR[i], line, 4)) return wrote ? -3 : -2;
        if (!memcmp(line, SEL_A000 + i * 4, 4)) continue;
        if (memcmp(line, SEL_STOCK + i * 4, 4)) return -3;
        if (cp->patch(SEL_ADDR[i], line, SEL_A000 + i * 4, 4) != PILOT_STATUS_OK) return -3;
        wrote = 1;
        if (read_stable(SEL_ADDR[i], line, 4) || memcmp(line, SEL_A000 + i * 4, 4)) return -3;
    }
    return 1;
}

static int restore_selector(void)
{
    unsigned char line[4];
    for (unsigned i = 0; i < 2; ++i) {
        if (read_stable(SEL_ADDR[i], line, 4)) return -2;
        if (!memcmp(line, SEL_STOCK + i * 4, 4)) continue;
        if (memcmp(line, SEL_A000 + i * 4, 4)) return -2;
        if (cp->patch(SEL_ADDR[i], line, SEL_STOCK + i * 4, 4) != PILOT_STATUS_OK) return -3;
        if (read_stable(SEL_ADDR[i], line, 4) || memcmp(line, SEL_STOCK + i * 4, 4)) return -3;
    }
    return 1;
}

/* ramfx_adc14_change equivalent. serialized across modules. */
static int change_locked(unsigned mode)
{
    if (mode < 1 || mode > 4) return -1;
    if (mode == 4) return force_selector();
    if (mode == 3) {
        int rc = matrix_transaction(3);
        if (rc < 0) return rc;
        /* matrix restoration may have written already: never retry this phase */
        rc = restore_selector();
        return rc == -2 ? -3 : rc == 1 ? 1 : rc;
    }
    return matrix_transaction(mode);
}

__attribute__((visibility("default")))
int pilot_adc14_change(unsigned mode)
{
    pthread_mutex_lock(&g_lock);
    int rc = change_locked(mode);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

__attribute__((visibility("default")))
int pilot_adc14_probe(void)
{
    unsigned char data[64];
    pthread_mutex_lock(&g_lock);
    int rc = read_stable(ADC_ADDR, data, 64);
    if (!rc) rc = decode(data);
    pthread_mutex_unlock(&g_lock);
    return rc;
}

/* ---------- menu ---------- */
static void show(PilotUiOption *opt, const char *text)
{
    last = text;
    opt->action_text = text;
    (void)pilot_ui_show_text(text, 3000);
}

static void probe(PilotUiOption *opt, void *user)
{
    (void)user;
    int state = pilot_adc14_probe();
    if (state >= 0) { show(opt, state_name(state)); return; }
    show(opt, state == -3 ? "CP guard mismatch" :
         state == -4 ? "Unknown CP table" : "CP read unstable/failed");
}

static void force_a000(PilotUiOption *opt, void *user)
{
    (void)user;
    int rc = pilot_adc14_change(4);
    show(opt, rc == 1 ? "A000 forced" : "A000 patch rejected");
}

static void restore(PilotUiOption *opt, void *user)
{
    (void)user;
    int rc = pilot_adc14_change(3);
    if (rc == 1) { show(opt, "Stock table restored"); return; }
    show(opt, rc == -5 ? "Mixed table: refused" :
         rc == -6 ? "Restore Stock first" :
         rc == -3 ? "Restore unverified" : "Restore failed");
}

static void status(PilotUiOption *opt, void *user)
{
    (void)user;
    opt->action_text = last;
}

static PilotUiOption options[] = {
    {.label="ADC14: Probe CP Table", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Read", .on_change=probe},
    {.label="ADC14: Force A000", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Apply", .on_change=force_a000},
    {.label="ADC14: Restore Stock", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Restore", .on_change=restore},
    {.label="ADC14: Last Status", .kind=PILOT_UI_OPT_ACTION,
     .action_text="Not probed", .on_change=status},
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
