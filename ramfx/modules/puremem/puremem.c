/* FX30 6.01 RAMFX pure-memory recording-setting enforcement.
 *
 * AP-side only: native menu table hooks plus a monitor thread.  This module
 * intentionally does not touch CP, sensor, encoder, av-cam, or libmpr state.
 * It is RAM-only and disappears with the im.elf process.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
#endif

extern char *program_invocation_short_name;

enum { VM_STOCK = 0, VM_OG4K = 1 };

/* FX30 6.01 appFw menu/model offsets, pinned to stock appFw.so sha256
 * 72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883. */
#define FX_FMT_PARENT        0x43afa88u
#define FX_FPS_S4K_PARENT    0x43d7398u
#define FX_REC_S4K25_PARENT  0x43f34a0u
#define FX_REC_S4K24_PARENT  0x43e9cb8u
#define FX_PROXY_PARENT      0x43e6078u

#define FX_FMT_GET           0x1de69f4u
#define FX_FMT_SET           0x1e34a58u
#define FX_FPS_S4K_GET       0x1de72f4u
#define FX_FPS_S4K_SET       0x1e49870u
#define FX_REC_S4K25_GET     0x1de781cu
#define FX_REC_S4K25_SET     0x1e4a4e0u
#define FX_REC_S4K24_GET     0x1de7894u
#define FX_REC_S4K24_SET     0x1e4a464u
#define FX_PROXY_GET         0x1de976cu
#define FX_PROXY_SET         0x1e3505cu

#define FX_FMT_PTR           0x2934928u
#define FX_FPS_S4K_PTR       0x29349c8u
#define FX_REC_S4K25_PTR     0x2934b80u
#define FX_REC_S4K24_PTR     0x2934ba8u
#define FX_PROXY_PTR         0x2935738u
#define FX_REGION_PTR        0x293dc78u
#define FX_EXPO_SMS_PTR      0x294e2c0u

#define FX_FMT_XAVC_S_4K     7u
#define FX_RATE_30P          2u
#define FX_RATE_25P          3u
#define FX_RATE_24P          4u
#define FX_REC_60M           22u
#define FX_REC_100M420       18u
#define FX_REC_100M422       16u
#define FX_REC_140M422       14u

#define FX_ROWS_FILE_FORMAT  0x43663b8u
#define FX_ROWS_FPS_S4K      0x43db120u
#define FX_ROW_STRIDE        0x98u
#define FX_ROW_VIS_OFF       0x38u
#define FX_PARENT_SET_OFF    0x80u
#define FX_MENU_HIDE         0x1dc1630u  /* appFw leaf: mov w0,#0; ret */

typedef uint32_t (*fx_get_fn)(void);
typedef void (*fx_set_fn)(uint32_t);
typedef const volatile uint32_t *(*fx_ptr_fn)(void);

static uintptr_t g_appfw;
static const volatile uint32_t *g_cell_fmt;
static const volatile uint32_t *g_cell_fps;
static const volatile uint32_t *g_cell_rec25;
static const volatile uint32_t *g_cell_rec24;
static const volatile uint32_t *g_cell_proxy;
static const volatile uint32_t *g_cell_region;
static const volatile uint32_t *g_cell_expo;

static _Atomic int g_mode = VM_STOCK;
static int g_enforcer_enabled = 1;
static pthread_mutex_t g_state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_monitor_tid;
static int g_monitor_started;

static void pm_log(const char *msg)
{
    fprintf(stderr, "FX30_RAMFX_PUREMEM %s\n", msg);
}

static void pm_logf(const char *what, int rc)
{
    fprintf(stderr, "FX30_RAMFX_PUREMEM %s rc=%d\n", what, rc);
}

static unsigned long long hexnum(const char **pp)
{
    unsigned long long v = 0;
    const char *p = *pp;
    while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) {
        unsigned d = *p <= '9' ? (unsigned)(*p - '0') : (unsigned)((*p | 0x20) - 'a') + 10;
        v = (v << 4) | d;
        p++;
    }
    *pp = p;
    return v;
}

