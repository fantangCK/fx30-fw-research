/* FX30 6.01 Creative Look engine ported from the RAMFX formal line (cl.c).
 * Full CP matrix-pack transaction with rollback and load-time recovery:
 * Original / FL2+FL3 / Fujifilm / Leica. Verify-before-write throughout;
 * a failed transfer may have landed, so nothing is ever blindly retried. */
#define _GNU_SOURCE
#include "pilot.h"
#include "pilot_ui.h"
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
#endif
PILOT_DECLARE_MODULE_MODEL();

/* stock_indices, stock_matrices, fl2fl3, fuji, leica: generated tables,
 * byte-identical to ramfx/modules/creative-look/cl-data.h. */
#ifndef PILOT_LOOK_TONE
#include "cl-data.h"
#endif
#include "../menu_ui/menu_cl_labels.inc"

enum { CL_ORIGINAL = 0, CL_FL2_FL3 = 1, CL_FUJIFILM = 2, CL_LEICA = 3,
       INDEX = 0x01329a40, AUX = 0x0132dc80, GRID = 0x01329aa8,
       STRIDE = 768, MATRIX = 576, WINDOW = 640, MAP_BYTES = 128,
       /* Observed FX30 6.01 native Creative Look/ST caption RID. */
       NATIVE_LOOK_RID = 0x020063acu };

static const PilotCpMemApi *cp;
static atomic_int current;
static const PilotModuleLogApi *module_log;
static void report(int request,int result,const char *msg)
{
    char line[144];
    snprintf(line,sizeof line,"CL request=%d result=%d current=%d detail=%s",request,result,atomic_load(&current),msg);
    if (module_log && module_log->print) module_log->print(module_log,line);
}
#ifdef PILOT_LOOK_TONE
enum { IO_LIMIT = 1024 };
#else
enum { IO_LIMIT = WINDOW };
static const unsigned char *const packs[] = {NULL, fl2fl3, fuji, leica};
static const unsigned char zeros[MATRIX];
static unsigned char before[7][WINDOW], after[7][WINDOW];
#endif
static char detail[40] = "Look Idle";

static const char *native_look_label(int pack)
{
    /* The ST caption is a single slot, not the pack selector. */
    return pilot_cl_matrix_text("ST", pack);
}

__attribute__((visibility("default")))
const char *pilot_cl_native_label_v1(void)
{
    return native_look_label(atomic_load(&current));
}

/* Also publish the real CL resource IDs. The live-view caption alone
 * does not cover the native picker. NULL clears prior pack overrides. */
static unsigned publish_cl_rows(int pack, PilotStatus (*set)(uint32_t, const char *))
{
    unsigned failed = 0;
    for (size_t i=0; i<sizeof pilot_cl_labels / sizeof pilot_cl_labels[0]; ++i) {
        const char *text = pack >= 1 && pack <= 3 ? pilot_cl_labels[i].labels[pack-1] : NULL;
        if (set(pilot_cl_labels[i].rid, text) != PILOT_STATUS_OK) failed |= 1u << i;
    }
    return failed;
}

static void update_native_look_label(int pack)
{
    const char *label = native_look_label(pack);
    PilotStatus st = pilot_ui_set_rid_override(NATIVE_LOOK_RID, label);
    unsigned failed = publish_cl_rows(pack, pilot_ui_set_rid_override);
    char line[128];
    snprintf(line, sizeof line, "CL native label rid=0x%x pack=%d text=%s status=%d rows_failed=0x%02x",
             NATIVE_LOOK_RID, pack, label ? label : "ST", (int)st, failed);
    if (module_log && module_log->print) module_log->print(module_log, line);
}

/* ---------- CP transport: stable reads, verified compare-write ---------- */
static int read_window(void *ctx, unsigned address, unsigned char *out, unsigned size)
{
    (void)ctx;
    unsigned char again[IO_LIMIT];
    if (size > IO_LIMIT) return 0;
    if (cp->read(address, out, size) != PILOT_STATUS_OK) return 0;
    if (cp->read(address, again, size) != PILOT_STATUS_OK) return 0;
    return memcmp(out, again, size) == 0;
}

