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

#define LABEL_RID 0x02fffd00u
#define EMPTY_RID 0x02fffd01u
#define ACTION_RID 0x02fffd02u
#define PREVIEW_GID 0x4b7u
#define LIST_SCREEN 0x276u
#define SCREEN_NONE 0x407u

typedef void *(*lookup_fn)(void *, const char *);
typedef void (*text_rid_fn)(void *, uint32_t);
typedef void (*text_cstr_fn)(void *, const char *);

static text_rid_fn original_rid;
static text_cstr_fn original_cstr;
#ifdef RAMFX_SUBMENU
#include "../features.h"
#include "../raw/raw-target.h"
#define FIRST_GID 0x1fcu
#define STATE_COUNT 0x4b8u
/* Two-level pseudo-nested design (ramfx/menu-next-plan.md), positional slots:
   exactly SLOT_COUNT rows are enumerated at all times; every level transition
   rewrites the per-slot contents but keeps the physical count fixed.  Because slots sit
   at stock positions 0..SLOT_COUNT-1, the stock-rid cursor-resolution thread
   (which bypasses the paint substitution via a thread-local) always resolves
   text positionally -- the label it finds is whatever the slot currently means,
   which is correct by construction regardless of the logical row. */
enum { LV_CAT, LV_RAW, LV_BURST, LV_LOOKS, LV_RESET, LV_OG, LV_DIAG, LV_QUALITY, LV_REC, LV_REC_RES, LV_REC_CODEC, LV_REC_RATE, LV_VERSION, LV_FAN, LV_FAN_CONFIRM, LV_ADC14, LV_SENSOR, LV_TRACE, LEVEL_COUNT };
enum { ACT_OPEN, ACT_RAW, ACT_BURST, ACT_LOOK, ACT_OG_MODE, ACT_OS_MODE, ACT_QUALITY, ACT_INFO, ACT_REC_PICK, ACT_RESET, ACT_CANCEL, ACT_FAN, ACT_ADC14 };
enum { AV_ALWAYS, AV_RAW, AV_BURST, AV_QUALITY };
#define SLOT_COUNT 6
static const struct rowdef {
    const char *label;
    uint8_t action, value, avail;
} level_rows[LEVEL_COUNT][SLOT_COUNT] = {
    [LV_CAT] = {
        {"Video Mode", ACT_OPEN, LV_OG, AV_ALWAYS},
        {"Recording", ACT_OPEN, LV_REC, AV_ALWAYS},
#ifdef RAMFX_CL_LMAT
        {"Looks", ACT_OPEN, LV_LOOKS, AV_ALWAYS},
#endif
        {"RAW Type", ACT_OPEN, LV_RAW, AV_ALWAYS},
        {"Drive", ACT_OPEN, LV_BURST, AV_ALWAYS},
        {"System", ACT_OPEN, LV_VERSION, AV_ALWAYS},
    },
    [LV_FAN] = {
        {"Auto", ACT_FAN, 0, AV_ALWAYS},
        {"Minimum", ACT_FAN, 1, AV_ALWAYS},
        {"Off in Rec", ACT_FAN, 2, AV_ALWAYS},
        {"Always Off", ACT_OPEN, LV_FAN_CONFIRM, AV_ALWAYS},
    },
    [LV_FAN_CONFIRM] = {
        {"Cancel", ACT_CANCEL, 0, AV_ALWAYS},
        {"Overheat Risk: Confirm", ACT_FAN, 3, AV_ALWAYS},
    },
    [LV_ADC14] = {
#ifdef RAMFX_PARAMS_V5
        {"Read A000 / A100", ACT_INFO, 0, AV_ALWAYS},
        {"A000", ACT_INFO, 1, AV_ALWAYS},
        {"A100", ACT_INFO, 2, AV_ALWAYS},
        {"Param", ACT_INFO, 3, AV_ALWAYS},

#else
        {"Probe CP Mode", ACT_ADC14, 0, AV_ALWAYS},
        {"ADC12 Control 0xa100", ACT_ADC14, 1, AV_ALWAYS},
        {"ADC14 Candidate 0xa000", ACT_ADC14, 2, AV_ALWAYS},

        {"Last Result", ACT_INFO, 0, AV_ALWAYS},
#endif
    },
#ifdef RAMFX_SENSOR_LAB
#ifdef RAMFX_SENSOR_TRACE
    [LV_TRACE] = {
        {"Start Capture 8s", ACT_INFO, 0, AV_ALWAYS},
        {"Stop Capture", ACT_INFO, 1, AV_ALWAYS},
        {"Status", ACT_INFO, 2, AV_ALWAYS},
        {"Transitions", ACT_INFO, 3, AV_ALWAYS},
        {"Shadow", ACT_INFO, 4, AV_ALWAYS},
        {"Reads", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_SENSOR] = {
        {"Capture A", ACT_INFO, 0, AV_ALWAYS},
        {"Capture B", ACT_INFO, 1, AV_ALWAYS},
        {"A: not read", ACT_INFO, 2, AV_ALWAYS},
        {"B: not read", ACT_INFO, 3, AV_ALWAYS},
        {"A data", ACT_INFO, 4, AV_ALWAYS},
        {"B data", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_VERSION] = {
        {"Fan Control", ACT_OPEN, LV_FAN, AV_ALWAYS},
#ifdef RAMFX_ADC14_LAB
#ifdef RAMFX_PARAMS_V6
        {"ADC14 Params V6", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#elif defined(RAMFX_PARAMS_V5)
        {"ADC14 Params V5", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#else
        {"ADC14 Test", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#endif
#ifdef RAMFX_SENSOR_LAB
        {"Sensor Mode", ACT_OPEN, LV_SENSOR, AV_ALWAYS},
#ifdef RAMFX_SENSOR_TRACE
#ifdef RAMFX_WATCH_V8
        {"ADC14 Watch V8 (RO)", ACT_OPEN, LV_TRACE, AV_ALWAYS},
#else
        {"Sensor Trace V9", ACT_OPEN, LV_TRACE, AV_ALWAYS},
#endif
#endif
#endif
#endif
        {"Reset", ACT_OPEN, LV_RESET, AV_ALWAYS},
#ifdef RAMFX_DIAGNOSTICS
        {"Diagnostics", ACT_OPEN, LV_DIAG, AV_ALWAYS},
#endif
    },
#ifdef RAMFX_DIAGNOSTICS
    [LV_DIAG] = {
        {"Last Error", ACT_INFO, 0, AV_ALWAYS},
        {"Look Status", ACT_INFO, 1, AV_ALWAYS},
#ifdef RAMFX_LOOK_CHECK
        {"Check Looks", ACT_INFO, 2, AV_ALWAYS},
#else
        {"Context", ACT_INFO, 2, AV_ALWAYS},
#endif
        {"Start Trace", ACT_INFO, 3, AV_ALWAYS},
        {"State", ACT_INFO, 4, AV_ALWAYS},
        {"Speed", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_RESET] = {
        {"Cancel", ACT_CANCEL, 0, AV_ALWAYS},
        {"Reset Effects", ACT_RESET, 0, AV_ALWAYS},
    },
    [LV_OG] = {
        {"Standard", ACT_OG_MODE, 0, AV_ALWAYS},
        {"4K OG+PB", ACT_OG_MODE, 1, AV_ALWAYS},
        {"5.7K OG", ACT_OG_MODE, 2, AV_ALWAYS},
        {"HD OS", ACT_OS_MODE, 1, AV_ALWAYS},
    },
    [LV_REC] = {
        {"Resolution", ACT_OPEN, LV_REC_RES, AV_ALWAYS},
        {"Codec", ACT_OPEN, LV_REC_CODEC, AV_ALWAYS},
        {"Frame Rate", ACT_OPEN, LV_REC_RATE, AV_ALWAYS},
        {"Bitrate", ACT_OPEN, LV_QUALITY, AV_QUALITY},
        {"TV System", ACT_INFO, 0, AV_ALWAYS},
    },
    [LV_REC_RES] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_REC_CODEC] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_REC_RATE] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_QUALITY] = {
        {"", ACT_QUALITY, 0, AV_ALWAYS},
        {"", ACT_QUALITY, 1, AV_ALWAYS},
        {"", ACT_QUALITY, 2, AV_ALWAYS},
        {"", ACT_QUALITY, 3, AV_ALWAYS},
        {"", ACT_QUALITY, 4, AV_ALWAYS},
    },
    [LV_RAW] = {
        {"Uncompressed", ACT_RAW, 0, AV_RAW},
        {"Lossless", ACT_RAW, 1, AV_RAW},
        {"Compressed", ACT_RAW, 5, AV_RAW},
    },
    [LV_BURST] = {
        {"Single", ACT_BURST, 4, AV_BURST},
        {"Hi+", ACT_BURST, 0, AV_BURST},
        {"Hi", ACT_BURST, 1, AV_BURST},
        {"Mid", ACT_BURST, 2, AV_BURST},
        {"Lo", ACT_BURST, 3, AV_BURST},
    },
    [LV_LOOKS] = {
        {"Original", ACT_LOOK, 0, AV_ALWAYS},
        {"FL2/FL3", ACT_LOOK, 1, AV_ALWAYS},
        {"Fujifilm", ACT_LOOK, 2, AV_ALWAYS},
        {"Leica", ACT_LOOK, 3, AV_ALWAYS},
#ifdef RAMFX_LOOK_SWAP
        {"RB Swap", ACT_LOOK, 4, AV_ALWAYS},
#endif
    },
};
static const uint8_t level_count[LEVEL_COUNT] = {
#ifdef RAMFX_CL_LMAT
    [LV_CAT] = 6,
#else
    [LV_CAT] = 5,
#endif
    [LV_OG] = 4,
#ifdef RAMFX_DIAGNOSTICS
#ifdef RAMFX_SENSOR_LAB
#ifdef RAMFX_SENSOR_TRACE
    [LV_VERSION] = 6, [LV_SENSOR] = 6, [LV_TRACE] = 6,
#else
    [LV_VERSION] = 5, [LV_SENSOR] = 6,
#endif
#else
    [LV_VERSION] = 4,
#endif
    [LV_DIAG] = 6,
#else
    [LV_VERSION] = 2,
#endif
    [LV_FAN] = 4, [LV_FAN_CONFIRM] = 2, [LV_ADC14] = 5, [LV_RESET] = 2,
    [LV_RAW] = 3, [LV_BURST] = 5,
#ifdef RAMFX_LOOK_SWAP
    [LV_LOOKS] = 5,
#else
    [LV_LOOKS] = 4,
#endif
    [LV_REC] = 5
};
/* Stock inline-table rid order at 0x43a8180, used for preimage verification and
   for the positional cursor-resolution mapping in set_text. */
static const uint32_t stock_rids[9] = {
    0x021c62b0, 0x021c6d68, 0x021c647e, 0x021c641b, 0x021c63bb,
    0x021c6522, 0x021c6432, 0x021c6ba1, 0x021c7ae8,
};
_Static_assert(FIRST_GID + SLOT_COUNT <= STATE_COUNT && PREVIEW_GID < STATE_COUNT,
               "RAMFX IDs must fit the stock state table");
static _Alignas(8) unsigned char descriptor[0x50 + SLOT_COUNT * 0x10];
typedef void *(*ctrl_fn)(void *, void *, void *, void *, uint32_t);
typedef void *(*view_fn)(void *, void *, void *, uint32_t, uint32_t);
typedef uint32_t (*event_fn)(void *, void *);
typedef void (*leave_fn)(void *, void *);
typedef uint32_t *(*id_fn)(void);
typedef void (*focus_fn)(void *, uint32_t);
typedef void (*close_fn)(void *, void *);
typedef void (*refresh_fn)(void *, uint32_t);
typedef const void *(*setting_fn)(void *, uint32_t);
static ctrl_fn original_ctrl;
static view_fn original_view;
static event_fn original_confirm, original_shortcut, original_shortcut2, original_event;
static leave_fn original_leave;
static refresh_fn original_refresh;
static setting_fn original_setting;
static id_fn group_id, list_row_id, confirm_row_id;
static focus_fn original_focus;
static void *list_owner;
static int list_closing;
static void *view_owner;
static uintptr_t app_base;
/* Initial/explicit RAW synchronization; the resident watchdog covers warm-resume loss. */
static int sync_raw_adc(int loading)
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

static void ramfx_start_raw_adc_watchdog(void)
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
static _Alignas(8) unsigned char action_rows[SLOT_COUNT][0xa0];
static _Alignas(8) unsigned char paint_rows[SLOT_COUNT][0xa0];
static uintptr_t list_vtable[0xb8 / sizeof(uintptr_t)];
static uintptr_t view_vtable[9];
static uintptr_t settings_vtable[0x930 / sizeof(uintptr_t)];
static _Alignas(8) unsigned char pages[0x407 * 0x58];
static char action_text[SLOT_COUNT][32];
static _Thread_local int rendering_actions;
static _Thread_local int building_list;
static int cur_level;
static unsigned quality_profile;
static struct ramfx_record_state rec_start;
static unsigned rec_items[SLOT_COUNT], rec_count, rec_next_format;
#ifdef RAMFX_DIAGNOSTICS
static char last_error[32] = "No Errors";
#ifdef RAMFX_LOOK_CHECK
static char check_result[32] = "Check Looks";
static unsigned look_names, look_help;
#endif
#endif
static unsigned selected_slot;

/* Resolution -> Codec -> Frame Rate reuses rec_items. Keep each caller's
   options as well as its focused row so cancel really returns one level. */
static struct level_frame {
    int level;
    uint32_t slot;
    unsigned count, format, items[SLOT_COUNT];
} history[LEVEL_COUNT];
static unsigned depth;

static unsigned rows_at(int level)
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
static int playback_state = -1;
static int playback_uncertain;
#endif



static int our_group(void)
{
    return *group_id() == PREVIEW_GID;
}

static void select_row(uint32_t slot)
{
    *list_row_id() = FIRST_GID + slot;
    *confirm_row_id() = FIRST_GID + slot;
}

static void focus_row(void *ctrl, uint32_t slot)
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
/* 4K OG always pairs with PB; 50p stability is intentionally not gated. */
static int playback_matches(int is57)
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

static const char *set_og_playback(int enabled)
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
static const uintptr_t slot_visibility[SLOT_COUNT] = {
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
static void write_slot(uint32_t slot)
{
    const struct rowdef *r = &level_rows[cur_level][slot];
    uintptr_t avail = availability(r->avail);
    memcpy(paint_rows[slot] + 0x50, &avail, sizeof(avail));
}

static const void *presentation_setting(void *model, uint32_t gid)
{
    uint32_t row = gid - FIRST_GID;
    if (rendering_actions && row < SLOT_COUNT && our_group())
        return paint_rows[row];
    return original_setting(model, gid);
}

static void refresh_list(void *view, uint32_t flags)
{
    int previous = rendering_actions;
    last_refresh_flags = flags;
    have_refresh_flags = 1;
    rendering_actions = our_group();
    original_refresh(view, flags);
    rendering_actions = previous;
}

static void force_repaint(void)
{
    if (!view_owner || !original_refresh)
        return;
    MENU_LOG("FX30_RAMFX_LIST REFRESH flags=%#x\n",
            have_refresh_flags ? last_refresh_flags : 0);
    refresh_list(view_owner, have_refresh_flags ? last_refresh_flags : 0);
}

static int playback_record_ok(const struct ramfx_record_state *v, int is57)
{
    return ramfx_og_rate_ok(v->region, v->rate, is57);
}

/* Read-only policy shared by display and confirmation. */
static const char *mode_block(unsigned slot, int og, int os,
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

static int mode_slot(int og, int os)
{
    if (os < 0 || og < 0 || (os && og)) return -1;
    if (os) return 3;
    if (og == RAMFX_OG_57K) return 2;
    return og == RAMFX_OG_S4K ? 1 : og == RAMFX_OG_STOCK ? 0 : -1;
}

#ifdef RAMFX_DIAGNOSTICS
#include "../capture/playback/pb-monitor.inc"
#endif
#ifdef RAMFX_SENSOR_LAB
extern int ramfx_sensor_snapshot(unsigned char out[7]);
static char sensor_labels[4][32];
static void capture_sensor(unsigned n)
{
    unsigned char v[7] = {0};
    int rc = ramfx_sensor_snapshot(v);
    const char *state = rc == 11 ? "A000-like" : rc == 12 ? "A100-like" :
        rc == 0 ? "Other" : rc == -2 ? "Read failed" : rc == -3 ? "Guard mismatch" :
        rc == -4 ? "Unstable" : "Setup failed";
    snprintf(sensor_labels[n], 32, "%c: Shadow %s", 'A'+n, state);
    char *raw = sensor_labels[n+2];
    if (rc < 0) snprintf(raw, 32, "%c: no data", 'A'+n);
    else snprintf(raw, 32, "%c: %02X %02X %02X %02X %02X %02X %02X", 'A'+n,
                  v[0],v[1],v[2],v[3],v[4],v[5],v[6]);
}
#endif
#ifdef RAMFX_SENSOR_TRACE
extern void ramfx_trace_menu(int, char [4][32]);
extern int ramfx_trace_busy(void);
static char trace_labels[4][32];
#ifdef RAMFX_PARAMS_V5
#ifdef RAMFX_PARAMS_V6
extern void ramfx_param_next(char [4][32]);
#endif
extern void ramfx_param_snapshot(char [4][32]);
static char param_labels[4][32]={"A000: not read","A100: not read","","Table only / read only"};
#endif
#endif
static void snapshot_labels(void)
{
#ifdef RAMFX_SENSOR_TRACE
    if (cur_level == LV_TRACE) ramfx_trace_menu(-1, trace_labels);
#endif
    unsigned fan = (cur_level == LV_VERSION || cur_level == LV_FAN) ? ramfx_fan_get(app_base) : 4;
    int video = cur_level == LV_OG || cur_level == LV_CAT || cur_level == LV_REC;
    int og = video ? ramfx_og_mode() : 0, os = video ? ramfx_os_state() : 0;
    int mode = mode_slot(og, os);
    if (og == -3 && !os) mode = ramfx_og57_selected() ? 2 : 1;
    struct ramfx_record_state current;
    int valid = video && ramfx_record_read(app_base, &current);
    selected_slot = 0;
    for (uint32_t i = 0; i < SLOT_COUNT; ++i) {
        if (i >= rows_at(cur_level)) {
            action_text[i][0] = 0;
            continue;
        }
        const struct rowdef *r = &level_rows[cur_level][i];
        int active = 0;
        const char *label = r->label;
#ifdef RAMFX_SENSOR_TRACE
        if (cur_level == LV_TRACE && i >= 2) label = trace_labels[i-2];
#endif
#ifdef RAMFX_SENSOR_LAB
        if (cur_level == LV_SENSOR && i >= 2 && sensor_labels[i-2][0])
            label = sensor_labels[i-2];
#endif
#ifdef RAMFX_PARAMS_V5
        if (cur_level == LV_ADC14 && r->action == ACT_INFO && i >= 1 && i <= 4) label = param_labels[i-1];
#else
        if (cur_level == LV_ADC14 && r->action == ACT_INFO)
            label = ramfx_adc14_status();
#endif
        char rec_label[32];
#ifdef RAMFX_SELECT_V7
        if (cur_level == LV_TRACE && i == 0) {
#ifdef RAMFX_WATCH_V8
            snprintf(rec_label,sizeof(rec_label),"Watch 15s Target:%s",ramfx_raw_target(app_base));
#else
            snprintf(rec_label,sizeof(rec_label),"Start 8s Target: %s",ramfx_raw_target(app_base));
#endif
            label = rec_label;
        }
#endif
        if (cur_level == LV_CAT) {
            if (r->value == LV_OG)
                snprintf(rec_label,sizeof(rec_label),"Video Mode: %s", mode < 0 ? "Check" :
                         mode == 2 ? "5.7K OG" : mode == 1 ? "4K OG" : mode == 3 ? "OS" : "Standard");
            else if (r->value == LV_REC)
                snprintf(rec_label,sizeof(rec_label),"Recording: %s",valid ? ramfx_record_rate_label(current.rate) : "--");
            else if (r->value == LV_RAW || r->value == LV_BURST || r->value == LV_LOOKS) {
                const char *value = "--";
                for (unsigned j=0; j<level_count[r->value]; ++j) {
                    const struct rowdef *opt = &level_rows[r->value][j];
                    if (r->value == LV_RAW ? ramfx_raw_selected(app_base,opt->value) :
                        r->value == LV_BURST ? ramfx_burst_selected(app_base,opt->value) :
                        ramfx_cl_current() == opt->value) { value=opt->action==ACT_RAW && !opt->value ? "Uncompressed" : opt->label; break; }
                }
                snprintf(rec_label,sizeof(rec_label),"%s: %.17s",label,value);
            } else snprintf(rec_label,sizeof(rec_label),"%s",label);
            label=rec_label;
        } else if (cur_level == LV_VERSION && r->action == ACT_OPEN && r->value == LV_FAN) {
            snprintf(rec_label,sizeof(rec_label),"Fan Control: %s",fan < 4 ? level_rows[LV_FAN][fan].label : "--");
            label = rec_label;
        } else if (cur_level == LV_FAN) {
            active = fan == i;
#ifdef RAMFX_DIAGNOSTICS
        } else if (cur_level == LV_DIAG) {
            label = i ? ramfx_cl_failure() : last_error;
#ifdef RAMFX_LOOK_CHECK
            if (i==2) label=check_result;
            if (i==0) {
                snprintf(rec_label,sizeof rec_label,"Names %X Help %X",
                         __atomic_load_n(&look_names,__ATOMIC_RELAXED),
                         __atomic_load_n(&look_help,__ATOMIC_RELAXED));
                label=rec_label;
            }
#else
            if (i==2) {
                struct ramfx_record_state state;
                int current_mode=ramfx_og_mode();
                label="Check OG Mode";
                if ((current_mode==-3 || current_mode==RAMFX_OG_57K || current_mode==RAMFX_OG_S4K) &&
                    ramfx_record_read(app_base,&state) && playback_record_ok(&state,ramfx_og57_selected())) {
                    snprintf(rec_label,sizeof(rec_label),"%s OG %s",ramfx_og57_selected()?"5.7K":"4K",
                             ramfx_record_rate_label(state.rate));
                    label=rec_label;
                }
            }
#endif
#endif
        } else if (cur_level == LV_REC) {
            if (!valid) label="Read Failed";
            else if (r->action == ACT_INFO) label=current.region ? "TV System: PAL" : "TV System: NTSC";
            else if (r->value == LV_REC_RES) {
                unsigned res=ramfx_record_resolution(current.format);
                label=mode==2 ? "Resolution: 5.7K" : res==0 ? "Resolution: HD" :
                      res==1 ? "Resolution: 4K" : "Resolution: DCI";
            } else if (r->value == LV_REC_CODEC) {
                label=current.format==6 ? "Codec: XAVC HS" : current.format<=8 ? "Codec: XAVC S" : "Codec: XAVC S-I";
            } else if (r->value == LV_REC_RATE) {
                snprintf(rec_label,sizeof(rec_label),"Frame Rate: %s",ramfx_record_rate_label(current.rate));
                label=rec_label;
            }
        } else if (r->action==ACT_QUALITY) {
            label=ramfx_quality_label(quality_profile,r->value);
            active=ramfx_quality_selected(app_base,quality_profile,r->value);
        } else if (r->action==ACT_REC_PICK) {
            unsigned val=rec_items[i];
            if (cur_level==LV_REC_RES) {
                label=ramfx_record_resolution_label(val);
                active=ramfx_record_resolution(rec_start.format)==val;
            } else if (cur_level==LV_REC_CODEC) {
                label=val==11 ? "XAVC S-I DCI" : ramfx_record_format_label(val);
                active=rec_start.format==val;
            } else {
                label=ramfx_record_rate_label(val);
                active=rec_start.format==rec_next_format && rec_start.rate==val;
            }
        } else if (r->action == ACT_RAW) {
            active = ramfx_raw_selected(app_base, r->value);
#ifdef RAMFX_SELECT_V7
            if (active) {
                snprintf(rec_label,sizeof(rec_label),"%.12s Target:%s",r->label,ramfx_raw_target(app_base));
                label = rec_label;
            }
#endif
        } else if (r->action == ACT_BURST)
            active = ramfx_burst_selected(app_base, r->value);
        else if (r->action == ACT_LOOK)
            active = ramfx_cl_current() == (int)r->value;
        else if (cur_level == LV_OG) {
            active = mode == (int)i;
#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
            if (active && (i==1 || i==2) && !playback_matches(i==2)) {
                active=0;
                label="Restore Standard";
            }
#endif
            if (!active && mode_block(i,og,os,valid ? &current : NULL)) {
                snprintf(rec_label,sizeof(rec_label),"%s -",label);
                label=rec_label;
            }
        }
        if (cur_level==LV_REC && r->value==LV_QUALITY && valid) {
            unsigned profile=ramfx_quality_current(app_base);
            label="Bitrate: --";
            for (unsigned j=0; j<ramfx_quality_count(profile); ++j) {
                if (!ramfx_quality_selected(app_base,profile,j)) continue;
                const char *q=ramfx_quality_label(profile,j);
                snprintf(rec_label,sizeof(rec_label),"Bitrate: %.*s",(int)strcspn(q," "),q);
                label=rec_label;
                break;
            }
        }
        if (active) selected_slot=i;
        snprintf(action_text[i], sizeof(action_text[i]), "%.29s%s",
                 label, active ? " *" : "");
    }
#ifdef RAMFX_DIAGNOSTICS
    if (cur_level==LV_DIAG) pb_trace_labels(action_text);
#endif
}

static void show_level(void *ctrl, int level, uint32_t slot, const char *why)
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

static struct level_frame capture_level(uint32_t slot)
{
    struct level_frame frame = { .level = cur_level, .slot = slot,
                                 .count = rec_count, .format = rec_next_format };
    memcpy(frame.items, rec_items, sizeof(rec_items));
    return frame;
}

static void open_level(void *ctrl, const struct level_frame *caller,
                       int level, const char *why)
{
    if (depth >= LEVEL_COUNT)
        return;
    history[depth++] = *caller;
    show_level(ctrl, level, SLOT_COUNT, why);
}

static void restore_level(void *ctrl, const char *why)
{
    const struct level_frame *frame = &history[--depth];
    rec_count = frame->count;
    rec_next_format = frame->format;
    memcpy(rec_items, frame->items, sizeof(rec_items));
    show_level(ctrl, frame->level, frame->slot, why);
}

static void list_leave(void *ctrl, void *event)
{
    original_leave(ctrl, event);
    if (ctrl == list_owner) {
        list_owner = NULL;
        view_owner = NULL;
        MENU_LOG("FX30_RAMFX_LIST RETURN phase=leave\n");
    }
}

static void *list_ctrl(void *buf, void *a, void *b, void *c, uint32_t flags)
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

static void *list_view(void *buf, void *a, void *b, uint32_t pool, uint32_t screen)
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

static void record_notice(unsigned slot,const char *reason)
{
    MENU_LOG("RAMFX R8: %s\n",reason);
    if (strstr(reason,"cold boot") || strstr(reason,"Cold boot")) reason="Restart Required";
    else if (strstr(reason,"proxy")) reason="Disable Proxy";
    else if (strstr(reason,"Still")) reason="Switch to Still";
    else if (strstr(reason,"Movie")) reason="Switch to Movie";
    else {
        unsigned spaces=0;
        for (const char *c=reason; *c; ++c) spaces+=*c==' ';
        if (spaces>2 || strlen(reason)>29) reason="Check Settings";
    }
#ifdef RAMFX_DIAGNOSTICS
    snprintf(last_error,sizeof(last_error),"%.29s",reason);
#endif
    snprintf(action_text[slot],sizeof(action_text[slot]),"%.29s",reason);
    force_repaint();
}

static void finish_action(void *ctrl, unsigned slot, const char *reason)
{
    if (reason) { snapshot_labels(); record_notice(slot,reason); }
    else if (depth) restore_level(ctrl,"applied");
    else { snapshot_labels(); force_repaint(); }
}

static void record_commit(void *ctrl, unsigned slot, unsigned format, unsigned rate)
{
    const char *reason=ramfx_record_apply(app_base,&rec_start,format,rate);
    if (reason) record_notice(slot,reason);
    else {
        while (depth && history[depth - 1].level != LV_REC)
            --depth;
        if (depth)
            restore_level(ctrl, "record-set");
    }
}

static void record_choose_format(void *ctrl, const struct level_frame *caller, unsigned format)
{
    if (ramfx_record_rate_ok(format,rec_start.region,rec_start.rate)) {
        record_commit(ctrl, caller->slot, format, rec_start.rate);
        return;
    }
    unsigned items[SLOT_COUNT];
    unsigned count = ramfx_record_rates(format, rec_start.region, items);
    if (!count) {
        record_notice(caller->slot, "No Frame Rate");
        return;
    }
    memcpy(rec_items, items, count * sizeof(items[0]));
    rec_count = count;
    rec_next_format = format;
    open_level(ctrl, caller, LV_REC_RATE, "choose-explicit-rate");
}

static const char *reset_look(void)
{
    int current=ramfx_cl_current();
#ifndef RAMFX_LOOK_RECOVERY
    if (!current) return NULL;
#endif
    if (current<0) return "Restart Required";
    int rc=ramfx_cl_select(0);
    current=ramfx_cl_current();
    if (current<0) return "Restart Required";
    return rc || current ? "Look Restore Failed" : NULL;
}

static const char *restore_video(void)
{
    /* Do not partially disable playback if the OG backend needs Still. */
    if (ramfx_og_active()) {
        const uint32_t *mode=((id_fn)(app_base+0x293c9e4u))();
        if (!mode || *mode!=0) return "Switch to Still";
    }
#ifdef RAMFX_QEMU_PLAYBACK
    if (playback_state>0 || playback_uncertain) {
        const char *reason=set_og_playback(0);
        if (reason) return reason;
    }
#endif
    const char *reason=ramfx_og_select_profile(app_base,RAMFX_OG_STOCK);
    if (!reason && ramfx_os_state()) reason=ramfx_os_select_current(app_base,0);
    return reason;
}

#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
static const char *prepare_pair(int is57)
{
    const char *reason=ramfx_og_select_profile(app_base,is57 ? RAMFX_OG_57K : RAMFX_OG_S4K);
    if (reason && strcmp(reason,"OG ready: switch to Movie")) return reason;
    struct ramfx_record_state live;
    if (ramfx_og_mode()!=-3 || !!ramfx_og57_selected()!=is57 ||
        !ramfx_record_read(app_base,&live) || !playback_record_ok(&live,is57))
        return "Check Recording";
    return is57 ? NULL : set_og_playback(1);
}

static const char *select_pair(int is57)
{
    int og=ramfx_og_mode();
    int previous=og==-3 ? !!ramfx_og57_selected() : -1;
    if (playback_uncertain || og==-2) return "Restart Required";
    if (og==-1) return ramfx_og4_issue();
    if (previous==is57 && playback_matches(is57)) return NULL;
    if (og!=RAMFX_OG_STOCK && previous<0) return "Switch to Still";
    struct ramfx_record_state live;
#ifdef RAMFX_OG_MSC_TEST
    if (!is57 && og==RAMFX_OG_STOCK && !ramfx_os_state() && playback_state<=0 &&
        ramfx_record_read(app_base,&live) && live.format==7 && live.region==0 && live.rate==0) {
        extern int ramfx_refresh_sample(void);
        static char sample[32];
        int v=ramfx_refresh_sample();
        if (v<0) {
            switch(v){
            case -2:return "Stock R: DMA-failed";
            case -3:return "Stock R changed";
            case -4:return "Stock R: out-of-range";
            case -5:return "Stock F: DMA-failed";
            case -6:return "Stock F changed";
            case -7:return "Stock L: DMA-failed";
            case -8:return "Stock L changed";
            default:return "Stock session failed";
            }
        }
        snprintf(sample,sizeof sample,"Stock R%u/F%02X/N%u/V%u/L%u",
                 ((unsigned)v>>8)&65535,(unsigned)v&255,((unsigned)v>>24)&3,
                 ((unsigned)v>>26)&3,((unsigned)v>>28)&3);
        return sample;
    }
#endif
    const char *reason=mode_block(is57?2:1,og,ramfx_os_state(),
                                  ramfx_record_read(app_base,&live)?&live:NULL);
    if (reason) return reason;
    if (previous>=0 && (reason=restore_video())) return reason;
    if (previous<0 && playback_state==1) {
        /* Disable a previously confirmed PB pair before changing profiles. */
        if ((reason=set_og_playback(0))) return reason;
    }
    reason=prepare_pair(is57);
    if (!reason) return NULL;
    MENU_LOG("RAMFX_PAIR failed: %s\n",reason);
    if (previous<0 && !ramfx_og_active() && !playback_uncertain && playback_state!=1) return reason;
    if (restore_video()) return "Restore Standard";
    if (previous>=0) {
        if (!prepare_pair(previous)) return "Previous Restored";
        if (restore_video()) return "Restart Required";
    }
    return "Standard Restored";
}
#endif

static uint32_t confirm(void *ctrl, void *event)
{
    if (ctrl != list_owner || !our_group())
        return original_confirm(ctrl, event);
    if (list_closing)
        return 1;
    uint32_t slot = *confirm_row_id() - FIRST_GID;
    if (slot >= rows_at(cur_level)) {
        MENU_LOG("FX30_RAMFX_LIST CONFIRM ignored=stale-slot slot=%u level=%d\n",
                slot, cur_level);
        if (rows_at(cur_level)) {
            focus_row(ctrl, 0);
            force_repaint();
        }
        return 1;
    }
    const struct level_frame caller = capture_level(slot);
    const struct rowdef *r = &level_rows[cur_level][slot];
    MENU_LOG("FX30_RAMFX_LIST CONFIRM slot=%u level=%d action=%u value=%u\n",
            slot, cur_level, r->action, r->value);
#ifdef RAMFX_SENSOR_TRACE
    if (cur_level == LV_TRACE) {
        ramfx_trace_menu((int)slot, trace_labels);
        snapshot_labels();
        force_repaint();
        return 1;
    }
    if (ramfx_trace_busy() && r->action != ACT_OPEN && r->action != ACT_CANCEL) {
        record_notice(slot, "Trace running");
        return 1;
    }
#endif
    switch (r->action) {
    case ACT_INFO:
#ifdef RAMFX_SENSOR_LAB
        if (cur_level == LV_SENSOR) {
            if (slot < 2) capture_sensor(slot);
            snapshot_labels();
            force_repaint();
            return 1;
        }
#endif
        if (cur_level == LV_ADC14) {
#ifdef RAMFX_PARAMS_V5
            if (!slot) ramfx_param_snapshot(param_labels);
#ifdef RAMFX_PARAMS_V6
            else if (slot==4) ramfx_param_next(param_labels);
#endif
#endif
            snapshot_labels();
            force_repaint();
            return 1;
        }
#ifdef RAMFX_LOOK_CHECK
        if (cur_level == LV_DIAG && slot == 2) {
            snprintf(check_result, sizeof check_result, "%s", ramfx_check_looks());
            snapshot_labels();
            force_repaint();
            return 1;
        }
#endif
#ifdef RAMFX_DIAGNOSTICS
        if (cur_level==LV_DIAG && slot>=3) {
            const char *notice=slot==3 ? pb_toggle_trace() : NULL;
            snapshot_labels();
            if (notice) snprintf(action_text[3],sizeof(action_text[3]),"%s",notice);
            force_repaint();
        }
#endif
        return 1;
    case ACT_CANCEL:
        if (depth) restore_level(ctrl,"cancel");
        return 1;
    case ACT_FAN:
        finish_action(ctrl,slot,ramfx_fan_select(app_base,r->value));
        return 1;
    case ACT_ADC14:
        /* Show the synchronous probe result without leaving this level. */
        {
#ifdef RAMFX_ADC14_LAB
            if (r->value) {
                const uint32_t *mode = ((id_fn)(app_base+0x293c9e4u))();
                if (!mode || *mode != 0) {
                    snapshot_labels();
                    record_notice(slot, "Switch to Still");
                    return 1;
                }
            }
#endif
            const char *error = r->value==4 ? (ramfx_adc14_change(4)==1 ? NULL : "A000 patch rejected") : ramfx_adc14_select(r->value);
            snapshot_labels();
            if (r->value && error) record_notice(slot, error);
            force_repaint();
        }
        return 1;
    case ACT_RESET: {
        const char *reason=restore_video();
        if (!reason) reason=ramfx_fan_restore(app_base);
        if (!reason) reason=reset_look();
        /* Native photo preferences belong to the user. */
        finish_action(ctrl,slot,reason);
        return 1;
    }
    case ACT_REC_PICK:
        if ((ramfx_og_mode()!=RAMFX_OG_STOCK && ramfx_og_mode()!=-3) || ramfx_os_state()) {
            record_notice(slot,"Use Standard");
            return 1;
        }
        if (cur_level==LV_REC_RES) {
            unsigned resolution=rec_items[slot];
            unsigned format=ramfx_record_equivalent(rec_start.format,resolution);
            if (format) record_choose_format(ctrl, &caller, format);
            else {
                unsigned items[SLOT_COUNT];
                unsigned count = ramfx_record_formats(resolution, items);
                if (!count) record_notice(slot, "No supported codec");
                else {
                    memcpy(rec_items, items, count * sizeof(items[0]));
                    rec_count = count;
                    open_level(ctrl, &caller, LV_REC_CODEC, "choose-explicit-codec");
                }
            }
        } else if (cur_level==LV_REC_CODEC)
            record_choose_format(ctrl, &caller, rec_items[slot]);
        else
            record_commit(ctrl, slot, rec_next_format, rec_items[slot]);
        return 1;
    case ACT_OPEN:
        if (r->value==LV_REC_RES || r->value==LV_REC_CODEC || r->value==LV_REC_RATE) {
            if ((ramfx_og_mode()!=RAMFX_OG_STOCK && ramfx_og_mode()!=-3) || ramfx_os_state()) {
                record_notice(slot,"Use Standard");
                return 1;
            }
            if (!ramfx_record_read(app_base,&rec_start)) {
                record_notice(slot,"Recording settings unavailable");
                return 1;
            }
            rec_next_format=rec_start.format;
            if (r->value==LV_REC_RES) {
                rec_items[0]=0; rec_items[1]=1; rec_items[2]=2; rec_count=3;
            } else if (r->value==LV_REC_CODEC) {
                rec_count=ramfx_record_formats(ramfx_record_resolution(rec_start.format),rec_items);
            } else {
                rec_count=ramfx_record_rates(rec_start.format,rec_start.region,rec_items);
            }
            if (!rec_count) { record_notice(slot,"No supported choices"); return 1; }
        }
        if (r->value == LV_QUALITY) {
            quality_profile = ramfx_quality_current(app_base);
            if (!quality_profile) {
                snprintf(action_text[slot], sizeof(action_text[slot]), "%s", "Unavailable");
                force_repaint();
                return 1;
            }
        }
        open_level(ctrl, &caller, r->value, "open");
        return 1;
    case ACT_LOOK:
#ifdef RAMFX_LOOK_TONE
        strcpy(check_result,"Check Looks");
#endif
        finish_action(ctrl,slot,
#ifndef RAMFX_LOOK_RECOVERY
                      ramfx_cl_current()==r->value ||
#endif
                      !ramfx_cl_select(r->value)
                      ? NULL : ramfx_cl_current()<0 ? "Restart Required" : "Look Failed");
        return 1;
    case ACT_OG_MODE:
    case ACT_OS_MODE: {
        int og=ramfx_og_mode(), os=ramfx_os_state();
        if (!slot) {
            finish_action(ctrl,slot,restore_video());
            return 1;
        }
#if defined(RAMFX_QEMU_PLAYBACK) && defined(RAMFX_PB_EXACT)
        if (slot==1 || slot==2) {
            if (mode_slot(og,os)==(int)slot && playback_matches(slot==2)) {
                finish_action(ctrl,slot,NULL);
                return 1;
            }
            snprintf(action_text[slot],sizeof(action_text[slot]),"Preparing...");
            force_repaint();
            const char *problem=select_pair(slot==2);
            finish_action(ctrl,slot,problem);
            if (!problem) {
                snprintf(action_text[0],sizeof(action_text[0]),"Switch to Movie");
                force_repaint();
            }
            return 1;
        }
#endif
        if (og==-3 && slot==(ramfx_og57_selected()?2u:1u)) {
            snprintf(action_text[slot],sizeof(action_text[slot]),"Switch to Movie");
            force_repaint();
            return 1;
        }
        if (mode_slot(og,os)==(int)slot) {
            finish_action(ctrl,slot,NULL);
            return 1;
        }
        struct ramfx_record_state live;
        const char *reason=mode_block(slot,og,os,ramfx_record_read(app_base,&live)?&live:NULL);
#ifdef RAMFX_QEMU_PLAYBACK
        if (!reason && (playback_uncertain || playback_state>0)) reason="Restore Standard";
#endif
        if (!reason) {
            if (slot==3) reason=ramfx_os_select_current(app_base,1);
            else reason=ramfx_og_select_profile(app_base,slot==2 ? RAMFX_OG_57K :
                                               slot ? RAMFX_OG_S4K : RAMFX_OG_STOCK);
        }
        if (reason && !strcmp(reason,"OG ready: switch to Movie")) {
            snapshot_labels();

            snprintf(action_text[slot],sizeof(action_text[slot]),"Switch to Movie");
            force_repaint();
        } else finish_action(ctrl,slot,reason);
        return 1;
    }
    case ACT_QUALITY:
        finish_action(ctrl,slot,ramfx_quality_apply(app_base,quality_profile,r->value));
        return 1;
    case ACT_RAW: {
        int raw_ok = ramfx_raw_available(app_base) &&
            (ramfx_raw_selected(app_base,r->value) || ramfx_raw_select(app_base,r->value));
        if (raw_ok) raw_ok = sync_raw_adc(0);
        finish_action(ctrl,slot,raw_ok ? NULL : "RAW/ADC14 Unavailable");
        return 1;
    }
    case ACT_BURST: {
        int burst_ok = ramfx_burst_available(app_base) &&
            (ramfx_burst_selected(app_base,r->value) || ramfx_burst_select(app_base,r->value));
        if (burst_ok) (void)sync_raw_adc(0);
        finish_action(ctrl,slot,burst_ok ? NULL : "Drive Unavailable");
        return 1;
    }
    }
    return 1;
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

static uint32_t shortcut(void *ctrl, void *event)
{
    return back(ctrl, event, original_shortcut, "shortcut");
}

static uint32_t shortcut2(void *ctrl, void *event)
{
    return back(ctrl, event, original_shortcut2, "shortcut2");
}

static uint32_t event_diag(void *ctrl, void *event)
{
    if (ctrl == list_owner)
        MENU_LOG("FX30_RAMFX_LIST EVENT type=%#x\n",
                event ? *(const uint32_t *)event : 0);
    return original_event(ctrl, event);
}
#else
static _Alignas(8) unsigned char descriptor[0x60];
#endif
#ifndef RAMFX_SERVICE
static int attempted;
#endif

#ifdef RAMFX_CL_LMAT
/* FX30 6.01 string_english_f.uxc plain Creative Look labels.
   Glyph resources used for the original slot icons are outside this table. */
static const char *matrix_label(uint32_t rid, int pack)
{
    static const struct {
        uint32_t rid;
        const char *labels[3];
    } names[] = {
        {0x021c770c, {NULL, "Provia", "Leica Classic"}},           /* ST */
        {0x021c69ba, {NULL, "Astia", "Leica Contemporary"}},       /* PT */
        {0x021c6ab8, {NULL, "Velvia", "Leica Eternal"}},            /* VV */
        {0x021c7864, {NULL, "Classic Neg.", "Leica M9 CCD"}},       /* VV2 */
        {0x021c6cb6, {NULL, "Classic Chrome", "Leica Chrome"}},    /* FL */
        {0x021c69c6, {"FL2", "Pro Neg. Hi", "Leica Brass"}},        /* IN */
        {0x021c6b10, {"FL3", "Eterna", "Leica Teal"}},              /* SH */
#ifdef RAMFX_LOOK_TONE
        {0x021c7091, {NULL, "Acros", "Leica Mono HC"}},            /* BW */
#endif
    };
    if (pack < 1 || pack > 3)
        return NULL;

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
#ifdef RAMFX_LOOK_CHECK
        /* FX30 6.01 Creative Look row help IDs, verified with English UXC. */
        static const uint32_t help[] = {
            0x021c752e,0x0204e581,0x021c691b,0x021c774b,0x021c6ca7,0x021c6ef0,0x021c6111,0x0204e587
        };
        if (rid == help[i]) __atomic_fetch_or(&look_help, 1u<<i, __ATOMIC_RELAXED);
        if (rid == names[i].rid) __atomic_fetch_or(&look_names, 1u<<i, __ATOMIC_RELAXED);
#endif
        if (rid == names[i].rid)
            return names[i].labels[pack - 1];
    }
    return NULL;
}
#endif

static void set_text(void *sprite, uint32_t rid)
{
#ifdef RAMFX_SUBMENU
    /* Positional text resolution: our own rids map 1:1 to slots, and the stock
       rids the cursor-resolution thread produces (through the unsubscripted
       stock table, because the paint substitution is thread-local) map back to
       the same slots.  Either way the slot's current label is correct. */
    if (our_group()) {
        for (uint32_t i = 0; i < SLOT_COUNT; ++i)
            if (rid == ACTION_RID + i) {
                original_cstr(sprite, action_text[i][0] ? action_text[i] : "");
                return;
            }
        for (uint32_t i = 0; i < SLOT_COUNT; ++i)
            if (rid == stock_rids[i]) {
                original_cstr(sprite, action_text[i][0] ? action_text[i] : "");
                return;
            }
    }
    switch (rid) {
    case 0x0204e07cu:
    case 0x0204e6d8u:
    case 0x021c7c6cu:
    case 0x021c7c6du:
    case 0x0204e62bu: case 0x021c64f0u:
    case 0x0204e100u: case 0x021c61dcu:
    case 0x0204e39au: case 0x021c6710u:
    case 0x021c79adu: case 0x021c7876u:
    case 0x021c7788u: case 0x021c6b11u:
    case 0x0204e91cu: case 0x021c7923u:
    case 0x0204e919u: case 0x021c6679u:
    case 0x021c6692u: case 0x021c6f88u:
    case 0x021c646cu: case 0x021c6d1fu:
    case 0x021c7b16u: case 0x021c6ec7u:
    case 0x021c7801u: case 0x021c6e03u:
    case 0x021c6291u: case 0x021c675cu:
        if (our_group())
            rid = EMPTY_RID;
        break;
    }
#endif
#ifdef RAMFX_CL_LMAT
    const char *look_label = matrix_label(rid, ramfx_cl_current());
    if (look_label) {
        original_cstr(sprite, look_label);
        return;
    }
#endif
    if (rid == LABEL_RID || rid == EMPTY_RID)
        original_cstr(sprite, rid == LABEL_RID ? "RAMFX" : "");
    else
        original_rid(sprite, rid);
}

static const char *install(uintptr_t base, lookup_fn lookup, void *handle)
{
    static const uint32_t header[] = {0x2f, 0x020061c4, 12, 0};
    static const uintptr_t empty_row[3] = {0};
    static const uint32_t template_prefix[] = {0x021c6446, 0x021c7a02, 0xffffffff, 0x276};
    uint32_t *group = (void *)(base + 0x3d340d0);
    uintptr_t *row = (void *)(base + 0x3d34200);
    uintptr_t *slot = (void *)(base + 0x48123d0 + PREVIEW_GID * 8);
    uintptr_t *text = (void *)(base + 0x47d0d48);
    const unsigned char *stock = (void *)(base + 0x43a86b0);
#ifdef RAMFX_SUBMENU
    uintptr_t *pages_got = (void *)(base + 0x46fa2e8);
    uintptr_t *confirm_got = (void *)(base + 0x4789590);
    uintptr_t *shortcut_got = (void *)(base + 0x478f638);
    uintptr_t *shortcut2_got = (void *)(base + 0x4717d80);
    uintptr_t *setting_got = (void *)(base + 0x470cc70);
    const uintptr_t *vtable = (void *)(base + 0x45cd668);
    const uintptr_t *stock_view_vtable = (void *)(base + 0x440c918);
    const uintptr_t *stock_settings_vtable = (void *)(base + 0x431a878);
    const unsigned char *stock_setting = (void *)(base + 0x43a5f40);
    if (*pages_got != base + 0x3d37850 ||
        *(const uintptr_t *)(*pages_got + LIST_SCREEN * 0x58) != base + 0x20a1f78 ||
        *(const uintptr_t *)(*pages_got + LIST_SCREEN * 0x58 + 8) != base + 0x2005e50 ||
        *confirm_got != base + 0x247892c || *shortcut_got != base + 0x2479028 ||
        *shortcut2_got != base + 0x2478ba0 ||
        *(const uintptr_t *)(base + 0x4701fb0) != (uintptr_t)vtable ||
        *(const uintptr_t *)(base + 0x476f090) != (uintptr_t)stock_view_vtable ||
        *(const uintptr_t *)(base + 0x4728e38) != base + 0x44c58f0 ||
        *setting_got != (uintptr_t)stock_settings_vtable ||
        stock_view_vtable[4] != base + 0x20a2094 ||
        stock_settings_vtable[4] != base + 0x1dbcee0 ||
        vtable[4] != base + 0x2478484 || vtable[5] != base + 0x2477bf8 ||
        /* ldr x2,[x0,#72]; cbz x2,...: GID lookup in the 0x276 list model. */
        *(const uint32_t *)(base + 0x1c95338) != 0xf9402402 ||
        *(const uint32_t *)(base + 0x1c9533c) != 0xb4000102)
        return "list_preimage";
    if (*(const uintptr_t *)(base + 0x471bae8) != base + 0x78a7ee0 ||
        *(const uintptr_t *)(base + 0x4783120) != base + 0x480fe10 ||
        *(const uintptr_t *)(base + 0x480fe10 + FIRST_GID * 8) != (uintptr_t)stock_setting ||
        *(const uintptr_t *)(base + 0x48123d0 + FIRST_GID * 8) ||
        *(const uintptr_t *)(base + 0x43a8180 + 0x58) != (uintptr_t)stock_setting ||
        *(const uint32_t *)(base + 0x43a8180 + 0x50) != FIRST_GID ||
        *(const uint32_t *)stock_setting != stock_rids[0] ||
        *(const uintptr_t *)(stock_setting + 0x38) != base + 0x43bc158 ||
        *(const uint32_t *)(base + 0x43bc15c) != 0x0204e07c ||
        *(const uint32_t *)(base + 0x43bc164) != 0x021c7c6c ||
        *(const uint32_t *)(base + 0x43bc1f4) != 0x0204e6d8 ||
        *(const uint32_t *)(base + 0x43bc1fc) != 0x021c7c6d ||
        *(const uint32_t *)(stock_setting + 0x9c) != 0x4ba)
        return "status_preimage";
    for (size_t i = 0; i < 9; ++i) {
        const uintptr_t *entry = (const void *)(base + 0x43a8180 + 0x50 + i * 0x10);
        uintptr_t setting = *(const uintptr_t *)(base + 0x480fe10 + (FIRST_GID + i) * 8);
        if (entry[0] != FIRST_GID + i || !setting || entry[1] != setting ||
            *(const uint32_t *)setting != stock_rids[i])
            return "action_preimage";
    }
#endif

    if (memcmp(group, header, sizeof(header)) || memcmp(row, empty_row, sizeof(empty_row)))
        return "row_preimage";
    if (*slot || *(const uintptr_t *)(base + 0x47543b0) != base + 0x48123d0)
        return "gid_preimage";
    if (memcmp(stock, template_prefix, sizeof(template_prefix)) ||
        *(const uintptr_t *)(base + 0x4759ad0) != base + 0x3d27e88)
        return "table_preimage";

    const char *rid_name = "_ZN2ux6gfxeng10TextSprite9setStringEj";
    const char *cstr_name = "_ZN2ux6gfxeng10TextSprite9setStringEPKc";
    original_rid = (text_rid_fn)lookup(handle, rid_name);
    original_cstr = (text_cstr_fn)lookup(handle, cstr_name);
    if (!original_rid)
        original_rid = (text_rid_fn)lookup(RTLD_DEFAULT, rid_name);
    if (!original_cstr)
        original_cstr = (text_cstr_fn)lookup(RTLD_DEFAULT, cstr_name);
    if (!original_rid || !original_cstr)
        return "text_symbol";
    if (*text != (uintptr_t)original_rid && *text != base + 0x1591ce0)
        return "text_preimage";

    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0 || (page_size & (page_size - 1)) != 0)
        return "page_size";
    uintptr_t page = (uintptr_t)group & ~(uintptr_t)(page_size - 1);
    if ((uintptr_t)(row + 3) > page + (uintptr_t)page_size)
        return "row_range";
    if (mprotect((void *)page, (size_t)page_size, PROT_READ | PROT_WRITE) != 0)
        return "row_protection";
#ifdef RAMFX_SUBMENU
    const uintptr_t got_pages[] = {
        (uintptr_t)pages_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)confirm_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)shortcut_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)shortcut2_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)setting_got & ~(uintptr_t)(page_size - 1),
    };
    for (size_t i = 0; i < 5; i++) {
        if (mprotect((void *)got_pages[i], page_size, PROT_READ | PROT_WRITE) != 0) {
            while (i)
                mprotect((void *)got_pages[--i], page_size, PROT_READ);
            mprotect((void *)page, page_size, PROT_READ);
            return "list_protection";
        }
    }
#endif

    memcpy(descriptor, stock, 0x50);
    const uint32_t label = LABEL_RID, empty = EMPTY_RID, none = SCREEN_NONE;
#ifdef RAMFX_SUBMENU
    const uint32_t screen = LIST_SCREEN;
#else
    const uint32_t screen = none, count = 0;
#endif
    const uintptr_t null_ptr = 0;
    memcpy(descriptor, &label, sizeof(label));
    memcpy(descriptor + 4, &empty, sizeof(empty));
    memcpy(descriptor + 0xc, &screen, sizeof(screen));
    memcpy(descriptor + 0x30, &null_ptr, sizeof(null_ptr));
    memset(descriptor + 0x39, 1, 9);
#ifndef RAMFX_SUBMENU
    memcpy(descriptor + 0x44, &count, sizeof(count));
#endif

#ifdef RAMFX_SUBMENU
    for (uint32_t i = 0; i < SLOT_COUNT; ++i) {
        unsigned char *action_row = action_rows[i];
        uint32_t rid = ACTION_RID + i, id = FIRST_GID + i;
        const uint32_t wildcard = 0x4ba;
        uintptr_t setting = (uintptr_t)action_row, visible = slot_visibility[i];
        /* Match the stock action-only descriptor shape, not the Wi-Fi option shape. */
        memcpy(action_row, (const void *)(base + 0x43f8590), 0x38);
        memcpy(action_row, &rid, sizeof(rid));
        memcpy(action_row + 0xc, &empty, sizeof(empty));
        memcpy(action_row + 0x14, &wildcard, sizeof(wildcard));
        memcpy(action_row + 0x20, &none, sizeof(none));
        memset(action_row + 0x2b, 1, 9);
        memcpy(action_row + 0x50, &visible, sizeof(visible));
        /* The inline descriptor enumerates the row; the paint lookup supplies availability. */
        memcpy(action_row + 0x9c, stock_setting + 0x9c, sizeof(uint32_t));
        memcpy(descriptor + 0x50 + i * 0x10, &id, sizeof(id));
        memcpy(descriptor + 0x58 + i * 0x10, &setting, sizeof(setting));
        memcpy(paint_rows[i], action_row, sizeof(action_rows[i]));
    }
    cur_level = LV_CAT;
    for (uint32_t i = 0; i < SLOT_COUNT; ++i)
        if (i < level_count[LV_CAT])
            write_slot(i);
    { uint32_t n = SLOT_COUNT; memcpy(descriptor + 0x44, &n, sizeof(n)); }

    memcpy(pages, (const void *)*pages_got, sizeof(pages));
    original_ctrl = (ctrl_fn)(base + 0x2005e50);
    original_view = (view_fn)(base + 0x20a1f78);
    original_confirm = (event_fn)*confirm_got;
    original_shortcut = (event_fn)*shortcut_got;
    original_shortcut2 = (event_fn)*shortcut2_got;
    original_refresh = (refresh_fn)stock_view_vtable[4];
    original_setting = (setting_fn)stock_settings_vtable[4];
    original_leave = (leave_fn)vtable[5];
    original_event = (event_fn)vtable[4];
    original_focus = (focus_fn)(base + 0x1c95338);
    group_id = (id_fn)(base + 0x29338e8);
    list_row_id = (id_fn)(base + 0x2933938);
    confirm_row_id = (id_fn)(base + 0x2933988);
    memcpy(list_vtable, vtable, sizeof(list_vtable));
    list_vtable[5] = (uintptr_t)list_leave;
    list_vtable[4] = (uintptr_t)event_diag;
    memcpy(view_vtable, stock_view_vtable, sizeof(view_vtable));
    view_vtable[4] = (uintptr_t)refresh_list;
    memcpy(settings_vtable, stock_settings_vtable, sizeof(settings_vtable));
    settings_vtable[4] = (uintptr_t)presentation_setting;
    app_base = base;
    const uintptr_t ctrl_hook = (uintptr_t)list_ctrl, view_hook = (uintptr_t)list_view;
    memcpy(pages + LIST_SCREEN * 0x58, &view_hook, sizeof(view_hook));
    memcpy(pages + LIST_SCREEN * 0x58 + 8, &ctrl_hook, sizeof(ctrl_hook));
    *confirm_got = (uintptr_t)confirm;
    *shortcut_got = (uintptr_t)shortcut;
    *shortcut2_got = (uintptr_t)shortcut2;
    *setting_got = (uintptr_t)(settings_vtable);
    *pages_got = (uintptr_t)pages;
    for (size_t i = 0; i < 5; i++)
        if (mprotect((void *)got_pages[i], page_size, PROT_READ) != 0)
            MENU_LOG("FX30_RAMFX_MENU warning=got_protection_restore_failed\n");
#endif
    /* Publish the count only after initializing every RAM descriptor. */
    *text = (uintptr_t)set_text;
    *slot = (uintptr_t)descriptor;
    row[0] = PREVIEW_GID;
    row[2] = (uintptr_t)descriptor;
    __atomic_store_n(&group[2], 13, __ATOMIC_RELEASE);
    if (mprotect((void *)page, (size_t)page_size, PROT_READ) != 0)
        MENU_LOG("FX30_RAMFX_MENU warning=relro_restore_failed\n");
    return NULL;
}

