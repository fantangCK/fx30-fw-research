#include "../camera/video-rates.h"
/* FX30 6.01 QEMU: independent native RAMFX menu. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <time.h>
#include "menu-log.h"
#include "menu-types.h"
#include "menu-runtime.h"
#include "menu-actions.h"
#include "menu-feature-runtime.h"
#include "menu-recording.h"
#include "menu-render.h"
#include "menu-loader.h"
#include "menu-service.h"
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_detach,pthread_detach@GLIBC_2.17");
#endif

#if !defined(RAMFX_ADC14_LAB) && !defined(RAMFX_SENSOR_TRACE) && !defined(RAMFX_RAW_ADC_NO_WATCHDOG)
#define RAMFX_RAW_ADC_WATCHDOG 1
#endif

text_rid_fn original_rid;
text_cstr_fn original_cstr;
int attempted;
#ifdef RAMFX_SUBMENU
#include "../features.h"
#include "../raw/raw-target.h"
/* Two-level pseudo-nested design (ramfx/menu-next-plan.md), positional slots:
   exactly SLOT_COUNT rows are enumerated at all times; every level transition
   rewrites the per-slot contents but keeps the physical count fixed.  Because slots sit
   at stock positions 0..SLOT_COUNT-1, the stock-rid cursor-resolution thread
   (which bypasses the paint substitution via a thread-local) always resolves
   text positionally -- the label it finds is whatever the slot currently means,
   which is correct by construction regardless of the logical row. */
#include "menu-layout.h"
/* Stock inline-table rid order at 0x43a8180, used for preimage verification and
   for the positional cursor-resolution mapping in set_text. */
const uint32_t stock_rids[9] = {
    0x021c62b0, 0x021c6d68, 0x021c647e, 0x021c641b, 0x021c63bb,
    0x021c6522, 0x021c6432, 0x021c6ba1, 0x021c7ae8,
};
_Static_assert(FIRST_GID + SLOT_COUNT <= STATE_COUNT && PREVIEW_GID < STATE_COUNT,
               "RAMFX IDs must fit the stock state table");
_Alignas(8) unsigned char descriptor[0x50 + SLOT_COUNT * 0x10];
ctrl_fn original_ctrl;
view_fn original_view;
event_fn original_confirm, original_shortcut, original_shortcut2, original_event;
leave_fn original_leave;
refresh_fn original_refresh;
setting_fn original_setting;
id_fn group_id, list_row_id, confirm_row_id;
focus_fn original_focus;
void *list_owner;
int list_closing;
void *view_owner;
uintptr_t app_base;
/* Initial/explicit RAW synchronization; the resident watchdog covers warm-resume loss. */
int sync_raw_adc(int loading)
{
    unsigned target = 0;
    for (unsigned attempt = 0; attempt < (loading ? 3u : 1u); ++attempt) {
        if (attempt) usleep(250000);
        if (!ramfx_raw_available(app_base)) {
            if (target) return 0; /* Mode changed while waiting. */
            continue;
        }
        unsigned mode = ramfx_raw_adc_mode(app_base);
        if ((target && target != mode) || !ramfx_raw_available(app_base)) return 0;
        target = mode;
        int rc = ramfx_adc14_change(mode);
        MENU_LOG("FX30_RAMFX_ADC14 try=%u mode=%u rc=%d\n", attempt+1, mode, rc);
        if (rc == 1) return 1;
        /* Modes 3/4: only session setup and pre-write read failures are safe. */
        if (rc != -1 && rc != -2) return 0;
    }
    return 0;
}

#ifdef RAMFX_RAW_ADC_WATCHDOG
/* BEGIN raw adc watchdog */
static long long raw_adc_boot_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_BOOTTIME, &t)) return -1;
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000LL;
}

static int raw_adc_boot_jump(long long *last)
{
    long long now = raw_adc_boot_ms();
    if (now < 0) return 0;
    if (*last >= 0) {
        long long elapsed = now - *last;
        *last = now;
        /* The loop normally wakes every 250 ms. A much longer BOOTTIME step
         * means a suspend/warm-resume boundary has probably been crossed. */
        return elapsed > 700;
    }
    *last = now;
    return 0;
}

