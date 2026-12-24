/* pilot_opengate - FX30 6.01 video modes: 4K Open Gate + HD oversampling.
 *
 * RAM-only. Everything is verify-before-write with rollback, following the
 * camera-validated layer order of fx30-open-gate-test:
 *   apply:   CP tables -> stored records -> output size -> av-cam encoder
 *            data (/dev/mem) -> libmpr (in-process) -> lcd screen
 *   restore: exact reverse.
 * 5.7K is NOT exposed (never run on any camera). While 4K OG is active the
 * native File Format/rate/record-setting/proxy setters are hooked and the
 * unsupported menu rows are hidden; apply also normalizes to XAVC S 4K at
 * 23.98p (NTSC) or 25p (PAL). This is still runtime code under validation,
 * not recording evidence.
 */
#define _GNU_SOURCE
#include "pilot.h"
#include "pilot_ui.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlopen,dlopen@GLIBC_2.17");
__asm__(".symver dlclose,dlclose@GLIBC_2.17");
__asm__(".symver dlerror,dlerror@GLIBC_2.17");
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_join,pthread_join@GLIBC_2.17");
#endif

PILOT_DECLARE_MODULE_MODEL();
#include "fx30_vm_tables.h"

#define AVCAM_PHYS 0x401000000UL
#define CP_LO 0x108000u
#define CP_HI 0x10000000u

enum { VM_STOCK = 0, VM_OG4K = 1, VM_HDOS = 2 };
enum layer_bit { L_TABLES = 1, L_RECS = 2, L_OUTSZ = 4, L_AVCAM = 8,
                 L_LIBMPR = 16, L_LCD = 32 };

/* FX30 6.01 appFw menu/model offsets, derived from the pinned stock image
 * (SHA256 72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883).
 * Parent layout: +0x54 count, +0x58 rows, +0x64 model, +0x70 visibility,
 * +0x78 locked getter, +0x80 setter, +0x88 command callback. */
#define FX_FMT_PARENT        0x43afa88u
#define FX_FPS_S4K_PARENT    0x43d7398u
#define FX_REC_S4K25_PARENT  0x43f34a0u  /* shared 30p/25p record-setting bank */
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

/* Leaf functions return the live u32 cell addresses used by the official
 * getters. 0x293dc78 is region-like with high-confidence static evidence:
 * NTSC rows are visible when the cell is 0 and PAL rows when it is 1. */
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
/* Standalone appFw leaf: mov w0,#0; ret. Reuse an in-image callback rather
 * than placing this module's high-memory text address in native menu rows. */
#define FX_MENU_HIDE         0x1dc1630u

#define RID_XAVC_HS_4K       0x021c76dfu
#define RID_XAVC_S_4K        0x021c690cu
#define RID_XAVC_SI_4K       0x021c70bau
#define RID_XAVC_S_HD        0x021c7659u
#define RID_XAVC_SI_HD       0x021c6b04u
#define RID_XAVC_SI_DCI_4K   0x021c7336u

static const PilotApi *g_api;
static const PilotCpMemApi *cp;
static int g_mode = VM_STOCK;
static int g_screen = 1;
static volatile int g_busy;
static pthread_mutex_t g_state_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_monitor_tid;
static int g_monitor_started;
static int g_enforcer_enabled = 1;
#ifdef PILOT_OG_QEMU_TEST
static int g_qemu_puremem;
#endif

/* ---------- logging ---------- */
static void vlog(const char *msg)
{
    char line[160];
    int n = snprintf(line, sizeof(line), "opengate: %s", msg);
    if (n <= 0) return;
#ifdef PILOT_OG_QEMU_TEST
    fprintf(stderr, "%s\n", line);
#endif
    if (g_api->mlog && g_api->mlog->print) (void)g_api->mlog->print(g_api->mlog, line);
    else if (g_api->log && g_api->log->print) (void)g_api->log->print(line);
}
static void vlogf(const char *what, int rc)
{
    char b[96];
    snprintf(b, sizeof(b), "%s rc=%d", what, rc);
    vlog(b);
}

/* ---------- toast (framework-level, degrades silently if absent) ---------- */
static void toast(const char *text)
{
    typedef PilotStatus (*ctext_fn)(const char *, int, int, int, int, const char *, uint32_t);
    typedef PilotStatus (*show_fn)(const char *, uint32_t);
    union { void *o; ctext_fn f; } c;
    c.o = dlsym(RTLD_DEFAULT, "pilot_canvas_text_set_v1");
    if (c.o) { (void)c.f("ogate", 0, 36, 480, 32, text, 4000); return; }
    union { void *o; show_fn f; } sh;
    sh.o = dlsym(RTLD_DEFAULT, "pilot_ui_text_show_v1");
    if (sh.o) (void)sh.f(text, 4000);
}

/* ---------- cp primitives ---------- */
static int cp_read(uint32_t addr, void *out, size_t len)
{
    return cp->read(addr, out, len) == PILOT_STATUS_OK ? 0 : -1;
}
static int cp_write(uint32_t addr, const void *in, size_t len)
{
    return cp->write(addr, in, len) == PILOT_STATUS_OK ? 0 : -1;
}

/* verify all stock; write all; verify all patch. rollback on failure.
 * returns 1 written, 0 already-in-target, <0 failure */