static uintptr_t find_so_base(const char *soname)
{
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) return 0;
    char line[512];
    uintptr_t base = 0;
    while (fgets(line, sizeof(line), f)) {
        if (!strstr(line, soname)) continue;
        const char *cur = line;
        unsigned long long start = hexnum(&cur);
        if (*cur != '-') continue;
        cur++;
        (void)hexnum(&cur);
        while (*cur == ' ') cur++;
        for (int i = 0; i < 4 && *cur && *cur != ' '; i++) cur++;
        if (*cur != ' ') continue;
        while (*cur == ' ') cur++;
        unsigned long long off = hexnum(&cur);
        if (off == 0) { base = (uintptr_t)start; break; }
        if (!base) base = (uintptr_t)(start - off);
    }
    fclose(f);
    return base;
}

static fx_get_fn fx_get(uint32_t off) { return (fx_get_fn)(g_appfw + off); }
static fx_set_fn fx_set(uint32_t off) { return (fx_set_fn)(g_appfw + off); }
static fx_ptr_fn fx_ptr(uint32_t off) { return (fx_ptr_fn)(g_appfw + off); }

static int pm_resolve_cells(void)
{
    if (!g_appfw) g_appfw = find_so_base("appFw.so");
    if (!g_appfw) return 0;
    if (!g_cell_fmt) g_cell_fmt = fx_ptr(FX_FMT_PTR)();
    if (!g_cell_fps) g_cell_fps = fx_ptr(FX_FPS_S4K_PTR)();
    if (!g_cell_rec25) g_cell_rec25 = fx_ptr(FX_REC_S4K25_PTR)();
    if (!g_cell_rec24) g_cell_rec24 = fx_ptr(FX_REC_S4K24_PTR)();
    if (!g_cell_proxy) g_cell_proxy = fx_ptr(FX_PROXY_PTR)();
    if (!g_cell_region) g_cell_region = fx_ptr(FX_REGION_PTR)();
    if (!g_cell_expo) g_cell_expo = fx_ptr(FX_EXPO_SMS_PTR)();
    return g_cell_fmt && g_cell_fps && g_cell_rec25 && g_cell_rec24 &&
           g_cell_proxy && g_cell_region && g_cell_expo;
}

static uint32_t fx_region(void)
{
    const volatile uint32_t *p = g_cell_region ? g_cell_region : fx_ptr(FX_REGION_PTR)();
    return p ? *p : 0xffffffffu;
}

static uint32_t fx_exposure_category(void)
{
    const volatile uint32_t *p = g_cell_expo ? g_cell_expo : fx_ptr(FX_EXPO_SMS_PTR)();
    return p ? *p : 0xffffffffu;
}

static int rate_ok_for_region(uint32_t rate, uint32_t region)
{
    if (region == 0) return rate == FX_RATE_24P;
    if (region == 1) return rate == FX_RATE_25P;
    return 0;
}

static int fx_rate_ok(uint32_t rate)
{
    return rate_ok_for_region(rate, fx_region());
}

static uint32_t fx_target_rate(void)
{
    return fx_region() == 1 ? FX_RATE_25P : FX_RATE_24P;
}

static int rec24_ok(uint32_t v)
{
    return v == FX_REC_100M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}

static int rec25_ok(uint32_t v)
{
    return v == FX_REC_140M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}

static fx_set_fn orig_fmt_set, orig_fps_set, orig_rec25_set, orig_rec24_set, orig_proxy_set;

static void hook_fmt_set(uint32_t v)
{
    if (g_mode == VM_OG4K && v != FX_FMT_XAVC_S_4K) {
        pm_log("reject format change");
        return;
    }
    orig_fmt_set(v);
}

static void hook_fps_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !fx_rate_ok(v)) {
        pm_log("reject frame-rate change");
        return;
    }
    orig_fps_set(v);
}

static void hook_rec25_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !rec25_ok(v)) {
        pm_log("reject 25p quality change");
        return;
    }
    orig_rec25_set(v);
}

static void hook_rec24_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !rec24_ok(v)) {
        pm_log("reject 24p quality change");
        return;
    }
    orig_rec24_set(v);
}

static void hook_proxy_set(uint32_t v)
{
    if (g_mode == VM_OG4K && v != 1u) {
        pm_log("reject proxy enable");
        return;
    }
    orig_proxy_set(v);
}

struct setter_hook {
    uint32_t parent;
    fx_set_fn *original;
    fx_set_fn replacement;
    uintptr_t saved;
    int active;
};