static int replace(void *ctx, unsigned address, const unsigned char *expected,
                   const unsigned char *desired, unsigned size)
{
    (void)ctx;
    unsigned char line[IO_LIMIT];
    if (size > IO_LIMIT) return 0;
    if (!read_window(ctx, address, line, size) || memcmp(line, expected, size)) return 0;
    if (!memcmp(expected, desired, size)) return 1;
    if (cp->write(address, desired, size) != PILOT_STATUS_OK) return 0;
    return read_window(ctx, address, line, size) && !memcmp(line, desired, size);
}

/* ---------- engine: byte-faithful port of ramfx cl.c ---------- */
int pilot_cl_current(void) { return atomic_load(&current); }
__attribute__((visibility("default"))) int pilot_cl_current_v1(void) { return pilot_cl_current(); }

#ifdef PILOT_LOOK_TONE
#include "look_tone.inc"
#else
static const unsigned char *matrix(int pack, unsigned slot)
{
    if (!pack || (pack == 1 && slot >= 4)) return zeros;
    return packs[pack] + slot * MATRIX;
}

static void indices(unsigned char *map, int pack)
{
    static const unsigned char offsets[] = {0,1,6,21,22,27,41,42,43,44,45,46,47,48};
    static const unsigned char combined[] = {22,24,23,22,24,23,26,25,27,28,26,25,27,28};
    memcpy(map, stock_indices, sizeof stock_indices);
    if (pack == 1) {
        map[43] = 22; map[44] = 24; map[47] = 23; map[48] = 25;
    } else if (pack) {
        for (unsigned i = 0; i < sizeof offsets; ++i) map[offsets[i]] = combined[i];
    }
}

/* A newly loaded module can start with an already populated CP table.
   Fuji and Leica share indices, so require exactly one complete match. */
static int identify_pack(void *ctx, const unsigned char *map,
                         int (*read_window_fn)(void *, unsigned, unsigned char *, unsigned))
{
    unsigned char expected[sizeof stock_indices], buf[WINDOW];
    unsigned candidates = 0;
    for (int p = 1; p <= 3; ++p) {
        indices(expected, p);
        if (!memcmp(map, expected, sizeof expected)) candidates |= 1u << p;
    }
    for (unsigned i = 0; candidates && i < 7; ++i) {
        if (!read_window_fn(ctx, AUX + i*STRIDE, buf, WINDOW)) return 0;
        for (int p = 1; p <= 3; ++p)
            if ((candidates & (1u << p)) && memcmp(buf + 40, matrix(p, i), MATRIX))
                candidates &= ~(1u << p);
    }
    for (int p = 1; p <= 3; ++p)
        if (candidates == (1u << p)) return p;
    return 0;
}