static int cp_patch_set(const struct vm_patch *set, size_t n, int apply, int *already)
{
    uint8_t buf[512];
    int allnew = 1, allold = 1;
    for (size_t i = 0; i < n; i++) {
        if (set[i].len > sizeof(buf)) return -10;
        if (cp_read(set[i].addr, buf, set[i].len)) return -11;
        const uint8_t *from = apply ? set[i].stock : set[i].patch;
        const uint8_t *to = apply ? set[i].patch : set[i].stock;
        if (memcmp(buf, from, set[i].len) != 0) allold = 0;
        if (memcmp(buf, to, set[i].len) != 0) allnew = 0;
    }
    if (allnew) { *already = 1; return 0; }
    if (!allold) return -12;                 /* mixed/foreign state: refuse */
    *already = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *to = apply ? set[i].patch : set[i].stock;
        if (cp_write(set[i].addr, to, set[i].len)) break;
        if (cp_read(set[i].addr, buf, set[i].len) || memcmp(buf, to, set[i].len)) break;
        written++;
    }
    if (written == n) return 1;
    for (size_t j = 0; j < written; j++) {
        const uint8_t *back = apply ? set[j].stock : set[j].patch;
        (void)cp_write(set[j].addr, back, set[j].len);
    }
    return -13;
}

/* ---------- stored records layer ---------- */
static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}
static int badptr(uint32_t v) { return (v & 3) || v < CP_LO || v >= CP_HI; }

/* locate the runtime record addresses of the 5 modes through the kit's
 * pointer chain: sensor object 0x13bd0d8 -> control+0x690 -> drive-param
 * object -> count(+4), ids(+8), records base(+0x10). */
static int find_records(uint32_t addrs[VM_N_RECS])
{
    uint8_t b[0x20];
    if (cp_read(0x13bd0d8u, b, 4)) return -1;
    uint32_t ctrl = rd32(b);
    if (badptr(ctrl) || cp_read(ctrl + 0x690u, b, 4)) return -1;
    uint32_t obj = rd32(b);
    if (badptr(obj) || cp_read(obj, b, 0x18)) return -1;
    uint32_t count = rd32(b + 4), ids = rd32(b + 8), base = rd32(b + 0x10);
    if (!count || count > 64 || badptr(ids) || badptr(base)) return -1;
    uint8_t idbuf[256];
    if (cp_read(ids, idbuf, count * 4)) return -1;
    for (int r = 0; r < VM_N_RECS; r++) {
        uint32_t index = 0xff;
        for (uint32_t i = 0; i < count; i++)
            if (rd32(idbuf + 4 * i) == OG_RECS[r].mode && index == 0xff) index = i;
        if (index == 0xff) return -2;
        addrs[r] = base + index * VM_REC_SIZE;
        if (addrs[r] + VM_REC_SIZE > CP_HI) return -2;
    }
    return 0;
}

static void rec_bytes(const struct vm_rec *r, int variant, int patchside, uint8_t *out)
{
    const uint8_t *src =
        variant == 0 ? (patchside ? r->patch_ntsc : r->stock_ntsc)
                     : (patchside ? r->patch_pal : r->stock_pal);
    memcpy(out, src, VM_REC_BYTES);
}

static int recs_holds(const uint32_t addrs[VM_N_RECS], int variant, int patchside)
{
    uint8_t rec[VM_REC_SIZE], want[VM_REC_BYTES];
    for (int r = 0; r < VM_N_RECS; r++) {
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) return -1;
        rec_bytes(&OG_RECS[r], variant, patchside, want);
        for (int i = 0; i < VM_REC_BYTES; i++)
            if (rec[OG_RECS[r].offs[i]] != want[i]) return 0;
    }
    return 1;
}

/* exactly one timing variant must fit every record (stock or patch side) */
static int recs_detect(const uint32_t addrs[VM_N_RECS])
{
    int fits = 0;
    for (int v = 0; v < 2; v++) {
        int s = recs_holds(addrs, v, 0), p = recs_holds(addrs, v, 1);
        if (s < 0 || p < 0) return -1;
        if (s || p) fits |= 1 << v;
    }
    return fits;
}