static struct setter_hook setter_hooks[] = {
    { FX_FMT_PARENT, &orig_fmt_set, hook_fmt_set, 0, 0 },
    { FX_FPS_S4K_PARENT, &orig_fps_set, hook_fps_set, 0, 0 },
    { FX_REC_S4K25_PARENT, &orig_rec25_set, hook_rec25_set, 0, 0 },
    { FX_REC_S4K24_PARENT, &orig_rec24_set, hook_rec24_set, 0, 0 },
    { FX_PROXY_PARENT, &orig_proxy_set, hook_proxy_set, 0, 0 },
};

struct row_hook {
    uint32_t row;
    uintptr_t saved;
    int active;
};

#define ROW_AT(base, idx) ((base) + (idx) * FX_ROW_STRIDE)
static struct row_hook row_hooks[] = {
    { ROW_AT(FX_ROWS_FILE_FORMAT, 0), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 1), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 2), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 3), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 4), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 5), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 6), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 8), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 9), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 10), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 11), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 12), 0, 0 },
    { ROW_AT(FX_ROWS_FPS_S4K, 0), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 1), 0, 0 },
    { ROW_AT(FX_ROWS_FPS_S4K, 2), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 5), 0, 0 },
    { ROW_AT(FX_ROWS_FPS_S4K, 6), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 7), 0, 0 },
};

static int write_ptr(uintptr_t where, uintptr_t value)
{
    int fd = open("/proc/self/mem", O_RDWR);
    if (fd < 0) return -81;
    ssize_t wr = pwrite(fd, &value, sizeof(value), (off_t)where);
    close(fd);
    if (wr != (ssize_t)sizeof(value)) return -82;
    __sync_synchronize();
    uintptr_t verify = 0;
    memcpy(&verify, (const void *)where, sizeof(verify));
    return verify == value ? 0 : -83;
}

static void enforcement_restore(void);

static int menu_hide_valid(void)
{
    static const uint8_t expect[8] = { 0x00, 0x00, 0x80, 0x52, 0xc0, 0x03, 0x5f, 0xd6 };
    return memcmp((const void *)(g_appfw + FX_MENU_HIDE), expect, sizeof(expect)) == 0;
}

static int enforcement_apply(void)
{
    if (!g_appfw) return -80;
    if (!menu_hide_valid()) return -84;
    for (size_t i = 0; i < sizeof(setter_hooks) / sizeof(setter_hooks[0]); i++) {
        struct setter_hook *h = &setter_hooks[i];
        uintptr_t slot = g_appfw + h->parent + FX_PARENT_SET_OFF;
        if (!h->active) {
            memcpy(&h->saved, (const void *)slot, sizeof(h->saved));
            *h->original = (fx_set_fn)h->saved;
        }
        int rc = write_ptr(slot, (uintptr_t)h->replacement);
        if (rc) {
            enforcement_restore();
            return rc;
        }
        h->active = 1;
    }
    for (size_t i = 0; i < sizeof(row_hooks) / sizeof(row_hooks[0]); i++) {
        struct row_hook *h = &row_hooks[i];
        uintptr_t slot = g_appfw + h->row + FX_ROW_VIS_OFF;
        if (!h->active) memcpy(&h->saved, (const void *)slot, sizeof(h->saved));
        int rc = write_ptr(slot, g_appfw + FX_MENU_HIDE);
        if (rc) {
            enforcement_restore();
            return rc;
        }
        h->active = 1;
    }
    return 0;
}

static void enforcement_restore(void)
{
    if (!g_appfw) return;
    for (size_t i = sizeof(setter_hooks) / sizeof(setter_hooks[0]); i-- > 0;) {
        struct setter_hook *h = &setter_hooks[i];
        if (!h->active) continue;
        (void)write_ptr(g_appfw + h->parent + FX_PARENT_SET_OFF, h->saved);
        h->active = 0;
    }
    for (size_t i = sizeof(row_hooks) / sizeof(row_hooks[0]); i-- > 0;) {
        struct row_hook *h = &row_hooks[i];
        if (!h->active) continue;
        (void)write_ptr(g_appfw + h->row + FX_ROW_VIS_OFF, h->saved);
        h->active = 0;
    }
}