/* The transport compares the entire aligned window before each write and reads it back. */
static int cl_transaction(void *ctx, int pack,
                          int (*read_fn)(void *, unsigned, unsigned char *, unsigned),
                          int (*replace_fn)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned))
{
    int old = pilot_cl_current();
    if (old < CL_ORIGINAL || old > CL_LEICA || pack < CL_ORIGINAL || pack > CL_LEICA)
        return -2;
    unsigned char original[MAP_BYTES], stock[MAP_BYTES], target[MAP_BYTES], buffer[WINDOW];
    if (!read_fn(ctx, INDEX, original, MAP_BYTES)) {
        snprintf(detail,sizeof detail,"CL index read failed"); return -1;
    }
    memcpy(stock, original, MAP_BYTES);
    indices(stock + 30, old);
    /* Matching indices alone cannot distinguish Fuji from Leica after resume. */
    if (old==CL_FUJIFILM || old==CL_LEICA || memcmp(original, stock, MAP_BYTES)) {
        old = identify_pack(ctx, original + 30, read_fn);
        indices(stock + 30, old);
    }
    if (memcmp(original, stock, MAP_BYTES)) {
        unsigned first = 0, count = 0;
        for (unsigned i = 0; i < sizeof stock_indices; ++i) {
            if (original[30+i] == stock[30+i]) continue;
            if (!count++) first = i;
        }
        snprintf(detail, sizeof detail, "CL i%02u got%02X exp%02X n%02u",
                 first, (unsigned)original[30+first], (unsigned)stock[30+first], count);
        return -1;
    }
    indices(stock + 30, 0);
    memcpy(target, stock, MAP_BYTES);
    indices(target + 30, pack);
    for (unsigned i = 0; i < 5; ++i) {
        if (!read_fn(ctx, GRID - 40 + 2*i*STRIDE, buffer, WINDOW) ||
            memcmp(buffer + 40, stock_matrices + i*MATRIX, MATRIX)) {
            snprintf(detail, sizeof detail, "CL grid%u mismatch", i);
            return -1;
        }
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (!read_fn(ctx, AUX + i*STRIDE, before[i], WINDOW) ||
            memcmp(before[i] + 40, matrix(old, i), MATRIX)) {
            snprintf(detail, sizeof detail, "CL aux%u mismatch", i);
            return -1;
        }
        memcpy(after[i], before[i], WINDOW);
        memcpy(after[i] + 40, matrix(pack, i), MATRIX);
    }
    if (old != pilot_cl_current()) {
        if (!read_fn(ctx, INDEX, buffer, MAP_BYTES) ||
            memcmp(buffer, original, MAP_BYTES)) return -1;
        atomic_store(&current, old);
    }
    if (pack == old) return 0;
    /* Disconnect live auxiliary slots before reusing them. Publish the new map last. */
    unsigned attempted = 0;
    if (old && !replace_fn(ctx, INDEX, original, stock, MAP_BYTES)) goto rollback;
    while (attempted < 7) {
        unsigned i = attempted++;
        if (memcmp(before[i], after[i], WINDOW) &&
            !replace_fn(ctx, AUX + i*STRIDE, before[i], after[i], WINDOW)) goto rollback;
    }
    if (!replace_fn(ctx, INDEX, stock, target, MAP_BYTES)) goto rollback;
    atomic_store(&current, pack);
    snprintf(detail, sizeof detail, "Look Applied");
    return 0;
rollback:
    if (!read_fn(ctx, INDEX, buffer, MAP_BYTES)) goto recovery;
    if (!attempted && !memcmp(buffer, original, MAP_BYTES)) return -1;
    if (memcmp(buffer, stock, MAP_BYTES) &&
        !replace_fn(ctx, INDEX, target, stock, MAP_BYTES)) goto recovery;
    while (attempted) {
        unsigned i = --attempted;
        unsigned address = AUX + i*STRIDE;
        if (!read_fn(ctx, address, buffer, WINDOW)) goto recovery;
        if (memcmp(buffer, before[i], WINDOW) &&
            !replace_fn(ctx, address, after[i], before[i], WINDOW)) goto recovery;
    }
    if (old && !replace_fn(ctx, INDEX, stock, original, MAP_BYTES)) goto recovery;
    snprintf(detail, sizeof detail, "Look Failed");
    return -1;
recovery:
    atomic_store(&current, -1);
    snprintf(detail, sizeof detail, "Restart Required");
    return -2;
}

/* Do not infer Original from a cached value or an index alone. */
static int live_pack(void)
{
    unsigned char map[MAP_BYTES],check[WINDOW];
    if (!read_window(NULL,INDEX,map,sizeof map)) return -1;
    int pack=0;
    if (memcmp(map+30,stock_indices,sizeof stock_indices)) {
        pack=identify_pack(NULL,map+30,read_window);
        if (!pack) return -1;
    } else {
        for (unsigned i=0;i<7;i++)
            if (!read_window(NULL,AUX+i*STRIDE,check,WINDOW) || memcmp(check+40,zeros,MATRIX)) return -1;
    }
    if (!read_window(NULL,INDEX,check,MAP_BYTES) || memcmp(check,map,MAP_BYTES)) return -1;
    return pack;
}
static int state_pack(int state) { return state; }
#endif
static atomic_flag cl_busy=ATOMIC_FLAG_INIT;
static int cl_apply(int pack, int explicit_restore)
{
    if (atomic_flag_test_and_set(&cl_busy)) return -3;
    snprintf(detail,sizeof detail,"CL transaction failed");
#ifdef PILOT_LOOK_TONE
    int rc=tone_select(pack,explicit_restore);
    if (!rc) {
        snprintf(detail,sizeof detail,"%s",tone_names[pack]);
        update_native_look_label(pack);
    }
#else
    (void)explicit_restore;
    int rc=cl_transaction(NULL,pack,read_window,replace);
    if (!rc) {
        int live=live_pack();
        int live_again = live >= 0 ? live_pack() : -1;
        if (live != pack || live_again != pack) {
            atomic_store(&current,-1);
            snprintf(detail,sizeof detail,"CL verify failed");
            rc=-2;
        } else {
            snprintf(detail,sizeof detail,"Verified");
            update_native_look_label(pack);
        }
    }
#endif
    report(pack,rc,detail);
    atomic_flag_clear(&cl_busy);
    return rc;
}