static unsigned raw_maintenance_due(unsigned *phase, unsigned failures,
                                    unsigned normal_mask, unsigned failure_mask)
{
    unsigned mask = failures ? failure_mask : normal_mask;
    return !(++*phase & mask);
}

/* Non-ADC warm-resume maintenance.  HS200M is cheap direct-memory state and
 * is checked at a slow cadence; Creative Look uses CP DMA, so it is checked
 * only when a custom pack is active or a previous sync failed.  A boot-time
 * jump forces both checks immediately after suspend/warm-resume. */
static void ramfx_power_maintenance_tick(int resumed)
{
    static unsigned hs_phase, hs_failures, cl_phase, cl_failures;
    if (resumed || raw_maintenance_due(&hs_phase, hs_failures, 15u, hs_failures >= 8 ? 15u : 3u)) {
        if (ramfx_hs200m_sync()) {
            if (hs_failures)
                MENU_LOG("FX30_RAMFX_HS200M resync_ok failures=%u\n", hs_failures);
            hs_failures = 0;
        } else {
            if (!hs_failures)
                MENU_LOG("FX30_RAMFX_HS200M resync_pending\n");
            ++hs_failures;
        }
    }
    if (ramfx_cl_current() == 0 && !cl_failures)
        return;
    if (resumed || raw_maintenance_due(&cl_phase, cl_failures, 31u, cl_failures >= 8 ? 31u : 7u)) {
        int rc = ramfx_cl_sync();
        if (!rc) {
            if (cl_failures)
                MENU_LOG("FX30_RAMFX_CL resync_ok failures=%u\n", cl_failures);
            cl_failures = 0;
        } else {
            if (!cl_failures)
                MENU_LOG("FX30_RAMFX_CL resync_pending rc=%d\n", rc);
            ++cl_failures;
        }
    }
}

static void *raw_adc_watchdog_main(void *unused)
{
    (void)unused;
    long long boot_tick = raw_adc_boot_ms();
    unsigned phase = 0, failures = 0, last_mode = 0;
    int have_mode = 0, stock_verified = 0;
    for (;;) {
        usleep(250000);
        int resumed = raw_adc_boot_jump(&boot_tick);
        ramfx_power_maintenance_tick(resumed);
        unsigned mask = failures >= 8 ? 15u : 3u;
        if (!resumed && (++phase & mask)) continue;
        if (!ramfx_raw_available(app_base)) {
            have_mode = 0;
            continue;
        }
        unsigned mode = ramfx_raw_adc_mode(app_base);
        /* Stock is the power-on CP state, so it only needs verification when
         * entered or after a failed attempt.  A000 is the non-stock state and
         * must be re-verified because a warm power cycle can erase it. */
        if (!resumed && have_mode && mode == last_mode &&
            mode != 4 && stock_verified)
            continue;
        /* Both mode 3 and mode 4 are idempotent: correct CP bytes are only
         * read back; missing stock/A000 selector bytes are re-applied here. */
        int rc = ramfx_adc14_change(mode);
        if (rc == 1) {
            if (failures)
                MENU_LOG("FX30_RAMFX_ADC14 resync_ok mode=%u failures=%u\n", mode, failures);
            failures = 0;
            have_mode = 1;
            last_mode = mode;
            stock_verified = mode == 3;
        } else {
            if (!failures)
                MENU_LOG("FX30_RAMFX_ADC14 resync_pending mode=%u rc=%d\n", mode, rc);
            ++failures;
        }
    }
    return NULL;
}
/* END raw adc watchdog */
#endif