struct pm_settings_snapshot {
    int valid;
    uint32_t fmt;
    uint32_t fps;
    uint32_t rec25;
    uint32_t rec24;
};

static void pm_snapshot_settings(struct pm_settings_snapshot *s)
{
    s->fmt = fx_get(FX_FMT_GET)();
    s->fps = fx_get(FX_FPS_S4K_GET)();
    s->rec25 = fx_get(FX_REC_S4K25_GET)();
    s->rec24 = fx_get(FX_REC_S4K24_GET)();
    s->valid = 1;
}

static int pm_restore_settings(const struct pm_settings_snapshot *s)
{
    if (!s->valid) return 0;
    if (fx_get(FX_REC_S4K25_GET)() != s->rec25) {
        fx_set(FX_REC_S4K25_SET)(s->rec25);
        if (fx_get(FX_REC_S4K25_GET)() != s->rec25) return -90;
    }
    if (fx_get(FX_REC_S4K24_GET)() != s->rec24) {
        fx_set(FX_REC_S4K24_SET)(s->rec24);
        if (fx_get(FX_REC_S4K24_GET)() != s->rec24) return -91;
    }
    if (fx_get(FX_FPS_S4K_GET)() != s->fps) {
        fx_set(FX_FPS_S4K_SET)(s->fps);
        if (fx_get(FX_FPS_S4K_GET)() != s->fps) return -92;
    }
    if (fx_get(FX_FMT_GET)() != s->fmt) {
        fx_set(FX_FMT_SET)(s->fmt);
        if (fx_get(FX_FMT_GET)() != s->fmt) return -93;
    }
    return 0;
}

static int pm_prepare_settings(struct pm_settings_snapshot *snap)
{
    g_appfw = find_so_base("appFw.so");
    if (!g_appfw) return -70;
    if (!pm_resolve_cells()) return -77;
    if (fx_region() > 1) return -79;
    pm_snapshot_settings(snap);
    if (fx_exposure_category() == 2u) return -71;
    if (fx_get(FX_PROXY_GET)() != 1u) return -72;

    if (fx_get(FX_FMT_GET)() != FX_FMT_XAVC_S_4K) {
        fx_set(FX_FMT_SET)(FX_FMT_XAVC_S_4K);
        if (fx_get(FX_FMT_GET)() != FX_FMT_XAVC_S_4K) return -73;
    }

    uint32_t rate = fx_get(FX_FPS_S4K_GET)();
    if (!fx_rate_ok(rate)) {
        fx_set(FX_FPS_S4K_SET)(fx_target_rate());
        rate = fx_get(FX_FPS_S4K_GET)();
        if (!fx_rate_ok(rate)) return -74;
    }

    if (rate == FX_RATE_24P) {
        uint32_t q = fx_get(FX_REC_S4K24_GET)();
        if (!rec24_ok(q)) {
            fx_set(FX_REC_S4K24_SET)(FX_REC_100M420);
            if (!rec24_ok(fx_get(FX_REC_S4K24_GET)())) return -75;
        }
    } else {
        uint32_t q = fx_get(FX_REC_S4K25_GET)();
        if (!rec25_ok(q)) {
            fx_set(FX_REC_S4K25_SET)(FX_REC_100M420);
            if (!rec25_ok(fx_get(FX_REC_S4K25_GET)())) return -76;
        }
    }
    return 0;
}

/* g_state_lock must be held. */
static int transition_locked(int to)
{
    if (to == g_mode) return 0;
    if (g_mode == VM_OG4K) {
        enforcement_restore();
        g_mode = VM_STOCK;
        pm_log("enforcement restored");
    }
    if (to == VM_OG4K) {
        struct pm_settings_snapshot snap = {0};
        int rc = pm_prepare_settings(&snap);
        if (!rc) rc = enforcement_apply();
        if (rc) {
            int src = pm_restore_settings(&snap);
            if (src) {
                pm_logf("settings rollback failed", src);
                return src;
            }
            return rc;
        }
        g_mode = VM_OG4K;
        pm_log("enforcement active");
    }
    return 0;
}

/* The native menu runs on the UI thread. Readbacks use the camera's live
 * settings so an asynchronous rollback immediately clears its active mark. */