#ifdef RAMFX_SERVICE
/* Service-mode loader: the camera writes this file as /tmp/jiritsu/libJit.so,
 * dlopen()s it once in the service-hosting im.elf process and then dlclose()s
 * its own handle.  The constructor therefore performs a late install directly
 * and keeps one extra handle to itself open.  Without that extra reference the
 * menu callbacks would point at memory the service loader is about to unmap. */
#define RAMFX_SERVICE_RESULT "/tmp_wbshd/readcheck_result.txt"
#define APPFW_INIT_OFFSET 0x16ef760u

static void *service_pin_handle;
static void *service_nodelete_handle;

static int path_is_appfw(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n >= 8 && strcmp(path + n - 8, "appFw.so") == 0;
}

static char *skip_spaces(char *p)
{
    while (*p == ' ')
        p++;
    return p;
}

static char *skip_token(char *p)
{
    while (*p && *p != ' ' && *p != '\n')
        p++;
    return p;
}

static unsigned long long service_hexnum(const char **pp)
{
    unsigned long long value = 0;
    const char *p = *pp;
    for (;;) {
        unsigned digit;
        if (*p >= '0' && *p <= '9')
            digit = (unsigned)(*p - '0');
        else if ((*p | 0x20) >= 'a' && (*p | 0x20) <= 'f')
            digit = (unsigned)((*p | 0x20) - 'a') + 10;
        else
            break;
        value = (value << 4) | digit;
        p++;
    }
    *pp = p;
    return value;
}