static int patch_records(int apply, int *already)
{
    uint32_t addrs[VM_N_RECS];
    int rc = find_records(addrs);
    if (rc) return -20 + rc;
    int fits = recs_detect(addrs);
    if (fits != 1 && fits != 2) return -30;  /* 0: neither variant; 3: ambiguous */
    int variant = fits == 1 ? 0 : 1;
    int s = recs_holds(addrs, variant, 0), p = recs_holds(addrs, variant, 1);
    if (s < 0 || p < 0) return -31;
    if (apply ? p : s) { *already = 1; return 0; }
    if (apply ? !s : !p) return -32;

    uint8_t rec[VM_REC_SIZE], want[VM_REC_BYTES];
    int written[VM_N_RECS] = {0};
    int fail = 0;
    for (int r = 0; r < VM_N_RECS; r++) {
        rec_bytes(&OG_RECS[r], variant, apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        for (int i = 0; i < VM_REC_BYTES; i++) rec[OG_RECS[r].offs[i]] = want[i];
        if (cp_write(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        written[r] = 1;
    }
    int ok = !fail;
    if (ok) {
        for (int r = 0; r < VM_N_RECS && ok; r++) {
            if (cp_read(addrs[r], rec, VM_REC_SIZE)) { ok = 0; break; }
            rec_bytes(&OG_RECS[r], variant, apply, want);
            for (int i = 0; i < VM_REC_BYTES; i++)
                if (rec[OG_RECS[r].offs[i]] != want[i]) { ok = 0; break; }
        }
    }
    if (ok) { *already = 0; return 1; }
    for (int r = 0; r < VM_N_RECS; r++) {
        if (!written[r]) continue;
        rec_bytes(&OG_RECS[r], variant, !apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) continue;
        for (int i = 0; i < VM_REC_BYTES; i++) rec[OG_RECS[r].offs[i]] = want[i];
        (void)cp_write(addrs[r], rec, VM_REC_SIZE);
    }
    return -33;
}

/* ---------- av-cam encoder data via /dev/mem (data tables only, no code) ---- */
static int patch_avcam(int apply, int *already)
{
    int fd = open("/dev/mem", O_RDWR);
    if (fd < 0) return -40;
    size_t n = sizeof(OG_AVCAM) / sizeof(OG_AVCAM[0]);
    uint32_t lo = ~0u, hi = 0;
    for (size_t i = 0; i < n; i++) {
        if (OG_AVCAM[i].addr < lo) lo = OG_AVCAM[i].addr;
        if (OG_AVCAM[i].addr + OG_AVCAM[i].len > hi) hi = OG_AVCAM[i].addr + OG_AVCAM[i].len;
    }
    uint32_t base_off = lo & ~0xfffu;
    uint64_t base_phys = AVCAM_PHYS + base_off;
    size_t span = ((size_t)(hi - base_off) + 0xfff) & ~(size_t)0xfff;
    uint8_t *map = mmap(NULL, span, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)base_phys);
    if (map == MAP_FAILED) { close(fd); return -41; }

    int allnew = 1, allold = 1;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *cur = map + (OG_AVCAM[i].addr - base_off);
        const uint8_t *from = apply ? OG_AVCAM[i].stock : OG_AVCAM[i].patch;
        const uint8_t *to = apply ? OG_AVCAM[i].patch : OG_AVCAM[i].stock;
        if (memcmp(cur, from, OG_AVCAM[i].len)) allold = 0;
        if (memcmp(cur, to, OG_AVCAM[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; munmap(map, span); close(fd); return 0; }
    if (!allold) { munmap(map, span); close(fd); return -42; }
    *already = 0;

    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t *cur = map + (OG_AVCAM[i].addr - base_off);
        const uint8_t *to = apply ? OG_AVCAM[i].patch : OG_AVCAM[i].stock;
        memcpy(cur, to, OG_AVCAM[i].len);
        __sync_synchronize();
        if (memcmp(cur, to, OG_AVCAM[i].len) == 0) written++;
        else break;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uint8_t *cur = map + (OG_AVCAM[j].addr - base_off);
            memcpy(cur, apply ? OG_AVCAM[j].stock : OG_AVCAM[j].patch, OG_AVCAM[j].len);
        }
        __sync_synchronize();
        munmap(map, span);
        close(fd);
        return -43;
    }
    munmap(map, span);
    close(fd);
    return 1;
}

/* ---------- libmpr in-process ---------- */
/* hex-only parser: avoids strtoull (isoc23 symbol versioning on newer glibc) */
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
        (void)hexnum(&cur);  /* end */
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

static uintptr_t find_libmpr(void)
{
    return find_so_base("libmpr.so");
}

/* data sites live in read-only pages: write through /proc/self/mem (which
 * bypasses page permissions), verify with a direct in-process read.
 * The two trailing entries are code sites: flush icache after writing. */
static int patch_libmpr(int apply, int *already)
{
    uintptr_t base = find_libmpr();
    if (!base) return -50;
    size_t n = sizeof(OG_LIBMPR) / sizeof(OG_LIBMPR[0]);
    int memfd = open("/proc/self/mem", O_RDWR);
    if (memfd < 0) return -51;
    int allnew = 1, allold = 1;
    uint8_t buf[32];
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + OG_LIBMPR[i].addr;
        memcpy(buf, (const void *)a, OG_LIBMPR[i].len);
        const uint8_t *from = apply ? OG_LIBMPR[i].stock : OG_LIBMPR[i].patch;
        const uint8_t *to = apply ? OG_LIBMPR[i].patch : OG_LIBMPR[i].stock;
        if (memcmp(buf, from, OG_LIBMPR[i].len)) allold = 0;
        if (memcmp(buf, to, OG_LIBMPR[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; close(memfd); return 0; }
    if (!allold) { close(memfd); return -52; }
    *already = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + OG_LIBMPR[i].addr;
        const uint8_t *to = apply ? OG_LIBMPR[i].patch : OG_LIBMPR[i].stock;
        if (pwrite(memfd, to, OG_LIBMPR[i].len, (off_t)a) != (ssize_t)OG_LIBMPR[i].len) break;
        if (i >= n - OG_LIBMPR_NCODE)
            __builtin___clear_cache((char *)a, (char *)(a + OG_LIBMPR[i].len));
        memcpy(buf, (const void *)a, OG_LIBMPR[i].len);
        if (memcmp(buf, to, OG_LIBMPR[i].len)) break;
        written++;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uintptr_t a = base + OG_LIBMPR[j].addr;
            const uint8_t *back = apply ? OG_LIBMPR[j].stock : OG_LIBMPR[j].patch;
            ssize_t wr = pwrite(memfd, back, OG_LIBMPR[j].len, (off_t)a);
            (void)wr;
        }
        close(memfd);
        return -53;
    }
    close(memfd);
    return 1;
}

/* ---------- native recording-setting enforcement ---------- */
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

static fx_get_fn fx_get(uint32_t off) { return (fx_get_fn)(g_appfw + off); }
static fx_set_fn fx_set(uint32_t off) { return (fx_set_fn)(g_appfw + off); }
static fx_ptr_fn fx_ptr(uint32_t off) { return (fx_ptr_fn)(g_appfw + off); }

static int og_resolve_cells(void)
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
    return rate == FX_RATE_24P || rate == FX_RATE_25P;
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

/* Original setter pointers are captured before descriptor hooks are installed. */
static fx_set_fn orig_fmt_set, orig_fps_set, orig_rec25_set, orig_rec24_set, orig_proxy_set;

static void hook_fmt_set(uint32_t v)
{
    if (g_mode == VM_OG4K && v != FX_FMT_XAVC_S_4K) {
        toast("Open Gate: XAVC S 4K only");
        return;
    }
    orig_fmt_set(v);
}
static void hook_fps_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !fx_rate_ok(v)) {
        uint32_t region = fx_region();
        toast(region == 1 ? "Open Gate: 25p only" :
              region == 0 ? "Open Gate: 23.98p only" :
              "Open Gate: 23.98p/25p only");
        return;
    }
    orig_fps_set(v);
}
static void hook_rec25_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !rec25_ok(v)) {
        toast("Open Gate: unsupported bitrate/chroma");
        return;
    }
    orig_rec25_set(v);
}
static void hook_rec24_set(uint32_t v)
{
    if (g_mode == VM_OG4K && !rec24_ok(v)) {
        toast("Open Gate: unsupported bitrate/chroma");
        return;
    }
    orig_rec24_set(v);
}
static void hook_proxy_set(uint32_t v)
{
    if (g_mode == VM_OG4K && v != 1u) {  /* menu enum: 0=On, 1=Off */
        /* Direct-camera validation lane: preserve Proxy Recording while OG
         * geometry is active instead of rejecting it or forcing it off. */
        vlog("OG proxy requested; preserving native proxy state");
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
    /* File Format: keep only the current XAVC S 4K row (value 7). */
    { ROW_AT(FX_ROWS_FILE_FORMAT, 0), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 1), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 2), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 3), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 4), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 5), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 6), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 8), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 9), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 10), 0, 0 },
    { ROW_AT(FX_ROWS_FILE_FORMAT, 11), 0, 0 }, { ROW_AT(FX_ROWS_FILE_FORMAT, 12), 0, 0 },
    /* XAVC S 4K rates: keep only 25p (PAL) and 23.98p (NTSC). */
    { ROW_AT(FX_ROWS_FPS_S4K, 0), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 1), 0, 0 },
    { ROW_AT(FX_ROWS_FPS_S4K, 2), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 5), 0, 0 },
    { ROW_AT(FX_ROWS_FPS_S4K, 6), 0, 0 }, { ROW_AT(FX_ROWS_FPS_S4K, 7), 0, 0 },
};