int ramfx_og_active(void) { return g_mode == VM_OG4K; }

int ramfx_og_region(void)
{
    pthread_mutex_lock(&g_state_lock);
    int region = pm_resolve_cells() ? (int)*g_cell_region : -1;
    pthread_mutex_unlock(&g_state_lock);
    return region;
}

int ramfx_og_apply(int enabled)
{
    pthread_mutex_lock(&g_state_lock);
    int rc = enabled && !g_monitor_started ? -1 :
        transition_locked(enabled ? VM_OG4K : VM_STOCK);
    pthread_mutex_unlock(&g_state_lock);
    pm_logf("native menu profile", rc);
    return rc;
}

int ramfx_og_quality(int choice, int apply)
{
    pthread_mutex_lock(&g_state_lock);
    int result = 0;
    if (ramfx_og_active() && pm_resolve_cells() && fx_rate_ok(*g_cell_fps) &&
        *g_cell_fmt == FX_FMT_XAVC_S_4K && *g_cell_proxy == 1 && *g_cell_expo != 2) {
        int pal = *g_cell_region == 1;
        uint32_t allowed[] = {FX_REC_60M, FX_REC_100M420, pal ? FX_REC_140M422 : FX_REC_100M422};
        if (choice >= 0 && choice < 3) {
            uint32_t value = allowed[choice];
            const volatile uint32_t *cell = pal ? g_cell_rec25 : g_cell_rec24;
            if (apply && *cell != value)
                fx_set(pal ? FX_REC_S4K25_SET : FX_REC_S4K24_SET)(value);
            result = *cell == value;
        }
    }
    pthread_mutex_unlock(&g_state_lock);
    return result;
}

static void pm_log_state(const char *tag)
{
    if (!pm_resolve_cells()) {
        pm_logf(tag, -78);
        return;
    }
    fprintf(stderr,
            "FX30_RAMFX_PUREMEM %s mode=%d fmt=%u fps=%u rec25=%u rec24=%u proxy=%u region=%u expo=%u\n",
            tag, g_mode, *g_cell_fmt, *g_cell_fps, *g_cell_rec25, *g_cell_rec24,
            *g_cell_proxy, *g_cell_region, *g_cell_expo);
}

/* 0 clean, 1 corrected, 2 correction still failing, 3 S&Q rollback. */
static int monitor_enforce_locked(void)
{
    if (!pm_resolve_cells()) return 0;
    if (*g_cell_expo == 2u || *g_cell_region > 1u) {
        pm_log_state("unsupported exposure or region");
        int rc = transition_locked(VM_STOCK);
        pm_logf("sq rollback", rc);
        return 3;
    }

    int violation = 0;
    int failed = 0;
    if (*g_cell_fmt != FX_FMT_XAVC_S_4K) {
        violation = 1;
        fx_set(FX_FMT_SET)(FX_FMT_XAVC_S_4K);
        if (*g_cell_fmt != FX_FMT_XAVC_S_4K) failed = 1;
        else pm_log("corrected format");
    }

    uint32_t region = *g_cell_region;
    if (!rate_ok_for_region(*g_cell_fps, region)) {
        violation = 1;
        fx_set(FX_FPS_S4K_SET)(region == 1 ? FX_RATE_25P : FX_RATE_24P);
        if (!rate_ok_for_region(*g_cell_fps, region)) failed = 1;
        else pm_log("corrected frame rate");
    }

    uint32_t rate = *g_cell_fps;
    if (rate == FX_RATE_24P && !rec24_ok(*g_cell_rec24)) {
        violation = 1;
        fx_set(FX_REC_S4K24_SET)(FX_REC_100M420);
        if (!rec24_ok(*g_cell_rec24)) failed = 1;
        else pm_log("corrected 24p quality");
    } else if (rate == FX_RATE_25P && !rec25_ok(*g_cell_rec25)) {
        violation = 1;
        fx_set(FX_REC_S4K25_SET)(FX_REC_100M420);
        if (!rec25_ok(*g_cell_rec25)) failed = 1;
        else pm_log("corrected 25p quality");
    }

    if (*g_cell_proxy != 1u) {
        violation = 1;
        fx_set(FX_PROXY_SET)(1u);
        if (*g_cell_proxy != 1u) failed = 1;
        else pm_log("corrected proxy");
    }

    if (!violation) return 0;
    return failed ? 2 : 1;
}