static int parse_maps_line(char *line, unsigned long long *start,
                           unsigned long long *end, unsigned long long *offset,
                           char *path, size_t path_size)
{
    const char *p = line;
    *start = service_hexnum(&p);
    if (*p != '-')
        return 0;
    p++;
    *end = service_hexnum(&p);
    p = skip_spaces((char *)p);
    p = skip_spaces(skip_token((char *)p));          /* permissions */
    *offset = service_hexnum(&p);
    p = skip_spaces((char *)p);
    p = skip_spaces(skip_token((char *)p));          /* device */
    p = skip_spaces(skip_token((char *)p));          /* inode */
    if (!*p || *p == '\n')
        return 0;
    size_t n = strcspn(p, "\n");
    if (!n || n >= path_size)
        return 0;
    memcpy(path, p, n);
    path[n] = 0;
    return 1;
}

static int find_appfw_mapping(uintptr_t *base_out, char *path_out, size_t path_size)
{
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps)
        return 0;
    char line[1024];
    int found = 0;
    while (!found && fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, end = 0, offset = 0;
        char path[512] = {0};
        if (parse_maps_line(line, &start, &end, &offset, path, sizeof(path)) &&
            offset == 0 && end > start && path_is_appfw(path)) {
            *base_out = (uintptr_t)start;
            snprintf(path_out, path_size, "%s", path);
            found = 1;
        }
    }
    fclose(maps);
    return found;
}