void ramfx_start_raw_adc_watchdog(void)
{
#ifdef RAMFX_RAW_ADC_WATCHDOG
    static int started;
    if (__atomic_exchange_n(&started, 1, __ATOMIC_ACQ_REL)) return;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, raw_adc_watchdog_main, NULL);
    if (!rc) rc = pthread_detach(thread);
    if (!rc) {
        MENU_LOG("FX30_RAMFX_ADC14 watchdog=started\n");
        return;
    }
    __atomic_store_n(&started, 0, __ATOMIC_RELEASE);
    MENU_LOG("FX30_RAMFX_ADC14 watchdog=thread_failed rc=%d\n", rc);
#endif
}
_Alignas(8) unsigned char action_rows[SLOT_COUNT][0xa0];
_Alignas(8) unsigned char paint_rows[SLOT_COUNT][0xa0];
uintptr_t list_vtable[0xb8 / sizeof(uintptr_t)];
uintptr_t view_vtable[9];
uintptr_t settings_vtable[0x930 / sizeof(uintptr_t)];
_Alignas(8) unsigned char pages[0x407 * 0x58];
char action_text[SLOT_COUNT][32];
static _Thread_local int rendering_actions;
static _Thread_local int building_list;
int cur_level;
unsigned quality_profile;
struct ramfx_record_state rec_start;
unsigned rec_items[SLOT_COUNT], rec_count, rec_next_format;
#ifdef RAMFX_DIAGNOSTICS
char last_error[32] = "No Errors";
#ifdef RAMFX_LOOK_CHECK
char check_result[32] = "Check Looks";
unsigned look_names, look_help;
#endif
#endif
unsigned selected_slot;

/* Resolution -> Codec -> Frame Rate reuses rec_items. Keep each caller's
   options as well as its focused row so cancel really returns one level. */
struct level_frame history[LEVEL_COUNT];
unsigned depth;

unsigned rows_at(int level)
{
    if (level == LV_REC_RES || level == LV_REC_CODEC || level == LV_REC_RATE) return rec_count;
    return level == LV_QUALITY ? ramfx_quality_count(quality_profile) : level_count[level];
}
static uint32_t last_refresh_flags;
static int have_refresh_flags;

extern const char *ramfx_og4_issue(void);
extern int ramfx_og4_init(uintptr_t);
#ifdef RAMFX_QEMU_PLAYBACK
extern int ramfx_probe_playback(int requested);
extern const char *ramfx_og_playback_detail(void);
int playback_state = -1;
int playback_uncertain;
#endif



int our_group(void)
{
    return *group_id() == PREVIEW_GID;
}

static void select_row(uint32_t slot)
{
    *list_row_id() = FIRST_GID + slot;
    *confirm_row_id() = FIRST_GID + slot;
}

void focus_row(void *ctrl, uint32_t slot)
{
    /* Stock event dispatch uses this same GID-to-position helper. Repaint and
       the two published GIDs alone do not move the controller's cursor. */
    original_focus((unsigned char *)ctrl + 0x10f60, FIRST_GID + slot);
    select_row(slot);
}

static uint32_t raw_available(void) { return ramfx_raw_available(app_base); }
static uint32_t burst_available(void) { return ramfx_burst_available(app_base); }
static uint32_t quality_available(void) { return ramfx_quality_current(app_base) != 0; }

extern int ramfx_og57_selected(void);
#ifdef RAMFX_QEMU_PLAYBACK
#ifdef RAMFX_PB_EXACT
/* 4K OG always pairs with PB; 50p stability is intentionally not gated.
   5.7K never pairs: playback is hard-blocked while og57 is active, so PB
   would only perturb av-cam memory for zero benefit. */
int playback_matches(int is57)
{
    return !playback_uncertain && (is57 ? playback_state<=0 : playback_state==1);
}
#endif
static int playback_compatible(void)
{
    int mode=ramfx_og_mode();
    /* -3 means the latched profile is prepared before switching to Movie.
       Do not replace that profile: libmpr validates only its own OG size. */
    return (mode==RAMFX_OG_S4K || mode==-3) && !ramfx_og57_selected();
}