/* Menu parents/rows are in RELRO read-only pages on FX30, even though their
 * content is runtime-relocated data. Write through /proc/self/mem, as with
 * libmpr, and verify with an ordinary in-process read. */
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

static void update_format_labels(int mode)
{
    if (mode == VM_OG4K) {
        (void)pilot_ui_set_rid_override(RID_XAVC_S_4K, "S 4K OG (23.98/25p)");
        (void)pilot_ui_set_rid_override(RID_XAVC_HS_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_DCI_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_S_HD, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_HD, NULL);
    } else {
        (void)pilot_ui_set_rid_override(RID_XAVC_S_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_HS_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_DCI_4K, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_S_HD, NULL);
        (void)pilot_ui_set_rid_override(RID_XAVC_SI_HD, NULL);
    }
}

struct og_settings_snapshot {
    int valid;
    uint32_t fmt;
    uint32_t fps;
    uint32_t rec25;
    uint32_t rec24;
};

static void og_snapshot_settings(struct og_settings_snapshot *s)
{
    s->fmt = fx_get(FX_FMT_GET)();
    s->fps = fx_get(FX_FPS_S4K_GET)();
    s->rec25 = fx_get(FX_REC_S4K25_GET)();
    s->rec24 = fx_get(FX_REC_S4K24_GET)();
    s->valid = 1;
}

static int og_restore_settings(const struct og_settings_snapshot *s)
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

/* Normalize the destination recording banks before touching sensor/encoder
 * state. S&Q is a hard preflight refusal. Proxy remains enabled in the OG
 * geometry-validation lane. Format/rate are forced to
 * the camera-proven OG combination. Invalid or absent bitrate state is moved
 * to the conservative stock 100M 4:2:0 8bit row. */