/* One exclusive RAM result. A partial record must never pass as complete.
 * Later fields override early ones in the loader's last-key-wins parser. */
static int result_fd=-1;
static void checkpoint(const char *msg){
    if(result_fd<0)return;
    size_t left=strlen(msg);
    while(left){
        ssize_t n=write(result_fd,msg,left);
        if(n<=0)return;
        left-=(size_t)n;
        msg+=n;
    }
}

static void write_service_result(const char *outcome, const char *reason,
                                 uintptr_t base, const char *appfw_path,
                                 const char *self_path, const char *pin_state,
                                 int puremem_rc)
{
    const char *process = program_invocation_short_name ? program_invocation_short_name : "unknown";
    char report[2048];
    int len = snprintf(report, sizeof(report),
        "euid %u\n"
        "pid %d\n"
        "process %s\n"
        "self %s\n"
        "appfw %s\n"
        "appfw_base 0x%llx\n"
        "pin %s\n"
        "install %s\n"
        "reason %s\n"
        "puremem %d\n"
        "== done\n",
        (unsigned)geteuid(), (int)getpid(), process,
        self_path ? self_path : "-", appfw_path ? appfw_path : "-",
        (unsigned long long)base, pin_state ? pin_state : "none",
        outcome, reason ? reason : "none", puremem_rc);
    if (len < 0)
        return;
    if ((size_t)len >= sizeof(report))
        len = (int)sizeof(report) - 1;
    int fd = result_fd;
    if (fd >= 0) {
        int done = 0;
        while (done < len) {
            ssize_t n = write(fd, report + done, (size_t)(len - done));
            if (n <= 0)
                break;
            done += (int)n;
        }
        close(fd);
        result_fd=-1;
    }
    MENU_LOG("FX30_RAMFX_SERVICE install=%s reason=%s pin=%s result=%s\n",
            outcome, reason ? reason : "none", pin_state ? pin_state : "none",
            fd >= 0 ? "written" : "not-written");
}

