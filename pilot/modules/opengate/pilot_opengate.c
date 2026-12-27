// SPDX-License-Identifier: GPL-3.0-only
/* pilot_opengate - FX30 6.01 video modes: 4K Open Gate + HD oversampling.
 *
 * RAM-only. Everything is verify-before-write with rollback, following the
 * camera-validated layer order of fx30-open-gate-test:
 *   apply:   CP tables -> stored records -> output size -> av-cam encoder
 *            data (/dev/mem) -> libmpr (in-process) -> lcd screen
 *   restore: exact reverse.
 * Native Sony settings are checked, never normalized. 4K playback is
 * provided by the separate Playback and Display module.
 *
 * The patch sites, byte values, layer order and guard layout are from the
 * camera-validated design JSONs of fx30-open-gate-test, the work of
 * Arcane Lantern (https://github.com/ArcaneLantern) and its NOTICE
 * contributors, GPL-3.0-only. This module is based on Arcane Lantern's work.
 */
#define _GNU_SOURCE
#include "pilot.h"
#include "pilot_ui.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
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
#include "og57_data.h"
_Static_assert(sizeof OG57_RECS/sizeof OG57_RECS[0]==VM_N_RECS,"5.7K records");
static int profile57; /* protected by g_state_lock across apply and restore */

#define AVCAM_PHYS 0x401000000UL
#define CP_LO 0x108000u
#define CP_HI 0x10000000u

enum { VM_STOCK = 0, VM_OG4K = 1, VM_HDOS = 2, VM_OG57 = 3 };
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

#define FX_PARENT_SET_OFF    0x80u
#define FX_ROW_INHIBIT_OFF   0x78u

#define RID_XAVC_HS_4K       0x021c76dfu
#define RID_XAVC_S_4K        0x021c690cu
#define RID_XAVC_SI_4K       0x021c70bau
#define RID_XAVC_S_HD        0x021c7659u
#define RID_XAVC_SI_HD       0x021c6b04u
#define RID_XAVC_SI_DCI_4K   0x021c7336u

static const PilotApi *g_api;
static const PilotCpMemApi *cp;
static int recovery57;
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
    uint8_t buf[4096];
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
    size_t written = 0, attempted = 0;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *to = apply ? set[i].patch : set[i].stock;
        /* Earlier transfers can invalidate the initial snapshot. Never include
         * a changed, unattempted site in rollback. */
        const uint8_t *from = apply ? set[i].stock : set[i].patch;
        if (cp_read(set[i].addr,buf,set[i].len) || memcmp(buf,from,set[i].len)) {
            vlog("CP preimage unavailable or changed; stopping transaction");
            break;
        }
        attempted = i + 1;
        PilotStatus status=cp->write(set[i].addr,to,set[i].len);
        const char *reason=NULL;
        if (status!=PILOT_STATUS_OK) reason="write";
        else if (cp_read(set[i].addr,buf,set[i].len)) reason="readback";
        else if (memcmp(buf,to,set[i].len)) reason="mismatch";
        if (reason) {
            char msg[112];
            snprintf(msg,sizeof msg,"CP %s index=%zu len=%u status=%d",reason,i,
                     (unsigned)set[i].len,(int)status);
            vlog(msg);
            break;
        }
        written++;
    }
    if (written == n) return 1;
    /* A failed transfer may have landed. Include that site, but never
     * overwrite a partial/foreign image or assume rollback succeeded. */
    int incomplete=0;
    for (size_t k=attempted;k>0;--k) {
        const struct vm_patch *site=&set[k-1];
        const uint8_t *back=apply ? site->stock : site->patch;
        const uint8_t *target=apply ? site->patch : site->stock;
        if (cp_read(site->addr,buf,site->len)) { incomplete=1; continue; }
        if (!memcmp(buf,back,site->len)) continue;
        if (memcmp(buf,target,site->len)) { incomplete=1; continue; }
        (void)cp_write(site->addr,back,site->len);
        if (cp_read(site->addr,buf,site->len) || memcmp(buf,back,site->len)) incomplete=1;
    }
    if (incomplete) vlog("CP rollback incomplete; stop testing");
    return incomplete ? -93 : -13;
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
            if (rd32(idbuf + 4 * i) == (profile57 ? OG57_RECS : OG_RECS)[r].mode && index == 0xff) index = i;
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
        rec_bytes(&(profile57 ? OG57_RECS : OG_RECS)[r], variant, patchside, want);
        for (int i = 0; i < VM_REC_BYTES; i++)
            if (rec[(profile57 ? OG57_RECS : OG_RECS)[r].offs[i]] != want[i]) return 0;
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
        rec_bytes(&(profile57 ? OG57_RECS : OG_RECS)[r], variant, apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        for (int i = 0; i < VM_REC_BYTES; i++) rec[(profile57 ? OG57_RECS : OG_RECS)[r].offs[i]] = want[i];
        if (cp_write(addrs[r], rec, VM_REC_SIZE)) { fail = 1; break; }
        written[r] = 1;
    }
    int ok = !fail;
    if (ok) {
        for (int r = 0; r < VM_N_RECS && ok; r++) {
            if (cp_read(addrs[r], rec, VM_REC_SIZE)) { ok = 0; break; }
            rec_bytes(&(profile57 ? OG57_RECS : OG_RECS)[r], variant, apply, want);
            for (int i = 0; i < VM_REC_BYTES; i++)
                if (rec[(profile57 ? OG57_RECS : OG_RECS)[r].offs[i]] != want[i]) { ok = 0; break; }
        }
    }
    if (ok) { *already = 0; return 1; }
    for (int r = 0; r < VM_N_RECS; r++) {
        if (!written[r]) continue;
        rec_bytes(&(profile57 ? OG57_RECS : OG_RECS)[r], variant, !apply, want);
        if (cp_read(addrs[r], rec, VM_REC_SIZE)) continue;
        for (int i = 0; i < VM_REC_BYTES; i++) rec[(profile57 ? OG57_RECS : OG_RECS)[r].offs[i]] = want[i];
        (void)cp_write(addrs[r], rec, VM_REC_SIZE);
    }
    return -33;
}