const char *set_og_playback(int enabled)
{
    if (enabled && !playback_compatible()) return "Check OG Mode";
#ifdef RAMFX_PB_EXACT
    const int target = enabled ? 2 : 0;
#else
    const int target = enabled;
#endif
    int state = ramfx_probe_playback(target);
#ifdef RAMFX_PB_EXACT
    /* The probe refuses direct 0 <-> 2 changes and returns the current
       state. Only cross through decoder-only mode when actually needed. */
    if (state == 2 - target) {
        state = ramfx_probe_playback(1);
        if (state == 1) state = ramfx_probe_playback(target);
        else if (state >= 0) {
            playback_uncertain = 1;
            playback_state = -1;
            return "Playback state mismatch";
        }
    }
#endif
    playback_state = state == target ? enabled : -1;
    playback_uncertain = state != target;
    if (state < 0) return ramfx_og_playback_detail();
    return state == target ? NULL : "Playback state mismatch";
}
#endif

static uint32_t always_available(void)
{
    return 1;
}

/* Per-slot level-aware visibility predicates: a row is visible exactly when its
   slot is populated in the current level.  Distinct trampolines because the
   stock predicate ABI carries no row context. */
/* Let stock constructors enumerate the full physical list. Runtime
   visibility still follows the selected level, not the opening CAT page. */
static uint32_t slot_visible(uint32_t slot)
{
    return slot < (building_list ? SLOT_COUNT : rows_at(cur_level));
}
static uint32_t slot_visible_0(void) { return slot_visible(0); }
static uint32_t slot_visible_1(void) { return slot_visible(1); }
static uint32_t slot_visible_2(void) { return slot_visible(2); }
static uint32_t slot_visible_3(void) { return slot_visible(3); }
static uint32_t slot_visible_4(void) { return slot_visible(4); }
static uint32_t slot_visible_5(void) { return slot_visible(5); }
const uintptr_t slot_visibility[SLOT_COUNT] = {
    (uintptr_t)slot_visible_0, (uintptr_t)slot_visible_1, (uintptr_t)slot_visible_2,
    (uintptr_t)slot_visible_3, (uintptr_t)slot_visible_4, (uintptr_t)slot_visible_5,
};

static uintptr_t availability(uint8_t which)
{
    if (which == AV_QUALITY) return (uintptr_t)quality_available;
    return which == AV_RAW ? (uintptr_t)raw_available :
           which == AV_BURST ? (uintptr_t)burst_available : (uintptr_t)always_available;
}

/* Refresh the per-level variable parts of one slot: the availability predicate
   in the paint copy and the label snapshot.  Everything else in row memory is
   positional-invariant and initialized once at install time. */
void write_slot(uint32_t slot)
{
    const struct rowdef *r = &level_rows[cur_level][slot];
    uintptr_t avail = availability(r->avail);
    memcpy(paint_rows[slot] + 0x50, &avail, sizeof(avail));
}

const void *presentation_setting(void *model, uint32_t gid)
{
    uint32_t row = gid - FIRST_GID;
    if (rendering_actions && row < SLOT_COUNT && our_group())
        return paint_rows[row];
    return original_setting(model, gid);
}

void refresh_list(void *view, uint32_t flags)
{
    int previous = rendering_actions;
    last_refresh_flags = flags;
    have_refresh_flags = 1;
    rendering_actions = our_group();
    original_refresh(view, flags);
    rendering_actions = previous;
}

void force_repaint(void)
{
    if (!view_owner || !original_refresh)
        return;
    MENU_LOG("FX30_RAMFX_LIST REFRESH flags=%#x\n",
            have_refresh_flags ? last_refresh_flags : 0);
    refresh_list(view_owner, have_refresh_flags ? last_refresh_flags : 0);
}

int playback_record_ok(const struct ramfx_record_state *v, int is57)
{
    return ramfx_og_rate_ok(v->region, v->rate, is57);
}