static int og_prepare_settings(struct og_settings_snapshot *snap)
{
    g_appfw = find_so_base("appFw.so");
    if (!g_appfw) return -70;
    if (!og_resolve_cells()) return -77;
    og_snapshot_settings(snap);
    if (fx_exposure_category() == 2u) return -71;   /* S&Q */
    if (fx_get(FX_PROXY_GET)() != 1u) {
        vlog("OG proxy accepted; preserving native proxy state");
    }

    uint32_t want_fmt = FX_FMT_XAVC_S_4K;
    if (fx_get(FX_FMT_GET)() != want_fmt) {
        fx_set(FX_FMT_SET)(want_fmt);
        if (fx_get(FX_FMT_GET)() != want_fmt) return -73;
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

/* ---------- layer driver: apply order, restore reverse ---------- */
static int og4k_apply(int apply)
{
    static const struct { int bit; const char *name; } order[] = {
        {L_TABLES, "cp_tables"}, {L_RECS, "records"}, {L_OUTSZ, "output"},
        {L_AVCAM, "avcam"}, {L_LIBMPR, "libmpr"}, {L_LCD, "screen"},
    };
#ifdef PILOT_OG_QEMU_TEST
    if (g_qemu_puremem) {
        vlog(apply ? "qemu test: sensor/encoder layers skipped"
                   : "qemu test: sensor/encoder restore skipped");
        return 0;
    }
#endif
    int count = g_screen ? 6 : 5;
    int done_idx[6], ndone = 0;
    for (int k = 0; k < count; k++) {
        int idx = apply ? k : count - 1 - k;
        int bit = order[idx].bit;
        int already = 0, rc = -99;
        switch (bit) {
        case L_TABLES: rc = cp_patch_set(OG_CP_TABLES, sizeof(OG_CP_TABLES) / sizeof(OG_CP_TABLES[0]), apply, &already); break;
        case L_RECS:   rc = patch_records(apply, &already); break;
        case L_OUTSZ:
            if (apply) {
                /* guards describe the surrounding rows and must hold */
                uint8_t gb[16];
                for (size_t gi = 0; gi < sizeof(OG_OUTSZ_GUARDS) / sizeof(OG_OUTSZ_GUARDS[0]); gi++) {
                    if (cp_read(OG_OUTSZ_GUARDS[gi].addr, gb, OG_OUTSZ_GUARDS[gi].len) ||
                        memcmp(gb, OG_OUTSZ_GUARDS[gi].stock, OG_OUTSZ_GUARDS[gi].len)) { rc = -60; goto guarded; }
                }
            }
            rc = cp_patch_set(OG_OUTSZ, 1, apply, &already);
            guarded: break;
        case L_AVCAM:  rc = patch_avcam(apply, &already); break;
        case L_LIBMPR: rc = patch_libmpr(apply, &already); break;
        case L_LCD:    rc = cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), apply, &already); break;
        }
        if (rc == 0 || rc == 1) { done_idx[ndone++] = idx; continue; }
        vlogf(order[idx].name, rc);
        /* roll back the layers this run completed, in reverse order */
        while (ndone > 0) {
            int ridx = done_idx[--ndone];
            int al = 0;
            switch (order[ridx].bit) {
            case L_TABLES: (void)cp_patch_set(OG_CP_TABLES, sizeof(OG_CP_TABLES) / sizeof(OG_CP_TABLES[0]), !apply, &al); break;
            case L_RECS:   (void)patch_records(!apply, &al); break;
            case L_OUTSZ:  (void)cp_patch_set(OG_OUTSZ, 1, !apply, &al); break;
            case L_AVCAM:  (void)patch_avcam(!apply, &al); break;
            case L_LIBMPR: (void)patch_libmpr(!apply, &al); break;
            case L_LCD:    (void)cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), !apply, &al); break;
            }
        }
        return rc;
    }
    return 0;
}

/* ---------- HD oversample ---------- */
static int hdos_apply(int apply)
{
    int already = 0;
    int rc = cp_patch_set(HDOS_SITES, 4, apply, &already);
    return rc < 0 ? rc : 0;
}

/* ---------- in-camera playback fix (RAMFX formal pairing) ----------
 * 4K OG always pairs with the playback fix: the kernel av-cam decoder rows
 * are patched so OG clips play back in-camera. Entering OG enables the fix
 * (stock -> decoder -> geometry); leaving OG disables it first. The engine
 * lives in pilot_playback.c; all verification/rollback discipline is there. */
extern int pilot_pb_probe(int requested);
extern const char *pilot_pb_detail(void);

/* log sink for the playback engine (same module, internal linkage) */
void og_logln(const char *msg);
void og_logln(const char *msg) { vlog(msg); }

/* cross-module state for pilot_recording-style consumers:
 * 0 stock, 1 OG4K, 2 HDOS; negative while a transition is busy. */
__attribute__((visibility("default")))
int pilot_opengate_mode(void)
{
    return g_busy ? -1 : g_mode;
}

static int g_pb_active;      /* 1 playback fix confirmed on, 0 off/unknown */

/* set_og_playback equivalent. The probe refuses direct 0 <-> 2 changes, so
 * cross through decoder-only state 1 only when actually needed. */
static int pb_set(int enabled)
{
    const int target = enabled ? 2 : 0;
    int state = pilot_pb_probe(target);
    if (state == 2 - target) {
        state = pilot_pb_probe(1);
        if (state == 1) state = pilot_pb_probe(target);
        else if (state >= 0) return -2;   /* playback state mismatch */
    }
    if (state < 0) return -1;
    if (state != target) return -2;
    g_pb_active = enabled;
    return 0;
}

/* ---------- mutually-exclusive state machine (through stock) ----------
 * g_state_lock must be held by the caller. */