/* ---------- av-cam encoder data via /dev/mem (data tables only, no code) ---- */
static int patch_avcam(int apply, int *already)
{
    int fd = open("/dev/mem", O_RDWR);
    if (fd < 0) return -40;
    const struct vm_patch *av=profile57 ? OG57_AV : OG_AVCAM;
    const struct vm_patch *avg=profile57 ? OG57_AV_GUARDS : OG_AVCAM_GUARDS;
    size_t n=(profile57 ? sizeof OG57_AV : sizeof OG_AVCAM)/sizeof(*av);
    size_t ng=(profile57 ? sizeof OG57_AV_GUARDS : sizeof OG_AVCAM_GUARDS)/sizeof(*avg);
    uint32_t lo = ~0u, hi = 0;
    for (size_t i = 0; i < n; i++) {
        if (av[i].addr < lo) lo = av[i].addr;
        if (av[i].addr + av[i].len > hi) hi = av[i].addr + av[i].len;
    }
    for (size_t i = 0; i < ng; i++) {
        if (avg[i].addr < lo) lo = avg[i].addr;
        if (avg[i].addr + avg[i].len > hi) hi = avg[i].addr + avg[i].len;
    }
    uint32_t base_off = lo & ~0xfffu;
    uint64_t base_phys = AVCAM_PHYS + base_off;
    size_t span = ((size_t)(hi - base_off) + 0xfff) & ~(size_t)0xfff;
    uint8_t *map = mmap(NULL, span, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)base_phys);
    if (map == MAP_FAILED) { close(fd); return -41; }

    /* the descriptor profile keys pin the encoder table's identity beyond
     * the patch sites; the kit writes nothing when any of them differs */
    if (apply) {
        for (size_t i = 0; i < ng; i++) {
            const uint8_t *cur = map + (avg[i].addr - base_off);
            if (memcmp(cur, avg[i].stock, avg[i].len)) {
                munmap(map, span);
                close(fd);
                return -44;
            }
        }
    }

    int allnew = 1, allold = 1;
    for (size_t i = 0; i < n; i++) {
        const uint8_t *cur = map + (av[i].addr - base_off);
        const uint8_t *from = apply ? av[i].stock : av[i].patch;
        const uint8_t *to = apply ? av[i].patch : av[i].stock;
        if (memcmp(cur, from, av[i].len)) allold = 0;
        if (memcmp(cur, to, av[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; munmap(map, span); close(fd); return 0; }
    if (!allold) { munmap(map, span); close(fd); return -42; }
    *already = 0;

    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t *cur = map + (av[i].addr - base_off);
        const uint8_t *to = apply ? av[i].patch : av[i].stock;
        memcpy(cur, to, av[i].len);
        __sync_synchronize();
        if (memcmp(cur, to, av[i].len) == 0) written++;
        else break;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uint8_t *cur = map + (av[j].addr - base_off);
            memcpy(cur, apply ? av[j].stock : av[j].patch, av[j].len);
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
    const struct vm_patch *mpr=profile57 ? OG57_MPR : OG_LIBMPR;
    const struct vm_patch *mg=profile57 ? OG57_MPR_GUARDS : OG_LIBMPR_GUARDS;
    size_t n=(profile57 ? sizeof OG57_MPR : sizeof OG_LIBMPR)/sizeof(*mpr);
    size_t ng=(profile57 ? sizeof OG57_MPR_GUARDS : sizeof OG_LIBMPR_GUARDS)/sizeof(*mg);
    size_t code=profile57 ? OG57_NCODE : OG_LIBMPR_NCODE;
    int memfd = open("/proc/self/mem", O_RDWR);
    if (memfd < 0) return -51;
    int allnew = 1, allold = 1;
    uint8_t buf[32];
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + mpr[i].addr;
        memcpy(buf, (const void *)a, mpr[i].len);
        const uint8_t *from = apply ? mpr[i].stock : mpr[i].patch;
        const uint8_t *to = apply ? mpr[i].patch : mpr[i].stock;
        if (memcmp(buf, from, mpr[i].len)) allold = 0;
        if (memcmp(buf, to, mpr[i].len)) allnew = 0;
    }
    if (allnew) { *already = 1; close(memfd); return 0; }
    if (!allold) { close(memfd); return -52; }
    /* the instructions surrounding the code sites pin the library's identity;
     * the kit writes nothing when any of them differs */
    if (apply) {
        for (size_t i = 0; i < ng; i++) {
            if (mg[i].len > sizeof buf) { close(memfd); return -54; }
            memcpy(buf, (const void *)(base + mg[i].addr), mg[i].len);
            if (memcmp(buf, mg[i].stock, mg[i].len)) { close(memfd); return -54; }
        }
    }
    *already = 0;
    size_t written = 0;
    for (size_t i = 0; i < n; i++) {
        uintptr_t a = base + mpr[i].addr;
        const uint8_t *to = apply ? mpr[i].patch : mpr[i].stock;
        if (pwrite(memfd, to, mpr[i].len, (off_t)a) != (ssize_t)mpr[i].len) break;
        if (i >= n - code)
            __builtin___clear_cache((char *)a, (char *)(a + mpr[i].len));
        memcpy(buf, (const void *)a, mpr[i].len);
        if (memcmp(buf, to, mpr[i].len)) break;
        written++;
    }
    if (written != n) {
        for (size_t j = 0; j < written; j++) {
            uintptr_t a = base + mpr[j].addr;
            const uint8_t *back = apply ? mpr[j].stock : mpr[j].patch;
            ssize_t wr = pwrite(memfd, back, mpr[j].len, (off_t)a);
            if (wr==(ssize_t)mpr[j].len && j>=n-code) __builtin___clear_cache((char *)a,(char *)(a+mpr[j].len));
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
#include "recording.inc"
static unsigned og_fmt=7;
static int og_rate(unsigned fmt,unsigned region,unsigned rate)
{
    if (profile57) return (region==0 && rate==4 && (fmt==6 || fmt==7)) ||
                          (region==1 && rate==3 && fmt==7); /* no native HS 25 bank */
    if (region==0) return (fmt==6 || fmt==7) && rate==4;
    if (region==1) return (fmt==6 && rate==1) || (fmt==7 && (rate==1 || rate==3));
    return 0;
}
static int rec24_ok(uint32_t v)
{
    return v == FX_REC_100M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}
static int rec25_ok(uint32_t v)
{
    return v == FX_REC_140M422 || v == FX_REC_100M420 || v == FX_REC_60M;
}

static int og_quality(const struct bank *b,unsigned value)
{
    if (!bank_item(b,value)) return 0;
    if (profile57) return b==&bank_hs24 || b==&bank_s24 || b==&bank_s25;
    if (b==&bank_hs24) return value==17 || value==24 || value==27;
    if (b==&bank_hs50) return value==12 || value==21 || value==26;
    if (b==&bank_s24) return rec24_ok(value);
    if (b==&bank_s25) return rec25_ok(value);
    return b==&bank_s50;
}
static int og_destination(unsigned fmt,unsigned region,unsigned fps)
{
    if (!og_rate(fmt,region,fps)) return 0;
    const struct bank *b=quality_banks[fmt-6][fps];
    return og_quality(b,fx_get(b->get)());
}
static fx_set_fn orig_fmt_set,orig_fps_set,orig_rec25_set,orig_rec24_set,orig_proxy_set;
static fx_set_fn orig_hsfps,orig_hs24,orig_hs50,orig_s50;
static void hook_fmt_set(uint32_t v) {
    if (v==og_fmt) orig_fmt_set(v);
    else toast("Restore Standard before changing codec");
}
static void hook_fps_set(uint32_t v) {
    if (og_fmt==7 && og_destination(7,fx_region(),v)) orig_fps_set(v);
}
static void hook_hsfps(uint32_t v) {
    if (og_fmt==6 && og_destination(6,fx_region(),v)) orig_hsfps(v);
}
static int active_quality(const struct bank *b, unsigned v) {
    unsigned fps=fx_get(rate_banks[og_fmt-6]->get)();
    return og_rate(og_fmt,fx_region(),fps) && quality_banks[og_fmt-6][fps]==b && og_quality(b,v);
}
static void hook_rec25_set(uint32_t v) { if (active_quality(&bank_s25,v)) orig_rec25_set(v); }
static void hook_rec24_set(uint32_t v) { if (active_quality(&bank_s24,v)) orig_rec24_set(v); }
static void hook_s50(uint32_t v) { if (active_quality(&bank_s50,v)) orig_s50(v); }
static void hook_hs24(uint32_t v) { if (active_quality(&bank_hs24,v)) orig_hs24(v); }
static void hook_hs50(uint32_t v) { if (active_quality(&bank_hs50,v)) orig_hs50(v); }
static void hook_proxy_set(uint32_t v) { if (v==1) orig_proxy_set(v); }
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
    { 0x43dd5a8, &orig_hsfps, hook_hsfps, 0, 0 },
    { 0x43f6b30, &orig_hs50, hook_hs50, 0, 0 },
    { 0x43ece98, &orig_hs24, hook_hs24, 0, 0 },
    { 0x43f3540, &orig_s50, hook_s50, 0, 0 },
    { FX_PROXY_PARENT, &orig_proxy_set, hook_proxy_set, 0, 0 },
};

/* Leave Sony's visibility / region predicates intact. Only replace the
 * inhibit callback on verified rows outside the active mode's profile. */
static struct { uintptr_t slot, saved; } grey_rows[35];
static size_t grey_count;
static uint32_t video_inhibit(void) { return 1; }
static int video_rate_ok(int mode, unsigned region, unsigned fps)
{
    if (region > 1) return 0;
    if (mode == VM_OG4K) return og_rate(og_fmt,region,fps);
    return mode == VM_HDOS && os_rate_ok(region,fps);
}

/* Quality IDs are bank-local. A shared 25/30 or 50/60 bank stays native
 * when at least one permitted rate in this standard uses it. */
static int video_quality_ok(int mode, unsigned region, const struct bank *bank, unsigned value)
{
    if (!bank_item(bank,value)) return 0;
    unsigned format = mode == VM_OG4K ? og_fmt : 8;
    for (unsigned fps=0; fps<5; ++fps) {
        if (!video_rate_ok(mode,region,fps) || quality_banks[format-6][fps] != bank) continue;
        if (mode == VM_HDOS) return 1;
        return og_quality(bank,value);
    }
    return 0;
}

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

static int enforcement_restore(void);

static int grey_restore(void)
{
    while (grey_count) {
        size_t i = grey_count-1;
        uintptr_t slot = grey_rows[i].slot;
        if (!rec_equal(slot,grey_rows[i].saved,8) &&
            (!rec_equal(slot,(uintptr_t)video_inhibit,8) || write_ptr(slot,grey_rows[i].saved))) return -84;
        --grey_count;
    }
    return 0;
}
static int grey_apply(int mode)
{
    unsigned region = fx_region();
    unsigned fmt = mode == VM_OG4K ? og_fmt : 8;
    const struct bank *banks[] = { &bank_format, rate_banks[fmt-6],
        quality_banks[fmt-6][0], quality_banks[fmt-6][2], quality_banks[fmt-6][4] };
    if (grey_count || region > 1 || (mode != VM_OG4K && mode != VM_HDOS)) return -84;
    for (unsigned k=0; k<REC_LEN(banks); ++k) {
        const struct bank *b = banks[k];
        if (!b && fmt==6 && k==3) continue; /* HS has no 25/30 bank */
        if (!valid_bank(b)) goto fail;
        for (size_t i=0; i<REC_LEN(b->row) && b->row[i].va; ++i) {
            const struct bank_row *r = &b->row[i];
            if (k == 0 ? r->value == fmt : k == 1 ? video_rate_ok(mode,region,r->value) :
                video_quality_ok(mode,region,b,r->value)) continue;
            if (grey_count >= REC_LEN(grey_rows)) goto fail;
            uintptr_t a = g_appfw+r->va, slot = a+FX_ROW_INHIBIT_OFF;
            if (!rec_equal(a+0x40,r->value,4) || !rec_equal(a+0x44,b->pid,4) ||
                !rec_equal(a+0x38,g_appfw+r->show,8) || !rec_equal(slot,g_appfw+r->inhibit,8)) goto fail;
            grey_rows[grey_count].slot = slot;
            grey_rows[grey_count++].saved = g_appfw+r->inhibit;
            if (write_ptr(slot,(uintptr_t)video_inhibit)) goto fail;
        }
    }
    return 0;
fail:
    (void)grey_restore();
    return -84;
}

static int enforcement_apply(void)
{
    if (!g_appfw) return -80;
    if (grey_apply(VM_OG4K)) return -84;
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
    return 0;
}

static int enforcement_restore(void)
{
    if (!g_appfw) return -80;
    for (size_t i = sizeof(setter_hooks) / sizeof(setter_hooks[0]); i-- > 0;) {
        struct setter_hook *h = &setter_hooks[i];
        if (!h->active) continue;
        uintptr_t slot=g_appfw+h->parent+FX_PARENT_SET_OFF;
        if (!rec_equal(slot,h->saved,8) &&
            (!rec_equal(slot,(uintptr_t)h->replacement,8) || write_ptr(slot,h->saved))) return -84;
        h->active = 0;
    }
    return grey_restore();

}

/* Read Sony settings before changing any layer. Never rewrite a user's codec,
 * frame rate, chroma or bitrate as a side effect of enabling Open Gate. */
static int og_prepare_settings(void)
{
    if (!og_resolve_cells()) return -77;
    if (fx_exposure_category()==2) return -71;
    if (fx_get(FX_PROXY_GET)()!=1) return -72;
    const struct bank *banks[]={&bank_format,&bank_fps_hs,&bank_fps_s,&bank_hs24,&bank_hs50,&bank_s24,&bank_s25,&bank_s50};
    for (size_t i=0;i<REC_LEN(banks);i++) if (!valid_bank(banks[i])) return -77;
    if (!rec_equal(g_appfw+FX_PROXY_PARENT+FX_PARENT_SET_OFF,g_appfw+FX_PROXY_SET,8)) return -77;
    unsigned fmt=fx_get(FX_FMT_GET)(), region=fx_region();
    if (fmt!=6 && fmt!=7) return -73;
    const struct bank *rate=rate_banks[fmt-6];
    unsigned fps=fx_get(rate->get)();
    if (!og_rate(fmt,region,fps)) return -74;
    const struct bank *quality=quality_banks[fmt-6][fps];
    unsigned value=fx_get(quality->get)();
    if (!og_quality(quality,value) || !selectable(quality,value)) return -75;
    if (fx_region()!=region || fx_get(FX_FMT_GET)()!=fmt || fx_get(rate->get)()!=fps ||
        fx_get(quality->get)()!=value) return -77;
    og_fmt=fmt;
    return 0;
}

/* ---------- layer driver: apply order, restore reverse ---------- */
static int og_layers(int apply)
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
    const struct vm_patch *tables=profile57 ? OG57_CP : OG_CP_TABLES;
    const struct vm_patch *out=profile57 ? OG57_OUT : OG_OUTSZ;
    const struct vm_patch *guards=profile57 ? OG57_GUARDS : OG_OUTSZ_GUARDS;
    size_t nt=profile57 ? REC_LEN(OG57_CP) : REC_LEN(OG_CP_TABLES);
    size_t no=profile57 ? REC_LEN(OG57_OUT) : REC_LEN(OG_OUTSZ);
    size_t ng=profile57 ? REC_LEN(OG57_GUARDS) : REC_LEN(OG_OUTSZ_GUARDS);
    int count = g_screen ? 6 : 5;
    int done_idx[6], ndone = 0;
    for (int k = 0; k < count; k++) {
        int idx = apply ? k : count - 1 - k;
        int bit = order[idx].bit;
        int already = 0, rc = -99;
        switch (bit) {
        case L_TABLES: rc = cp_patch_set(tables, nt, apply, &already); break;
        case L_RECS:   rc = patch_records(apply, &already); break;
        case L_OUTSZ:
            if (apply) {
                /* guards describe the surrounding rows and must hold */
                uint8_t gb[16];
                for (size_t gi = 0; gi < ng; gi++) {
                    if (guards[gi].len>sizeof gb || cp_read(guards[gi].addr, gb, guards[gi].len) ||
                        memcmp(gb, guards[gi].stock, guards[gi].len)) { rc = -60; goto guarded; }
                }
            }
            rc = cp_patch_set(out, no, apply, &already);
            guarded: break;
        case L_AVCAM:  rc = patch_avcam(apply, &already); break;
        case L_LIBMPR: rc = patch_libmpr(apply, &already); break;
        case L_LCD:
            if (apply) {
                /* screen-word guards pin the surrounding rows, as for outsz */
                uint8_t gb[16];
                size_t nlg = sizeof(OG_LCD_GUARDS) / sizeof(OG_LCD_GUARDS[0]);
                for (size_t gi = 0; gi < nlg; gi++) {
                    if (OG_LCD_GUARDS[gi].len>sizeof gb || cp_read(OG_LCD_GUARDS[gi].addr, gb, OG_LCD_GUARDS[gi].len) ||
                        memcmp(gb, OG_LCD_GUARDS[gi].stock, OG_LCD_GUARDS[gi].len)) { rc = -61; goto lcd_guarded; }
                }
            }
            rc = cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), apply, &already);
            lcd_guarded: break;
        }
        if (rc == 0 || rc == 1) { if (!already) done_idx[ndone++] = idx; continue; }
        vlogf(order[idx].name, rc);
        /* roll back the layers this run completed, in reverse order */
        while (ndone > 0) {
            int ridx = done_idx[--ndone];
            int al = 0;
            switch (order[ridx].bit) {
            case L_TABLES: (void)cp_patch_set(tables, nt, !apply, &al); break;
            case L_RECS:   (void)patch_records(!apply, &al); break;
            case L_OUTSZ:  (void)cp_patch_set(out, no, !apply, &al); break;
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

/* Resolve at activation, after all SD modules have registered. */
static int playback(int command)
{
    int (*fn)(int)=(int (*)(int))dlsym(RTLD_DEFAULT,"pilot_playback_v1");
    return fn ? fn(command) : -1;
}
/* cross-module state for pilot_recording-style consumers:
 * 0 stock, 1 OG4K, 2 HDOS; negative while a transition is busy. */
__attribute__((visibility("default")))
int pilot_opengate_mode(void)
{
    return g_busy || recovery57 ? -1 : g_mode;
}

static int pb_set(int enabled)
{
    int target=enabled ? 2 : 0;
    return playback(target)==target ? 0 : -1;
}

/* ---------- mutually-exclusive state machine (through stock) ----------
 * g_state_lock must be held by the caller. */
static int os_native_ready(void);
static int transition_locked(int to)
{
    /* No camera release until active playback and warm boot are qualified. */
#if !defined(PILOT_OG57_LAB) || !PILOT_OG57_LAB
    if (to==VM_OG57) return -95;
#endif
    if (to == g_mode) return 0;
    if (to==VM_OG57 || g_mode==VM_OG57) {
        /* Never reconfigure the 5.7K encoder from a live movie session. */
        if (!og_resolve_cells()) return -77;
        const volatile uint32_t *mode=fx_ptr(0x293c9e4)();
        if (!mode || *mode!=0) return -88;
    }
    if (to != VM_STOCK && g_mode != VM_STOCK) return -86;
    /* Never tear down an active mode before checking the destination. */
    if (to == VM_HDOS && !os_native_ready()) return -85;
    if (g_mode==VM_OG57) {
        recovery57=1;
        int rc=og_layers(0);
        if (rc) return rc; /* retain playback protection until fully restored */
        if (enforcement_restore()) return -84;
        if (playback(57)!=0) return -89;
        recovery57=0;
        g_mode=VM_STOCK;
        profile57=0;
    } else if (g_mode == VM_OG4K) {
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
                toast(prc == -1 ? "Check Playback and Display" : "Playback state mismatch");
                return -100 + prc;
            }
        }
        if (enforcement_restore()) return -84;
        int rc = og_layers(0);
        if (rc) {
            /* Layers are inconsistent now; playback already being off is the
             * safe direction (stock decode). A retry of Restore Stock is
             * idempotent because the disable probe no-ops when already off. */
            (void)enforcement_apply();
            return rc;
        }
        g_mode = VM_STOCK;
    } else if (g_mode == VM_HDOS) {
        int rc = hdos_apply(0);
        if (!rc) rc = grey_restore();
        if (rc) return rc;
        g_mode = VM_STOCK;
    }
    if (to==VM_OG57) {
        profile57=1;
        int rc=og_prepare_settings();
        if (!rc && playback(58)!=1) rc=-89;
        if (rc) { profile57=0; return rc; }
        g_screen=0;
        rc=enforcement_apply();
        if (rc && !enforcement_restore() && playback(57)==0) {
            profile57=0;
            return rc;
        }
        if (!rc) rc=og_layers(1);
        if (rc) {
            /* Unknown partial writes: never release playback until an explicit
             * Standard restore has verified the complete stock pipeline. */
            recovery57=1;
            g_mode=VM_OG57;
            return -94;
        }
        g_mode=VM_OG57;
        return 0;
    }
    if (to == VM_OG4K) {
        profile57=0;
#ifdef PILOT_OG_QEMU_TEST
        int screen=g_qemu_puremem ? 1 : playback(-1);
#else
        int screen=playback(-1);
#endif
        if (screen<0) return -87;
        g_screen=screen;
        int rc = og_prepare_settings();
        if (!rc) rc = og_layers(1);
        if (!rc) {
            rc = enforcement_apply();
            if (rc) {
                enforcement_restore();
                int rrc = og_layers(0);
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
                int rrc = og_layers(0);
                if (rrc) vlogf("playback rollback layers", rrc);
                rc = prc == -2 ? -202 : -201;
            }
        }
        if (rc) {
            vlogf("og apply failed", rc);
            return rc;
        }
        g_mode = VM_OG4K;
        return 0;
    }
    if (to == VM_HDOS) {
        if (grey_apply(VM_HDOS)) return -84;
        int rc = hdos_apply(1);
        if (rc && grey_restore()) return -84;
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

    if (*g_cell_fmt!=og_fmt || *g_cell_proxy!=1) return 2;
    unsigned fps=fx_get(rate_banks[og_fmt-6]->get)();
    return og_destination(og_fmt,*g_cell_region,fps) ? 0 : 2;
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
static const struct mode_choice beta_ntsc={VM_OG57,0}, beta_pal={VM_OG57,1};
static const struct mode_choice os_ntsc = {VM_HDOS, 0};
static const struct mode_choice os_pal = {VM_HDOS, 1};

static void set_video_standard(uint32_t region);
static void on_apply(PilotUiOption *opt, void *user)
{
    (void)opt;
    const struct mode_choice *choice = user;
    int desired = choice ? choice->mode : VM_STOCK;
    /* Do not nest a native busy-screen transition inside the menu callback.
     * A monitor or a reentrant native setter may already own the lock. */
    if (pthread_mutex_trylock(&g_state_lock)) return;
    g_busy = 1;
    vlogf("mode request",desired);
    if (desired==g_mode) desired=VM_STOCK;
    int rc;
    if (desired!=VM_STOCK && !og_resolve_cells())
        rc = -77;
    else if (desired!=VM_STOCK && fx_region() != choice->region)
        rc = -79;
    else
        rc = transition_locked(desired);
    g_busy = 0;
    set_video_standard(g_cell_region ? *g_cell_region : choice ? choice->region : UINT32_MAX);
    pthread_mutex_unlock(&g_state_lock);
    if (rc == 0) {
        if (desired==VM_OG57) toast("5.7K recording only; playback blocked");
        else if (desired == VM_OG4K) {
            toast("4K Open Gate ON");
        } else if (desired == VM_HDOS) {
            toast(pilot_ui_get_language()==1 ? "1080P超采 - XAVC S HD" : "HD Oversampling - XAVC S HD");
        } else {
            toast("Video mode: stock");
        }
        vlogf("mode switched to", desired);
    } else {
        if (rc == -79 && choice) toast(choice->region == 0 ? "Requires NTSC" : "Requires PAL");
        else if (rc == -88) toast("Switch to Still first");
        else if (rc == -89) toast("Playback guard unavailable; check module");
        else if (rc == -95) toast("5.7K pending camera validation");
        else if (rc == -94) toast("5.7K failed. Restore Standard in Still");
        else if (rc == -86) toast("Restore Standard first");
        else if (rc == -87) toast("Enable Playback and Display first");
        else if (rc == -85) toast("Use Standard and XAVC S HD up to 60p");
        else if (rc == -71) toast("Open Gate refused: exit S&Q first");
        else if (rc == -72) toast("Open Gate refused: turn Proxy Recording off");
        else if (rc == -73 || rc == -74) toast("Select supported XAVC S/HS 4K frame rate");
        else if (rc == -75 || rc == -76) toast("Check Sony bitrate; HS requires 4:2:0");
        else if (rc == -70) toast("Open Gate refused: appFw not ready");
        else if (rc == -77) toast("Open Gate refused: appFw cells not ready");
        else if (rc <= -90 && rc >= -93) toast("Open Gate rollback incomplete");
        else if (rc == -201) toast("Check Playback and Display");
        else if (rc == -202) toast("Playback state mismatch");
        else if (rc == -101 || rc == -102) { /* playback restore failure already toasted */ }
        else toast("Video mode switch failed - rolled back");
        vlogf("mode switch failed", rc);
    }
}

#ifdef PILOT_HS_PROFILE_LAB
#include "hs_profile.inc"
#endif

static int os_native_ready(void)
{
    if (g_mode!=VM_STOCK || !g_appfw || !valid_bank(&bank_format) ||
        !valid_bank(&bank_fps_hd)) return 0;
    unsigned region=fx_region();
    unsigned fps=fx_get(bank_fps_hd.get)();
    if (!os_rate_ok(region,fps)) return 0;
    const struct bank *quality=quality_banks[2][fps];
    if (!valid_bank(quality)) return 0;
    const volatile uint32_t *movie=fx_ptr(0x293c9e4)();
    return movie && *movie==1 && region<2 && fx_exposure_category()!=2 &&
           fx_get(FX_PROXY_GET)()==1 && fx_get(bank_format.get)()==8 &&
           selectable(&bank_fps_hd,fps) && selectable(quality,fx_get(quality->get)()) &&
           fx_get(bank_fps_hd.get)()==fps && fx_region()==region;
}

static PilotUiOption g_opts[] = {
    {.label = "Standard", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Restore", .on_change = on_apply},
    {.label = "4K Open Gate", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Unavailable"},
    {.label = "5.7K Open Gate (Beta)", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "OFF"},
    {.label = "HD Oversampling", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Unavailable"},

};

static void video_language(int language)
{
    g_opts[3].label = language == 1 ? "1080P超采" : "HD Oversampling";
}

/* Only UI-thread callers update the registered rows. on_apply rechecks the
 * live standard under the transaction lock before any mode change. */
static void set_video_standard(uint32_t region)
{
    const struct mode_choice *og = region == 0 ? &og_ntsc : region == 1 ? &og_pal : NULL;
    const struct mode_choice *os = region == 0 ? &os_ntsc : region == 1 ? &os_pal : NULL;
    g_opts[2].user = region==0 ? (void *)&beta_ntsc : region==1 ? (void *)&beta_pal : NULL;
    g_opts[2].on_change = og ? on_apply : NULL;
    g_opts[2].action_text = recovery57 ? "Restore required" : g_mode==VM_OG57 ? "ON" : "OFF";
    g_opts[1].user = (void *)og;
    g_opts[3].user = (void *)os;
    g_opts[1].on_change = g_opts[3].on_change = og ? on_apply : NULL;
    g_opts[0].action_text = "Restore";
    g_opts[1].action_text = g_mode==VM_OG4K ? "ON" : "OFF";
    g_opts[3].action_text = g_mode==VM_HDOS ? "ON" : "OFF";
}

__attribute__((visibility("default")))
void pilot_og_refresh_menu_v1(void)
{
    uintptr_t base = find_so_base("appFw.so");
    const volatile uint32_t *cell = base ? ((fx_ptr_fn)(base + FX_REGION_PTR))() : NULL;
    set_video_standard(cell ? *cell : UINT32_MAX);
}

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < offsetof(PilotCpMemApi, probe_uipc) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    g_api = api;
    cp = api->cp_mem;
#ifdef PILOT_OG_QEMU_TEST
    const char *module_name = "opengate.so";
#else
    const char *module_name = "pilot_opengate.so";
#endif
    pilot_og_refresh_menu_v1();
    video_language(pilot_ui_get_language());
    PilotStatus st = pilot_ui_register_options(module_name,g_opts,sizeof g_opts/sizeof g_opts[0]);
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
    vlog("ready (native Sony profiles)");
    return st;
}