/* Read-only policy shared by display and confirmation. */
const char *mode_block(unsigned slot, int og, int os,
                              const struct ramfx_record_state *v)
{
    if (os < 0) return "Restart Required";
    if (!slot) return NULL;
    if (og == -2) return "Restart Required";
    if (!v) return "Read Failed";
#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
    if (og==-3 && (slot==1 || slot==2)) og=RAMFX_OG_STOCK;
#endif
    if ((og != RAMFX_OG_STOCK && og != -3) || os) return "Use Standard";
    if (slot == 1 || slot == 2) {
        if (slot == 1 && v->format != 6 && v->format != 7 && v->format != 10) {
            static char og_fmt[24];
            snprintf(og_fmt, sizeof og_fmt, "OG: fmt %u not 4K", v->format);
            return og_fmt;
        }
        if (!playback_record_ok(v,slot==2)) return "Check Frame Rate";
        return NULL;
    }
#ifdef RAMFX_HD_OS
    if (slot == 3) {
        if (v->format != 8) return "Use XAVC-S-HD";
        if (v->region > 1) return "Check Region";
        if (!ramfx_hd_os_rate_ok(v->region, v->rate)) return "Check HD Rate";
        return NULL;
    }
#endif
    return "Unsupported";
}

int mode_slot(int og, int os)
{
    if (os < 0 || og < 0 || (os && og)) return -1;
    if (os) return 3;
    if (og == RAMFX_OG_57K) return 2;
    return og == RAMFX_OG_S4K ? 1 : og == RAMFX_OG_STOCK ? 0 : -1;
}

#ifdef RAMFX_DIAGNOSTICS
#endif
extern int ramfx_sensor_snapshot(unsigned char out[7]);
void show_level(void *ctrl, int level, uint32_t slot, const char *why)
{
    cur_level = level;
    for (uint32_t i = 0; i < SLOT_COUNT; ++i)
        if (i < rows_at(level))
            write_slot(i);
    snapshot_labels();
    if (rows_at(level))
        focus_row(ctrl, slot < rows_at(level) ? slot : selected_slot);
    MENU_LOG("FX30_RAMFX_LIST LEVEL=%d why=%s count=%u\n",
            level, why, rows_at(level));
    force_repaint();
}

struct level_frame capture_level(uint32_t slot)
{
    struct level_frame frame = { .level = cur_level, .slot = slot,
                                 .count = rec_count, .format = rec_next_format };
    memcpy(frame.items, rec_items, sizeof(rec_items));
    return frame;
}

void open_level(void *ctrl, const struct level_frame *caller,
                       int level, const char *why)
{
    if (depth >= LEVEL_COUNT)
        return;
    history[depth++] = *caller;
    show_level(ctrl, level, SLOT_COUNT, why);
}

void restore_level(void *ctrl, const char *why)
{
    const struct level_frame *frame = &history[--depth];
    rec_count = frame->count;
    rec_next_format = frame->format;
    memcpy(rec_items, frame->items, sizeof(rec_items));
    show_level(ctrl, frame->level, frame->slot, why);
}

void list_leave(void *ctrl, void *event)
{
    original_leave(ctrl, event);
    if (ctrl == list_owner) {
        list_owner = NULL;
        view_owner = NULL;
        MENU_LOG("FX30_RAMFX_LIST RETURN phase=leave\n");
    }
}

void *list_ctrl(void *buf, void *a, void *b, void *c, uint32_t flags)
{
    int ours = our_group();
    if (ours) {
        depth = 0;
        list_closing = 0;
        cur_level = LV_CAT;
        for (uint32_t i = 0; i < SLOT_COUNT; ++i)
            if (i < level_count[LV_CAT])
                write_slot(i);
        snapshot_labels();
        select_row(0);
        MENU_LOG("FX30_RAMFX_LIST ENTER group=%#x row=%#x screen=%#x\n",
                PREVIEW_GID, FIRST_GID, LIST_SCREEN);
    }
    int previous_build = building_list;
    if (ours)
        building_list = 1;
    void *result = original_ctrl(buf, a, b, c, flags);
    building_list = previous_build;
    if (ours && result) {
        if (*(uintptr_t *)result == app_base + 0x45cd678) {
            list_owner = result;
            *(uintptr_t **)result = list_vtable + 2;
        } else
            MENU_LOG("FX30_RAMFX_LIST warning=unexpected_vtable\n");
    }
    if (ours)
        MENU_LOG("FX30_RAMFX_LIST CTRL_%s\n", result ? "READY" : "NULL");
    return result;
}