static int transition_locked(int to)
{
    if (to == g_mode) return 0;
    if (g_mode == VM_OG4K) {
#ifdef PILOT_OG_QEMU_TEST
        if (!g_qemu_puremem)
#endif
        {
            /* RAMFX pairing: the playback fix comes off before the OG layers.
             * If it cannot be verified off, stay in the consistent OG+PB
             * state instead of stranding a half-disabled pair. */
            int prc = pb_set(0);
            if (prc) {
                vlogf("playback restore failed", prc);
                toast(prc == -1 ? pilot_pb_detail() : "Playback state mismatch");
                return -100 + prc;
            }
        }
        enforcement_restore();
        update_format_labels(VM_STOCK);
        int rc = og4k_apply(0);
        if (rc) {
            /* Layers are inconsistent now; playback already being off is the
             * safe direction (stock decode). A retry of Restore Stock is
             * idempotent because the disable probe no-ops when already off. */
            (void)enforcement_apply();
            update_format_labels(VM_OG4K);
            return rc;
        }
        g_mode = VM_STOCK;
    } else if (g_mode == VM_HDOS) {
        int rc = hdos_apply(0);
        if (rc) return rc;
        g_mode = VM_STOCK;
    }
    if (to == VM_OG4K) {
        struct og_settings_snapshot snap = {0};
        int rc = og_prepare_settings(&snap);
        if (!rc) rc = og4k_apply(1);
        if (!rc) {
            rc = enforcement_apply();
            if (rc) {
                enforcement_restore();
                int rrc = og4k_apply(0);
                if (rrc) vlogf("enforcement rollback layers", rrc);
            }
        }
#ifdef PILOT_OG_QEMU_TEST
        if (!rc && !g_qemu_puremem) {
#else
        if (!rc) {
#endif
            /* RAMFX pairing: 4K OG always pairs with the playback fix. If the
             * pair cannot be completed, the whole entry rolls back. */
            int prc = pb_set(1);
            if (prc) {
                vlogf("playback enable failed", prc);
                enforcement_restore();
                int rrc = og4k_apply(0);
                if (rrc) vlogf("playback rollback layers", rrc);
                rc = prc == -2 ? -202 : -201;
            }
        }
        if (rc) {
            vlogf("og apply failed", rc);
            int src = og_restore_settings(&snap);
            if (src) {
                vlogf("settings rollback failed", src);
                return src;
            }
            return rc;
        }
        g_mode = VM_OG4K;
        update_format_labels(VM_OG4K);
        return 0;
    }
    if (to == VM_HDOS) {
        int rc = hdos_apply(1);
        if (!rc) g_mode = VM_HDOS;
        return rc;
    }
    return 0;
}

static void vlog_state(const char *tag)
{
    if (!og_resolve_cells()) {
        vlogf(tag, -78);
        return;
    }
    char b[160];
    snprintf(b, sizeof(b),
             "%s mode=%d fmt=%u fps=%u rec25=%u rec24=%u proxy=%u region=%u expo=%u",
             tag, g_mode, *g_cell_fmt, *g_cell_fps, *g_cell_rec25, *g_cell_rec24,
             *g_cell_proxy, *g_cell_region, *g_cell_expo);
    vlog(b);
}

/* Returns 0 clean, 1 violation corrected, 2 violation still present,
 * 3 S&Q rollback was triggered. */
static int monitor_enforce_locked(void)
{
    if (!og_resolve_cells()) return 0;
    if (*g_cell_expo == 2u) {
        vlog_state("monitor sq-detected");
        int rc = transition_locked(VM_STOCK);
        vlogf("monitor sq rollback", rc);
        toast("Open Gate rollback: S&Q selected");
        return 3;
    }

    int violation = 0;
    int failed = 0;
    if (*g_cell_fmt != FX_FMT_XAVC_S_4K) {
        violation = 1;
        fx_set(FX_FMT_SET)(FX_FMT_XAVC_S_4K);
        if (*g_cell_fmt != FX_FMT_XAVC_S_4K) failed = 1;
        else vlog("monitor corrected format");
    }

    uint32_t region = *g_cell_region;
    if (!rate_ok_for_region(*g_cell_fps, region)) {
        violation = 1;
        fx_set(FX_FPS_S4K_SET)(region == 1 ? FX_RATE_25P : FX_RATE_24P);
        if (!rate_ok_for_region(*g_cell_fps, region)) failed = 1;
        else vlog("monitor corrected frame rate");
    }

    uint32_t rate = *g_cell_fps;
    if (rate == FX_RATE_24P && !rec24_ok(*g_cell_rec24)) {
        violation = 1;
        fx_set(FX_REC_S4K24_SET)(FX_REC_100M420);
        if (!rec24_ok(*g_cell_rec24)) failed = 1;
        else vlog("monitor corrected 24p quality");
    } else if (rate == FX_RATE_25P && !rec25_ok(*g_cell_rec25)) {
        violation = 1;
        fx_set(FX_REC_S4K25_SET)(FX_REC_100M420);
        if (!rec25_ok(*g_cell_rec25)) failed = 1;
        else vlog("monitor corrected 25p quality");
    }

    if (*g_cell_proxy != 1u) {
        /* Do not auto-disable proxy: this is the direct-camera OG proxy
         * validation path. */
        vlog("monitor leaves OG proxy on");
    }

    if (!violation) return 0;
    return failed ? 2 : 1;
}

#ifdef PILOT_OG_QEMU_TEST
static int qemu_test_enabled(void)
{
    return getenv("PILOT_OG_QEMU_TEST") != NULL;
}

static void qemu_control_locked(void)
{
    if (!qemu_test_enabled()) return;
    if (access("/tmp/pilot-og-stock", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-stock");
        int rc = transition_locked(VM_STOCK);
        vlogf("qemu control stock", rc);
        vlog_state("qemu stock state");
    }
    if (access("/tmp/pilot-og-apply", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-apply");
        g_qemu_puremem = 1;
        int rc = transition_locked(VM_OG4K);
        vlogf("qemu control apply", rc);
        vlog_state("qemu apply state");
    }
    if (access("/tmp/pilot-og-apply-full", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-apply-full");
        g_qemu_puremem = 0;
        int rc = transition_locked(VM_OG4K);
        vlogf("qemu control apply-full", rc);
        vlog_state("qemu apply-full state");
    }
    if (access("/tmp/pilot-og-violate-fps", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-fps");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_FPS_S4K_SET)(FX_RATE_30P);
            vlog_state("qemu fps violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-rec25", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-rec25");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_REC_S4K25_SET)(FX_REC_100M422);
            vlog_state("qemu rec25 violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-rec24", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-rec24");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_REC_S4K24_SET)(FX_REC_140M422);
            vlog_state("qemu rec24 violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-proxy", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-proxy");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_PROXY_SET)(0u);
            vlog_state("qemu proxy violation injected");
        }
    }
    if (access("/tmp/pilot-og-violate-fmt", F_OK) == 0) {
        (void)unlink("/tmp/pilot-og-violate-fmt");
        if (g_mode == VM_OG4K && og_resolve_cells()) {
            fx_set(FX_FMT_SET)(0u);
            vlog_state("qemu fmt violation injected");
        }
    }
}
#endif

static void *og_monitor_thread(void *arg)
{
    (void)arg;
    unsigned failures = 0;
    for (;;) {
        usleep(150000);
        pthread_mutex_lock(&g_state_lock);
#ifdef PILOT_OG_QEMU_TEST
        qemu_control_locked();
#endif
        if (g_enforcer_enabled && g_mode == VM_OG4K) {
            int rc = monitor_enforce_locked();
            if (rc == 2) {
                failures++;
                if (failures >= 3) {
                    vlog_state("monitor correction failed");
                    int trc = transition_locked(VM_STOCK);
                    vlogf("monitor failure rollback", trc);
                    toast("Open Gate rollback: enforcement failed");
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

/* ---------- menu ---------- */
struct mode_choice {
    int mode;
    unsigned region;
};
static const struct mode_choice og_ntsc = {VM_OG4K, 0};
static const struct mode_choice og_pal = {VM_OG4K, 1};
static const struct mode_choice os_ntsc = {VM_HDOS, 0};
static const struct mode_choice os_pal = {VM_HDOS, 1};

static void on_apply(PilotUiOption *opt, void *user)
{
    const struct mode_choice *choice = user;
    const int desired = choice ? choice->mode : VM_STOCK;
    (void)pilot_ui_show_busy("Switching video mode");
    pthread_mutex_lock(&g_state_lock);
    if (g_busy) {
        pthread_mutex_unlock(&g_state_lock);
        (void)pilot_ui_hide_busy();
        opt->action_text = "Busy";
        return;
    }
    g_busy = 1;
    int rc;
    if (choice && !og_resolve_cells())
        rc = -77;
    else if (choice && fx_region() != choice->region)
        rc = -79;
    else
        rc = transition_locked(desired);
    g_busy = 0;
    pthread_mutex_unlock(&g_state_lock);
    (void)pilot_ui_hide_busy();
    if (rc == 0) {
        if (desired == VM_OG4K) {
            opt->action_text = "Applied";
            toast("Open Gate 3:2 - XAVC S 4K 23.98p/25p only");
        } else if (desired == VM_HDOS) {
            opt->action_text = "Applied";
            toast("HD oversample - 50p/59.94p paths only");
        } else {
            opt->action_text = "Restored";
            toast("Video mode: stock");
        }
        vlogf("mode switched to", desired);
    } else {
        opt->action_text = "Failed";
        if (rc == -79 && choice) toast(choice->region == 0 ? "Requires NTSC" : "Requires PAL");
        else if (rc == -71) toast("Open Gate refused: exit S&Q first");
        else if (rc == -72) toast("Open Gate refused: turn Proxy Recording off");
        else if (rc == -73 || rc == -74) toast("Open Gate refused: cannot set XAVC S 4K rate");
        else if (rc == -75 || rc == -76) toast("Open Gate refused: cannot set record quality");
        else if (rc == -70) toast("Open Gate refused: appFw not ready");
        else if (rc == -77) toast("Open Gate refused: appFw cells not ready");
        else if (rc <= -90 && rc >= -93) toast("Open Gate rollback incomplete");
        else if (rc == -201) toast(pilot_pb_detail());
        else if (rc == -202) toast("Playback state mismatch");
        else if (rc == -101 || rc == -102) { /* playback restore failure already toasted */ }
        else toast("Video mode switch failed - rolled back");
        vlogf("mode switch failed", rc);
    }
}

/* These are values in the stock XAVC S 4K recording-quality bank. */
static void on_og_quality(PilotUiOption *opt, void *user)
{
    const unsigned choice = (unsigned)(intptr_t)user;
    pthread_mutex_lock(&g_state_lock);
    if (g_mode != VM_OG4K || !og_resolve_cells() ||
        *g_cell_fmt != FX_FMT_XAVC_S_4K ||
        *g_cell_expo == 2 || *g_cell_region > 1 ||
        !rate_ok_for_region(*g_cell_fps, *g_cell_region)) {
        opt->action_text = "Enable matching OG mode first";
    } else {
        const int pal = *g_cell_region == 1;
        const uint32_t value = choice == 0 ? FX_REC_60M :
                               choice == 1 ? FX_REC_100M420 :
                               pal ? FX_REC_140M422 : FX_REC_100M422;
        const fx_get_fn get = fx_get(pal ? FX_REC_S4K25_GET : FX_REC_S4K24_GET);
        const fx_set_fn set = fx_set(pal ? FX_REC_S4K25_SET : FX_REC_S4K24_SET);
        const uint32_t before = get();
        if (before != value) set(value);
        if (get() == value) {
            opt->action_text = "Applied";
        } else {
            if (get() != before) set(before);
            opt->action_text = get() == before ? "Failed; restored" : "Restore failed";
        }
    }
    pthread_mutex_unlock(&g_state_lock);
}

static void on_check(PilotUiOption *opt, void *user)
{
    (void)user;
    uint8_t w[4];
    const char *st = "state unknown";
    if (cp_read(OG_OUTSZ[0].addr, w, 4) == 0) {
        if (memcmp(w, OG_OUTSZ[0].patch, 4) == 0) st = "output 2560 rows";
        else if (memcmp(w, OG_OUTSZ[0].stock, 4) == 0) st = "output stock";
        else st = "output mixed";
    }
    uint8_t hd[4];
    if (cp_read(HDOS_SITES[0].addr, hd, 4) == 0) {
        opt->action_text = memcmp(hd, HDOS_SITES[0].patch, 4) == 0 ? "HD-OS patched" : st;
    } else opt->action_text = st;
}

static void on_mode_status(PilotUiOption *opt, void *user)
{
    (void)user;
    pthread_mutex_lock(&g_state_lock);
    if (g_mode == VM_OG4K)
        opt->action_text = "4K OG";
    else if (g_mode == VM_HDOS)
        opt->action_text = "HD OS";
    else
        opt->action_text = "Stock";
    pthread_mutex_unlock(&g_state_lock);
}

extern int pilot_pb_state(void);
static void on_pb_status(PilotUiOption *opt, void *user)
{
    (void)user;
    pthread_mutex_lock(&g_state_lock);
    int state = pilot_pb_state();
    if (state == 2) opt->action_text = "OG geometry";
    else if (state == 1) opt->action_text = "Decoder only";
    else if (state == 0) opt->action_text = "Stock";
    else opt->action_text = pilot_pb_detail();
    pthread_mutex_unlock(&g_state_lock);
}

static void on_screen(PilotUiOption *opt, void *user)
{
    (void)user;
    pthread_mutex_lock(&g_state_lock);
    g_screen = opt->value ? 1 : 0;
    pthread_mutex_unlock(&g_state_lock);
}

static void on_enforcer(PilotUiOption *opt, void *user)
{
    (void)user;
    pthread_mutex_lock(&g_state_lock);
    g_enforcer_enabled = opt->value ? 1 : 0;
    pthread_mutex_unlock(&g_state_lock);
}

#ifdef PILOT_OG_QEMU_TEST
static void on_qemu_puremem(PilotUiOption *opt, void *user)
{
    (void)user;
    pthread_mutex_lock(&g_state_lock);
    if (g_mode == VM_STOCK) g_qemu_puremem = opt->value ? 1 : 0;
    opt->value = g_qemu_puremem;
    pthread_mutex_unlock(&g_state_lock);
}
#endif

static PilotUiOption g_og_quality_opts[] = {
    {.label = "60M 4:2:0", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Apply", .on_change = on_og_quality},
    {.label = "100M 4:2:0", .kind = PILOT_UI_OPT_ACTION, .user = (void *)(intptr_t)1,
     .action_text = "Apply", .on_change = on_og_quality},
    {.label = "4:2:2", .kind = PILOT_UI_OPT_ACTION, .user = (void *)(intptr_t)2,
     .action_text = "NTSC 100M / PAL 140M", .on_change = on_og_quality},
};

static PilotUiOption g_og_opts[] = {
    {.label = "XAVC S 4K 23.98p (NTSC)", .kind = PILOT_UI_OPT_ACTION,
     .user = (void *)&og_ntsc, .action_text = "Apply", .on_change = on_apply},
    {.label = "XAVC S 4K 25p (PAL)", .kind = PILOT_UI_OPT_ACTION,
     .user = (void *)&og_pal, .action_text = "Apply", .on_change = on_apply},
    {.label = "OG Recording Quality", .kind = PILOT_UI_OPT_SUBMENU,
     .sub_options = g_og_quality_opts,
     .sub_count = sizeof(g_og_quality_opts) / sizeof(g_og_quality_opts[0])},
    {.label = "3:2 rear screen", .kind = PILOT_UI_OPT_BOOL, .value = 1, .on_change = on_screen},
    {.label = "Enforcer monitor", .kind = PILOT_UI_OPT_BOOL, .value = 1, .on_change = on_enforcer},
    {.label = "Playback fix", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = on_pb_status},
#ifdef PILOT_OG_QEMU_TEST
    {.label = "QEMU skip sensor patches", .kind = PILOT_UI_OPT_BOOL, .value = 0,
     .on_change = on_qemu_puremem},
#endif
};

#include "recording.inc"

static PilotUiOption g_os_opts[] = {
    {.label = "HD OS 59.94p (NTSC)", .kind = PILOT_UI_OPT_ACTION,
     .user = (void *)&os_ntsc, .action_text = "Apply", .on_change = on_apply},
    {.label = "HD OS 50p (PAL)", .kind = PILOT_UI_OPT_ACTION,
     .user = (void *)&os_pal, .action_text = "Apply", .on_change = on_apply},
    {.label = "HD Recording Quality", .kind = PILOT_UI_OPT_SUBMENU,
     .sub_options = rec_options, .sub_count = REC_LEN(rec_options)},
};

static PilotUiOption g_opts[] = {
    {.label = "Recording Setup", .kind = PILOT_UI_OPT_SUBMENU,
     .sub_options = rec_options, .sub_count = REC_LEN(rec_options)},
    {.label = "Open Gate (OG)", .kind = PILOT_UI_OPT_SUBMENU,
     .sub_options = g_og_opts, .sub_count = sizeof(g_og_opts) / sizeof(g_og_opts[0])},
    {.label = "Oversampling (OS)", .kind = PILOT_UI_OPT_SUBMENU,
     .sub_options = g_os_opts, .sub_count = sizeof(g_os_opts) / sizeof(g_os_opts[0])},
    {.label = "Restore Stock", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Restore", .on_change = on_apply},
    {.label = "Mode state", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = on_mode_status},
    {.label = "Check CP output", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = on_check},
};

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < sizeof(*api->cp_mem) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    g_api = api;
    cp = api->cp_mem;
#ifdef PILOT_OG_QEMU_TEST
    const char *module_name = "opengate.so";
#else
    const char *module_name = "pilot_opengate.so";
#endif
    PilotStatus st = pilot_ui_register_options(module_name, g_opts,
                                               sizeof(g_opts) / sizeof(g_opts[0]));
    if (st != PILOT_STATUS_OK) return st;
    pthread_mutex_lock(&g_state_lock);
    if (!g_monitor_started) {
        int prc = pthread_create(&g_monitor_tid, NULL, og_monitor_thread, NULL);
        if (prc == 0) g_monitor_started = 1;
        pthread_mutex_unlock(&g_state_lock);
        if (prc != 0) {
            vlogf("monitor thread create failed", prc);
            return PILOT_STATUS_SYSTEM;
        }
    } else {
        pthread_mutex_unlock(&g_state_lock);
    }
    vlog("ready (RAM-only; XAVC S 4K 23.98p/25p only)");
    return st;
}