__attribute__((constructor)) static void ramfx_service_constructor(void)
{
    result_fd=open(RAMFX_SERVICE_RESULT,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(result_fd<0)return;
    checkpoint("ramfxmenu 1 for ILME-FX30 6.01\ninstall INCOMPLETE\nreason constructor\n");

    uintptr_t base = 0;
    char appfw_path[512] = {0};
    const char *self_path = NULL;
    const char *pin_state = "none";
    int puremem_rc = -999;

    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf")) {
        write_service_result("REJECTED", "not_imelf", 0, NULL, NULL, pin_state, puremem_rc);
        return;
    }
    checkpoint("reason mapping\n");
    if (!find_appfw_mapping(&base, appfw_path, sizeof(appfw_path))) {
        write_service_result("REJECTED", "appfw_not_mapped", 0, NULL, NULL, pin_state, puremem_rc);
        return;
    }

    checkpoint("reason app_handle\n");
    void *app_handle = dlopen(appfw_path, RTLD_LAZY | RTLD_LOCAL | RTLD_NOLOAD);
    /* Application_System_Init is only the startup-time trigger in the preload
     * design.  In service mode the event has already passed, so the pinned
     * file offset is the anchor; resolving the name is actively wrong here
     * because another preloaded object can provide an earlier interposing
     * symbol.  Verify that the pinned runtime address belongs to the same
     * appFw mapping instead. */
    void *init = (void *)(base + APPFW_INIT_OFFSET);
    Dl_info init_info;
    memset(&init_info, 0, sizeof(init_info));
    if (!dladdr(init, &init_info) || !init_info.dli_fbase ||
        (uintptr_t)init_info.dli_fbase != base) {
        MENU_LOG("FX30_RAMFX_SERVICE_DEBUG init=%p fbase=%p base=0x%lx app=%p path=%s\n",
                init, init_info.dli_fbase, (unsigned long)base, app_handle, appfw_path);
        write_service_result("REJECTED", "appfw_init_preimage", base, appfw_path, NULL,
                             pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }

    Dl_info self_info;
    memset(&self_info, 0, sizeof(self_info));
    if (!dladdr((void *)ramfx_service_constructor, &self_info) || !self_info.dli_fname) {
        write_service_result("REJECTED", "self_path", base, appfw_path, NULL, pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }
    self_path = self_info.dli_fname;

    /* One extra reference is enough for the single dlclose in libJiritsu.  It
     * is taken before install(): if installation is rejected, closing this
     * handle restores the ordinary one-shot lifecycle and nothing remains. */
    checkpoint("reason pin\n");
    service_pin_handle = dlopen(self_path, RTLD_LAZY | RTLD_LOCAL);
    if (!service_pin_handle) {
        write_service_result("REJECTED", "self_pin", base, appfw_path, self_path,
                             pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }
    pin_state = "self-reference";

    void *lookup_handle = app_handle ? app_handle : RTLD_DEFAULT;
    checkpoint("reason install_menu\n");
    const char *why = install(base, dlsym, lookup_handle);
    if (why) {
        dlclose(service_pin_handle);
        service_pin_handle = NULL;
        write_service_result("REJECTED", why, base, appfw_path, self_path, pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }

    /* NODELETE is a second, independent guard for the menu's whole lifetime.
     * The handle is intentionally never closed.  Even if this flags call is
     * not honoured, the extra reference above already survives libJiritsu's
     * one dlclose. */
    checkpoint("reason nodelete\n");
    service_nodelete_handle = dlopen(self_path, RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE);
    if (service_nodelete_handle)
        pin_state = "self-reference+nodelete";

    puremem_rc = ramfx_og4_init(app_base);
#ifndef RAMFX_OG_MSC_TEST
    if (!puremem_rc) {
        (void)sync_raw_adc(1);
        ramfx_start_raw_adc_watchdog();
    }
#endif
    write_service_result("PUBLISHED", puremem_rc ? "profile_failed" : "profile_ready", base, appfw_path, self_path, pin_state, puremem_rc);
    if (app_handle)
        dlclose(app_handle);
}
#else
#ifdef RAMFX_LATE_INSTALL
/* QEMU-only validation of the service-mode timing question: the module is
 * still preloaded, but publication is deliberately delayed until long after
 * Application_System_Init.  If the menu appears from this build, the native
 * menu framework accepts a late-published row; if it does not, a service-mode
 * late install cannot be validated by the ordinary preload evidence. */
#ifndef RAMFX_LATE_INSTALL_SECONDS
#define RAMFX_LATE_INSTALL_SECONDS 20
#endif
struct late_install_request {
    uintptr_t base;
    lookup_fn lookup;
    void *handle;
};

static struct late_install_request late_request;

static void *late_install_main(void *arg)
{
    struct late_install_request *request = arg;
    sleep(RAMFX_LATE_INSTALL_SECONDS);
    const char *why = install(request->base, request->lookup, request->handle);
    MENU_LOG("FX30_RAMFX_MENU %s reason=%s gid=0x4b7 submenu=actions mode=late%d\n",
            why ? "REJECTED" : "PUBLISHED", why ? why : "none", RAMFX_LATE_INSTALL_SECONDS);
    return NULL;
}

static int start_late_install(uintptr_t base, lookup_fn lookup, void *handle)
{
    late_request.base = base;
    late_request.lookup = lookup;
    late_request.handle = handle;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, late_install_main, &late_request);
    if (!rc)
        rc = pthread_detach(thread);
    if (!rc)
        MENU_LOG("FX30_RAMFX_MENU LATE_ARMED seconds=%d\n", RAMFX_LATE_INSTALL_SECONDS);
    else
        MENU_LOG("FX30_RAMFX_MENU REJECTED reason=late_thread rc=%d\n", rc);
    return rc;
}
#endif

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