void *list_view(void *buf, void *a, void *b, uint32_t pool, uint32_t screen)
{
    if (!our_group())
        return original_view(buf, a, b, pool, screen);
    snapshot_labels();
    int previous = rendering_actions;
    rendering_actions = 1;
    int previous_build = building_list;
    building_list = 1;
    void *result = original_view(buf, a, b, pool, screen);
    building_list = previous_build;
    rendering_actions = previous;
    if (result && *(uintptr_t *)result == app_base + 0x440c928) {
        *(uintptr_t **)result = view_vtable + 2;
        view_owner = result;
    }
    if (result && view_owner == result)
        force_repaint();
    MENU_LOG("FX30_RAMFX_LIST VIEW_%s\n", result ? "READY" : "NULL");
    return result;
}

static void close_list(void *ctrl)
{
    unsigned char *object = ctrl;
    void *manager = *(void **)(object + 0x10f50);
    if (!manager || list_closing)
        return;
    /* Same manager/handle ABI as the stock close path at 0x25d5c18. */
    close_fn *vtable = *(close_fn **)manager;
    if (vtable && vtable[4]) {
        list_closing = 1;
        MENU_LOG("FX30_RAMFX_LIST RETURN phase=request\n");
        vtable[4](manager, object + 0x10f48);
    }
}

static uint32_t back(void *ctrl, void *event, event_fn fallback, const char *why)
{
    if (ctrl != list_owner || !our_group())
        return fallback(ctrl, event);
    if (!list_closing) {
        if (depth)
            restore_level(ctrl, why);
        else
            close_list(ctrl);
    }
    return 1;
}

uint32_t shortcut(void *ctrl, void *event)
{
    return back(ctrl, event, original_shortcut, "shortcut");
}

uint32_t shortcut2(void *ctrl, void *event)
{
    return back(ctrl, event, original_shortcut2, "shortcut2");
}

uint32_t event_diag(void *ctrl, void *event)
{
    if (ctrl == list_owner)
        MENU_LOG("FX30_RAMFX_LIST EVENT type=%#x\n",
                event ? *(const uint32_t *)event : 0);
    return original_event(ctrl, event);
}
#else
__attribute__((visibility("default"))) void *dlsym(void *handle, const char *name)
{
    /* Keep the existing QEMU loader/device adapter in the chain. */
    lookup_fn libc_lookup = (lookup_fn)dlvsym(RTLD_NEXT, "dlsym", "GLIBC_2.17");
    if (!libc_lookup)
        return NULL;
    lookup_fn next = (lookup_fn)libc_lookup(RTLD_NEXT, "dlsym");
    if (!next)
        next = libc_lookup;
    void *result = next(handle, name);
    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf") ||
        strcmp(name, "Application_System_Init"))
        return result;

    void *native = libc_lookup(handle, name);
    Dl_info info;
    if (native && dladdr(native, &info) && info.dli_fbase &&
        (uintptr_t)native - (uintptr_t)info.dli_fbase == 0x16ef760 &&
        !__atomic_exchange_n(&attempted, 1, __ATOMIC_ACQ_REL)) {
#ifdef RAMFX_LATE_INSTALL
        (void)start_late_install((uintptr_t)info.dli_fbase, libc_lookup, handle);
#else
        const char *why = install((uintptr_t)info.dli_fbase, libc_lookup, handle);
        MENU_LOG("FX30_RAMFX_MENU %s reason=%s gid=0x4b7 submenu=%s\n",
                why ? "REJECTED" : "PUBLISHED", why ? why : "none",
#ifdef RAMFX_SUBMENU
                "actions"
#else
                "disabled"
#endif
        );
#endif
    }
    return result;
}
#endif