#ifdef RAMFX_PUREMEM_QEMU
static int qemu_test_enabled(void)
{
    return getenv("RAMFX_PUREMEM_QEMU") != NULL;
}

static void qemu_control_locked(void)
{
    if (!qemu_test_enabled()) return;
    if (access("/tmp/ramfx-puremem-stock", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-stock");
        int rc = transition_locked(VM_STOCK);
        pm_logf("qemu control stock", rc);
        pm_log_state("qemu stock state");
    }
    if (access("/tmp/ramfx-puremem-apply", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-apply");
        int rc = transition_locked(VM_OG4K);
        pm_logf("qemu control apply", rc);
        pm_log_state("qemu apply state");
    }
    if (access("/tmp/ramfx-puremem-violate-fps", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-violate-fps");
        if (g_mode == VM_OG4K && pm_resolve_cells()) {
            fx_set(FX_FPS_S4K_SET)(FX_RATE_30P);
            pm_log_state("qemu fps violation injected");
        }
    }
    if (access("/tmp/ramfx-puremem-violate-rec25", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-violate-rec25");
        if (g_mode == VM_OG4K && pm_resolve_cells()) {
            fx_set(FX_REC_S4K25_SET)(FX_REC_100M422);
            pm_log_state("qemu rec25 violation injected");
        }
    }
    if (access("/tmp/ramfx-puremem-violate-rec24", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-violate-rec24");
        if (g_mode == VM_OG4K && pm_resolve_cells()) {
            fx_set(FX_REC_S4K24_SET)(FX_REC_140M422);
            pm_log_state("qemu rec24 violation injected");
        }
    }
    if (access("/tmp/ramfx-puremem-violate-proxy", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-violate-proxy");
        if (g_mode == VM_OG4K && pm_resolve_cells()) {
            fx_set(FX_PROXY_SET)(0u);
            pm_log_state("qemu proxy violation injected");
        }
    }
    if (access("/tmp/ramfx-puremem-violate-fmt", F_OK) == 0) {
        (void)unlink("/tmp/ramfx-puremem-violate-fmt");
        if (g_mode == VM_OG4K && pm_resolve_cells()) {
            fx_set(FX_FMT_SET)(0u);
            pm_log_state("qemu fmt violation injected");
        }
    }
}
#endif

static void *pm_monitor_thread(void *arg)
{
    (void)arg;
    unsigned failures = 0;
    for (;;) {
        usleep(150000);
        pthread_mutex_lock(&g_state_lock);
#ifdef RAMFX_PUREMEM_QEMU
        qemu_control_locked();
#endif
        if (g_enforcer_enabled && g_mode == VM_OG4K) {
            int rc = monitor_enforce_locked();
            if (rc == 2) {
                failures++;
                if (failures >= 3) {
                    pm_log_state("correction failed");
                    int trc = transition_locked(VM_STOCK);
                    pm_logf("failure rollback", trc);
                    failures = 0;
                }
            } else if (rc == 0 || rc == 1 || rc == 3) {
                failures = 0;
            }
        }
        pthread_mutex_unlock(&g_state_lock);
    }
    return NULL;
}

/* Start the monitor thread.  In the service-mode build the caller decides when
 * it is safe to create a thread: after the menu has been installed and the
 * library has pinned itself against the service loader's dlclose. */
int ramfx_puremem_start(void)
{
    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf"))
        return -100;
    pthread_mutex_lock(&g_state_lock);
    int prc = 0;
    if (!g_monitor_started) {
        prc = pthread_create(&g_monitor_tid, NULL, pm_monitor_thread, NULL);
        if (prc == 0) g_monitor_started = 1;
    }
    pthread_mutex_unlock(&g_state_lock);
    if (prc) pm_logf("monitor thread create failed", prc);
    else pm_log("ready (AP pure memory; XAVC S 4K 23.98p/25p only)");
    return prc;
}

#ifndef RAMFX_PUREMEM_NO_CTOR
__attribute__((constructor)) static void pm_constructor(void)
{
    int rc = ramfx_puremem_start();
    (void)rc;
}
#endif