static int cl_select(int pack) { return cl_apply(pack,0); }

/* ---------- menu ---------- */
static const char *const look_labels[] = {"Original", "FL2/FL3", "Fujifilm", "Leica"};

static void show(PilotUiOption *opt, const char *text)
{
    if (opt->kind == PILOT_UI_OPT_ACTION) opt->action_text = text;
    (void)pilot_ui_show_text(text, 3000);
}

static void on_look(PilotUiOption *opt, void *user)
{
    (void)user;
    int pack = opt->value;
    if (pilot_cl_current() < 0) { show(opt, "Restart Required"); return; }
    int rc = cl_select(pack);
    if (rc==-3) { opt->value=pilot_cl_current(); return; }
    if (!rc) {
        opt->value = pack;
        show(opt, look_labels[pack]);
        return;
    }
    opt->value = pilot_cl_current() >= 0 ? pilot_cl_current() : 0;
    show(opt, pilot_cl_current() < 0 ? "Restart Required" :
         detail[0] ? detail : "Look Failed");
}

static PilotUiOption options[3];
static void on_check(PilotUiOption *opt, void *user)
{
    (void)user;
    if (atomic_flag_test_and_set(&cl_busy)) return;
    int live=live_pack();
#ifdef PILOT_LOOK_TONE
    const char *label=live<0 ? "CP unknown" : tone_names[live];
#else
    const char *label=live<0 ? "CP unknown" : look_labels[live];
#endif
    if (live >= 0) {
        int live_again = live_pack();
        if (live_again != live) {
            live = -1;
            label = "CP unstable";
        } else if (pilot_cl_current() >= 0) {
            atomic_store(&current,state_pack(live));
            options[0].value=state_pack(live);
            update_native_look_label(state_pack(live));
        }
    }
    report(-1,live,label);
    atomic_flag_clear(&cl_busy);
    show(opt,pilot_cl_current()<0 ? "Restart Required" : label);
}
static void on_restore(PilotUiOption *opt, void *user)
{
    (void)user;
    if (pilot_cl_current()<0) { show(opt,"Restart Required"); return; }
    int rc=cl_apply(CL_ORIGINAL,1);
    if (rc==-3) return;
    if (!rc) options[0].value=CL_ORIGINAL;
    show(opt,!rc ? "Original restored" : detail);
}

static PilotUiOption options[] = {
    {.label="Creative Look", .kind=PILOT_UI_OPT_ENUM, .choices=look_labels,
     .choice_count=4, .on_change=on_look},
    {.label="Check Look State", .kind=PILOT_UI_OPT_ACTION, .action_text="Read",
     .on_change=on_check},
    {.label="Restore Original Look", .kind=PILOT_UI_OPT_ACTION, .action_text="Restore",
     .on_change=on_restore},
};

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < offsetof(PilotCpMemApi, patch_async) + sizeof(api->cp_mem->patch_async) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    module_log=api->mlog;
    cp = api->cp_mem;
#ifdef PILOT_LOOK_TONE
    report(-1,0,"LOOK_TONE 601 recovery v2; unchecked");
#endif
    return pilot_ui_register_options("pilot_looks.so", options,
                                     sizeof(options) / sizeof(options[0]));
}
