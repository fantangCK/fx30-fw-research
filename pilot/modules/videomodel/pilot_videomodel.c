// SPDX-License-Identifier: GPL-3.0-only
/* pilot_videomodel - FX30 6.01 video modes: 4K Open Gate + HD oversampling.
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
#if PILOT_OG_HS200_LAB && !PILOT_OG_UNIFIED
#error HS200 requires the unified HS50 route
#endif
#if PILOT_OG_UNIFIED
#if PILOT_HS_PROFILE_LAB || PILOT_OG50_LAB || PILOT_OG4_ORDER_LAB || PILOT_OG_PROXY_TEST || PILOT_OG57_MOVIE_LAB
#error Unified routing owns its feature flags
#endif
#define PILOT_OG50_LAB 1
#define PILOT_OG4_ORDER_LAB 1
#define PILOT_OG_PROXY_TEST 1
#define PILOT_OG57_MOVIE_LAB 1
enum route4_kind { ROUTE_BASE, ROUTE_HS50, ROUTE_ORDER };
static _Atomic int route4;
static int og_route(unsigned region,unsigned fmt,unsigned fps,unsigned proxy)
{
    if (region!=1 || fps!=1 || proxy!=1) return ROUTE_BASE;
    return fmt==6 ? ROUTE_HS50 : fmt==7 ? ROUTE_ORDER : ROUTE_BASE;
}
#endif
#if PILOT_OG4_ORDER_LAB
#include "og4_order.h"
#endif
#include "og57_data.h"
#include "av_transaction.h"
#include "og_entry.h"
#if !PILOT_OG_UNIFIED && PILOT_OG4_ORDER_LAB && (PILOT_HS_PROFILE_LAB || PILOT_OG_PROXY_TEST)
#error Isolate the 4K order experiment
#endif
static _Atomic int og4_fault;
static int og4_probe; /* scoped to one read-only pass under g_state_lock */
#if PILOT_OG50_LAB
#if !PILOT_OG_UNIFIED && (PILOT_OG4_ORDER_LAB || PILOT_HS_PROFILE_LAB || PILOT_OG_PROXY_TEST)
#error Do not combine the PAL 50p trial with other encoder experiments
#endif
#include "og50_data.h"
static int pal50_active, pal50_fault;
static int use_pal50(int is57, unsigned region, unsigned fmt, unsigned fps)
{
    return !is57 && region==1 && fmt==6 && fps==1;
}
#endif
_Static_assert(sizeof OG57_RECS/sizeof OG57_RECS[0]==VM_N_RECS,"5.7K records");
static int profile57; /* protected by g_state_lock across apply and restore */

#define AVCAM_PHYS 0x401000000UL
#define CP_LO 0x108000u
#define CP_HI 0x10000000u

#ifndef PILOT_OG57_LAB
#define PILOT_OG57_LAB 1
#endif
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
static _Atomic int g_mode = VM_STOCK;
static int g_screen = 1;
static _Atomic int g_busy;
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
    int n = snprintf(line, sizeof(line), "videomodel: %s", msg);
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
    if (og4_probe) return 0;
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

    *already=0;
    if (og4_probe) return 0;
    const struct vm_rec *rows=profile57 ? OG57_RECS : OG_RECS;
    uint8_t rec[VM_REC_SIZE], want[VM_REC_BYTES], old[VM_REC_BYTES];
    int attempted=0, incomplete=0;
    for (int r=0;r<VM_N_RECS;r++) {
        rec_bytes(rows+r,variant,apply,want);
        rec_bytes(rows+r,variant,!apply,old);
        if (cp_read(addrs[r],rec,sizeof rec)) goto undo;
        for (int i=0;i<VM_REC_BYTES;i++) {
            if (rec[rows[r].offs[i]]!=old[i]) { incomplete=1; goto undo; }
            rec[rows[r].offs[i]]=want[i];
        }
        attempted=r+1;
        if (cp_write(addrs[r],rec,sizeof rec) || cp_read(addrs[r],rec,sizeof rec)) goto undo;
        for (int i=0;i<VM_REC_BYTES;i++) if (rec[rows[r].offs[i]]!=want[i]) goto undo;
    }
    if (recs_holds(addrs,variant,apply)==1) return 1;
undo:
    while (attempted) {
        int r=--attempted, source=1, target=1;
        rec_bytes(rows+r,variant,apply,want);
        rec_bytes(rows+r,variant,!apply,old);
        if (cp_read(addrs[r],rec,sizeof rec)) { incomplete=1; continue; }
        for (int i=0;i<VM_REC_BYTES;i++) {
            source &= rec[rows[r].offs[i]]==old[i];
            target &= rec[rows[r].offs[i]]==want[i];
        }
        if (source) continue;
        if (!target) { incomplete=1; continue; }
        for (int i=0;i<VM_REC_BYTES;i++) rec[rows[r].offs[i]]=old[i];
        if (cp_write(addrs[r],rec,sizeof rec) || cp_read(addrs[r],rec,sizeof rec)) { incomplete=1; continue; }
        for (int i=0;i<VM_REC_BYTES;i++) if (rec[rows[r].offs[i]]!=old[i]) incomplete=1;
    }
    return incomplete ? -93 : -33;
}

/* ---------- av-cam encoder data via /dev/mem (data tables only, no code) ---- */
static int patch_avcam(int apply, int *already)
{
    int fd = open("/dev/mem", O_RDWR);
    if (fd < 0) return -40;
    const struct vm_patch *av=profile57 ? OG57_AV : OG_AVCAM;
#if PILOT_OG4_ORDER_LAB
    struct vm_patch lab_av[sizeof OG_AVCAM / sizeof *av];
    if (!profile57
#if PILOT_OG_UNIFIED
        && route4==ROUTE_ORDER
#endif
    ) {
        if (!og4_order(lab_av,OG_AVCAM)) { close(fd); return -44; }
        av=lab_av;
    }
#endif
    const struct vm_patch *avg=profile57 ? OG57_AV_GUARDS : OG_AVCAM_GUARDS;
    size_t n=(profile57 ? sizeof OG57_AV : sizeof OG_AVCAM)/sizeof(*av);
    size_t ng=(profile57 ? sizeof OG57_AV_GUARDS : sizeof OG_AVCAM_GUARDS)/sizeof(*avg);
#if PILOT_OG50_LAB
    if (pal50_active && !profile57) {
        av=OG50_AV; avg=OG50_GUARDS;
        n=sizeof OG50_AV/sizeof *av; ng=sizeof OG50_GUARDS/sizeof *avg;
    }
#endif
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

    if (!profile57) {
        int rc=av_transaction_checked(map,base_off,span,av,n,avg,ng,apply,already,og4_probe);
        munmap(map,span);
        close(fd);
        if (rc==-45) {
            og4_fault=1;
            vlog("AV rollback incomplete; stop and recover manually");
        }
        return rc;
    }
    /* Separate legacy 5.7K path. */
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
#ifdef OG_HOST_LIBMPR
    return (uintptr_t)OG_HOST_LIBMPR;
#else
    return find_so_base("libmpr.so");
#endif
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
        if (mpr[i].len>sizeof buf) { close(memfd); return -54; }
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
    if (apply || !profile57) {
        for (size_t i = 0; i < ng; i++) {
            if (mg[i].len > sizeof buf) { close(memfd); return -54; }
            memcpy(buf, (const void *)(base + mg[i].addr), mg[i].len);
            if (memcmp(buf, mg[i].stock, mg[i].len)) { close(memfd); return -54; }
        }
    }
    *already = 0;
    if (og4_probe) { close(memfd); return 0; }
    size_t attempted=0, landed=0;
    int incomplete=0;
    for (size_t i=0;i<n;i++) {
        const struct vm_patch *p=mpr+i;
        char *a=(char *)(base+p->addr);
        const uint8_t *to=apply ? p->patch : p->stock;
        if (memcmp(a,apply ? p->stock : p->patch,p->len)) { incomplete=1; goto undo; }
        attempted=i+1;
        ssize_t wr=pwrite(memfd,to,p->len,(off_t)a);
        landed=wr>0 ? (size_t)wr : 0;
        if (i>=n-code) __builtin___clear_cache(a,a+p->len);
        if (landed!=p->len || memcmp(a,to,p->len)) goto undo;
    }
    close(memfd);
    return 1;
undo:
    for (size_t j=attempted;j>0;j--) {
        const struct vm_patch *p=mpr+j-1;
        char *a=(char *)(base+p->addr);
        const uint8_t *back=apply ? p->stock : p->patch;
        const uint8_t *to=apply ? p->patch : p->stock;
        size_t k=j==attempted ? landed : p->len;
        if (!memcmp(a,back,p->len)) continue;
        if (k>p->len || memcmp(a,to,k) || memcmp(a+k,back+k,p->len-k)) { incomplete=1; continue; }
        ssize_t wr=pwrite(memfd,back,k,(off_t)a);
        if (j-1>=n-code) __builtin___clear_cache(a,a+p->len);
        if (wr!=(ssize_t)k || memcmp(a,back,p->len)) incomplete=1;
    }
    close(memfd);
    return incomplete ? -93 : -53;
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
static _Atomic unsigned og_fmt=7;
static _Atomic unsigned og_proxy=1; /* preserve selected Sony state; no proxy setter during entry */
static unsigned og_codecs; /* allowed Sony format IDs, frozen during enforcement */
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
#if PILOT_OG_HS200_LAB
    /* HS50 shares its Sony quality bank with HS60. Only the frozen PAL
     * HS50 route with Proxy off owns this diagnostic exception. */
    if (b==&bank_hs50 && value==8) return route4==ROUTE_HS50 && og_proxy==1;
#endif
    if (b==&bank_hs50) return value==12 || value==21 || value==26;
    if (b==&bank_s24) return rec24_ok(value);
    if (b==&bank_s25) return rec25_ok(value);
    return b==&bank_s50;
}
#include "native_profile.inc"
static int route_matches(unsigned fmt,unsigned region,unsigned fps)
{
#if PILOT_OG_UNIFIED
    return profile57 || og_route(region,fmt,fps,og_proxy)==route4;
#else
    (void)fmt; (void)region; (void)fps; return 1;
#endif
}
static int og_destination(unsigned fmt,unsigned region,unsigned fps)
{
    if (!route_matches(fmt,region,fps) || !og_rate(fmt,region,fps)) return 0;
    const struct bank *b=quality_banks[fmt-6][fps];
    return og_quality(b,fx_get(b->get)());
}
static fx_set_fn orig_fmt_set,orig_fps_set,orig_rec25_set,orig_rec24_set,orig_proxy_set;
static fx_set_fn orig_hsfps,orig_hs24,orig_hs50,orig_s50;
static void hook_fmt_set(uint32_t v) {
    if (og4_fault) return;
    if (v==og_fmt) { orig_fmt_set(v); return; }
    if (v<6 || v>7) {
        toast("Restore Standard before changing codec");
        return;
    }
    if (pthread_mutex_trylock(&g_state_lock)) return;
    if (g_mode==VM_OG4K && !g_busy && !profile57 && (og_codecs & (1u<<v)) &&
        fx_get(FX_FMT_GET)()==og_fmt &&
        og_destination(v,fx_region(),fx_get(rate_banks[v-6]->get)())) {
        orig_fmt_set(v);
        if (fx_get(FX_FMT_GET)()==v) og_fmt=v;
    } else toast("Restore Standard before changing codec");
    pthread_mutex_unlock(&g_state_lock);
}
static void hook_fps_set(uint32_t v) {
    if (!og4_fault && og_fmt==7 && og_destination(7,fx_region(),v)) orig_fps_set(v);
}
static void hook_hsfps(uint32_t v) {
    if (!og4_fault && og_fmt==6 && og_destination(6,fx_region(),v)) orig_hsfps(v);
}
static int active_quality(const struct bank *b, unsigned v) {
    if (og4_fault) return 0;
    unsigned fps=fx_get(rate_banks[og_fmt-6]->get)();
    return route_matches(og_fmt,fx_region(),fps) && og_rate(og_fmt,fx_region(),fps) && quality_banks[og_fmt-6][fps]==b && og_quality(b,v);
}
static void hook_rec25_set(uint32_t v) { if (active_quality(&bank_s25,v)) orig_rec25_set(v); }
static void hook_rec24_set(uint32_t v) { if (active_quality(&bank_s24,v)) orig_rec24_set(v); }
static void hook_s50(uint32_t v) { if (active_quality(&bank_s50,v)) orig_s50(v); }
static void hook_hs24(uint32_t v) { if (active_quality(&bank_hs24,v)) orig_hs24(v); }
static void hook_hs50(uint32_t v) { if (active_quality(&bank_hs50,v)) orig_hs50(v); }
static void hook_proxy_set(uint32_t v) { if (!og4_fault && v==og_proxy) orig_proxy_set(v); }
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
static struct { uintptr_t slot, saved; } grey_rows[56];
static size_t grey_count;
static uint32_t video_inhibit(void) { return 1; }
static int video_rate_ok(int mode, unsigned format, unsigned region, unsigned fps)
{
    if (region > 1) return 0;
    /* The Sony row must match the AV map selected at entry, just like
     * the setter and the monitor. Change map only via Standard. */
    if (mode == VM_OG4K) return og_rate(format,region,fps) && route_matches(format,region,fps);
    return mode == VM_HDOS && os_rate_ok(region,fps);
}

/* Quality IDs are bank-local. A shared 25/30 or 50/60 bank stays native
 * when at least one permitted rate in this standard uses it. */
static int video_quality_ok(int mode, unsigned format, unsigned region, const struct bank *bank, unsigned value)
{
    if (!bank_item(bank,value)) return 0;
    for (unsigned fps=0; fps<5; ++fps) {
        if (!video_rate_ok(mode,format,region,fps) || quality_banks[format-6][fps] != bank) continue;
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
static int grey_codec(int mode,unsigned region,unsigned fmt,unsigned codecs,int first)
{
    const struct bank *banks[] = { &bank_format, rate_banks[fmt-6],
        quality_banks[fmt-6][0], quality_banks[fmt-6][2], quality_banks[fmt-6][4] };
    for (unsigned k=first?0:1; k<REC_LEN(banks); ++k) {
        const struct bank *b = banks[k];
        if (!b && fmt==6 && k==3) continue; /* HS has no 25/30 bank */
        if (!valid_bank(b)) goto fail;
        for (size_t i=0; i<REC_LEN(b->row) && b->row[i].va; ++i) {
            const struct bank_row *r = &b->row[i];
            if (k == 0 ? (codecs & (1u<<r->value)) != 0 : k == 1 ? video_rate_ok(mode,fmt,region,r->value) :
                video_quality_ok(mode,fmt,region,b,r->value)) continue;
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

static int grey_apply(int mode)
{
    unsigned region=fx_region(),fmt=mode==VM_OG4K ? og_fmt : 8;
    if (grey_count || region>1 || (mode!=VM_OG4K && mode!=VM_HDOS) || fmt<6 || fmt>8) return -84;
    unsigned codecs=(mode==VM_OG4K && !profile57) ? og_codecs : 0;
    codecs|=1u<<fmt;
    if (grey_codec(mode,region,fmt,codecs,1)) return -84;
    if (mode==VM_OG4K && (codecs & (1u<<(13-fmt))))
        return grey_codec(mode,region,13-fmt,codecs,0);
    return 0;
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
    if (profile57) og_proxy=1;
    if (!og_proxy_allowed(og_proxy,profile57) || fx_get(FX_PROXY_GET)()!=og_proxy ||
        *g_cell_proxy!=og_proxy) return -72;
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
    og_codecs=1u<<fmt;
#if PILOT_OG50_LAB
    /* Freeze the table choice until restore. Switching codec in PAL must go
     * through Standard so the encoder map and codec cannot diverge. */
#if PILOT_OG_UNIFIED
    if (!route_matches(fmt,region,fps)) return -74;
    pal50_active=og_proxy==1 && use_pal50(profile57,region,fmt,fps);
    if (!profile57) vlogf("4K map 0=base 1=HS50 2=order",route4);
#else
    pal50_active=use_pal50(profile57,region,fmt,fps);
#endif
    if (!profile57 && region==1) {
        if (pal50_active) vlogf(value==8 ? "HS200 LAB enforcement 422 quality" : "PAL50 HS 420 quality",(int)value);
        return 0;
    }
#endif
    /* Do not silently rewrite an inactive codec's stored fps or quality. */
    unsigned alt=13-fmt;
    if (og_proxy==1 && !profile57 && og_destination(alt,region,fx_get(rate_banks[alt-6]->get)()))
        og_codecs|=1u<<alt;
    return 0;
}

/* FX30 6.01 lcd32dsq_fx30_v1 is the rear-screen step for both tall
 * picture sizes. It is independent of clip playback and HDMI. */
#ifndef PILOT_OG57_LCD_LAB
#define PILOT_OG57_LCD_LAB 0
#endif
static int lcd_guards(void)
{
    uint8_t buf[16];
    for (size_t i=0;i<REC_LEN(OG_LCD_GUARDS);i++) {
        const struct vm_patch *g=&OG_LCD_GUARDS[i];
        if (g->len>sizeof buf || cp_read(g->addr,buf,g->len) ||
            memcmp(buf,g->stock,g->len)) return -61;
    }
    return 0;
}
#if PILOT_OG57_LCD_LAB
static int lcd57_preflight(void)
{
    if (lcd_guards()) return -61;
    for (size_t i=0;i<REC_LEN(OG_LCD);i++) {
        const struct vm_patch *p=&OG_LCD[i];
        uint8_t buf[4];
        if (p->len!=sizeof buf || cp_read(p->addr,buf,p->len) ||
            memcmp(buf,p->stock,p->len)) return -62;
    }
    return 0;
}
#endif
static int lcd_layer(int apply,int *already)
{
    if ((apply || og4_probe) && lcd_guards()) return -61;
    return cp_patch_set(OG_LCD,REC_LEN(OG_LCD),apply,already);
}

/* ---------- layer driver: apply order, restore reverse ---------- */
static int layer_pass(int apply)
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
            if (apply || og4_probe) {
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
        case L_LCD: rc=lcd_layer(apply,&already); break;
        }
        if (og4_probe) {
            if (rc<0 || already) {
                vlogf(order[idx].name,rc<0 ? rc : -96);
                return rc<0 ? rc : -96;
            }
            continue;
        }
        if (rc == 0 || rc == 1) { if (!already) done_idx[ndone++] = idx; continue; }
        vlogf(order[idx].name, rc);
        if (!profile57 && rc==-93) og4_fault=1;
        /* roll back the layers this run completed, in reverse order */
        while (ndone > 0) {
            int ridx = done_idx[--ndone];
            int al = 0;
            int undo=-99;
            switch (order[ridx].bit) {
            case L_TABLES: undo=cp_patch_set(tables, nt, !apply, &al); break;
            case L_RECS:   undo=patch_records(!apply, &al); break;
            case L_OUTSZ:  undo=cp_patch_set(out, no, !apply, &al); break;
            case L_AVCAM:  undo=patch_avcam(!apply, &al); break;
            case L_LIBMPR: undo=patch_libmpr(!apply, &al); break;
            case L_LCD:    undo=cp_patch_set(OG_LCD, sizeof(OG_LCD) / sizeof(OG_LCD[0]), !apply, &al); break;
            }
            if (!profile57 && undo<0) {
                vlogf(order[ridx].name,undo);
                og4_fault=1;
            }
        }
        return rc;
    }
    return 0;
}

/* ---------- HD oversample ---------- */
/* All layers must be on the source side before changing the first one.
 * Re-check the complete destination before claiming success. */
static int check_4k_source(int apply)
{
    og4_probe=1;
    int rc=layer_pass(apply);
    og4_probe=0;
    return rc;
}
static int og_layers(int apply)
{
    if (profile57) return layer_pass(apply);
    int rc=check_4k_source(apply);
    if (rc) return rc;
    rc=layer_pass(apply);
    if (check_4k_source(rc ? apply : !apply)) {
        og4_fault=1;
        vlog("4K layer verification failed; manual recovery required");
        return -93;
    }
    return rc;
}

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
int pilot_videomodel_mode(void)
{
    int mode=g_mode;
    return og4_fault || g_busy || recovery57 || (mode==VM_STOCK && native_pending) ? -1 : mode;
}

/* Keep the legacy mode query for existing dlsym clients. */
__attribute__((visibility("default")))
int pilot_opengate_mode(void) { return pilot_videomodel_mode(); }

static int pb_set(int enabled)
{
    int target=enabled ? 2 : 0;
    return playback(target)==target ? 0 : -1;
}

/* ---------- mutually-exclusive state machine (through stock) ----------
 * g_state_lock must be held by the caller. */
static int os_native_ready(void);
/* FX30 6.01 Rec Frame Rate parent +0x70/+0xa8, verified against stock
 * and the pinned body TOML. This is a menu availability gate, not REC telemetry. */
static int og57_switch_ok(void)
{
    const volatile uint32_t *mode=fx_ptr(0x293c9e4)();
    if (!mode) return 0;
    if (*mode==0) return 1; /* preserve Still recovery */
#if PILOT_OG57_MOVIE_LAB
    if (*mode!=1 || recovery57 || !rec_movie_context()) return 0;
    unsigned fmt=fx_get(FX_FMT_GET)();
    if (fmt!=6 && fmt!=7) return 0;
    const struct bank *rate=rate_banks[fmt-6];
    unsigned show=fmt==6 ? 0x1de4760 : 0x1de4840;
    uintptr_t parent=g_appfw+rate->parent;
    /* Parent setter may be owned by our hook on exit. Do not invoke it. */
    if (!rec_equal(parent+0x70,g_appfw+show,8) ||
        !rec_equal(parent+0xa8,g_appfw+rate->inhibit,8)) return 0;
    unsigned visible=fx_get(show)()&255u;
    if (!visible) return 0;
    unsigned inhibited=fx_get(rate->inhibit)()&255u;
    return *mode==1 && og57_context(1,visible,inhibited,
            rec_movie_context() && fmt==fx_get(FX_FMT_GET)());
#else
    return 0;
#endif
}
static int pipeline_locked(int to)
{
    /* Playback protection remains mandatory in both entry modes. */
#if !PILOT_OG57_LAB
    if (to==VM_OG57) return -95;
#endif
    if (to == g_mode) return 0;
    if (to != VM_STOCK && g_mode != VM_STOCK) return -86;
    if (to==VM_OG57 || g_mode==VM_OG57) {
        if (!og_resolve_cells()) return -77;
        if (!og57_switch_ok()) return -88;
    }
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
            int check=check_4k_source(0);
            if (check) { og4_fault=1; return check; }
            int prc = pb_set(0);
            if (prc) {
                og4_fault=1;
                vlogf("playback restore failed", prc);
                toast(prc == -1 ? "Check Playback and Display" : "Playback state mismatch");
                return -100 + prc;
            }
        }
        if (enforcement_restore()) { og4_fault=1; return -84; }
        int rc = og_layers(0);
        if (rc) {
            /* Only re-pair after a verified reversal. Unknown state stays off. */
            if (og4_fault || check_4k_source(0) ||
                enforcement_apply() || pb_set(1)) og4_fault=1;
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
        if (!rc && !og57_switch_ok()) rc=-88;
#if PILOT_OG57_LCD_LAB
        if (!rc) rc=lcd57_preflight();
#endif
        if (!rc && playback(58)!=1) rc=-89;
        if (rc) { profile57=0; return rc; }
        g_screen=PILOT_OG57_LCD_LAB;
        vlogf("5.7K LCD 3:2 requested; playback blocked",g_screen);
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
        vlogf("4K LCD 3:2 requested",screen);
        int rc = og_prepare_settings();
        if (!rc) rc = og_layers(1);
        if (!rc) {
            rc = enforcement_apply();
            if (rc) {
                if (enforcement_restore()) og4_fault=1;
                int rrc = og_layers(0);
                if (rrc) { og4_fault=1; vlogf("enforcement rollback layers", rrc); }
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
                if (pb_set(0)) og4_fault=1;
                if (enforcement_restore()) og4_fault=1;
                int rrc = og_layers(0);
                if (rrc) { og4_fault=1; vlogf("playback rollback layers", rrc); }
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

/* Do not run native setters with the OG hooks or HD grey rows installed. */
enum og_verdict { OG_WAIT, OG_CONFIRMED, OG_UNCHANGED, OG_INVALID };
struct og_tracker { struct rec_state last; unsigned samples; };
static struct og_tracker og_track;
static unsigned og_failures,og_paused;
static int transition_locked(int to)
{
    if (og4_fault) return -45;
    if (g_mode==VM_STOCK && to==VM_OG4K) {
        og_track.samples=0; og_failures=0; og_paused=0;
    }
#if PILOT_OG50_LAB
    if (pal50_fault) return -45;
#endif
    if (g_mode==VM_STOCK && native_pending && to!=VM_STOCK) return -92;
    int rc=0;
    struct rec_state target={0};
    int entering4=g_mode==VM_STOCK && to==VM_OG4K;
    if (g_mode==VM_STOCK && (to==VM_OG4K || to==VM_HDOS)) {
        if (to==VM_OG4K) {
            int screen=playback(-1);
            if (screen<0) return -87;
#if PILOT_OG_UNIFIED
            /* Freeze one AV design before any native setter. A later bank
             * change may abort entry, never swap tables during restoration. */
            struct rec_state a,b;
            unsigned proxy=g_cell_proxy ? *g_cell_proxy : 2;
            if (proxy>1 || !rec_snapshot_proxy(&a,proxy) || !rec_snapshot_proxy(&b,proxy) ||
                !same_record(&a,&b) || *g_cell_proxy!=proxy) return -90;
            if (hs50_color_risk(&a)) {
#if PILOT_OG_HS200_LAB
                if (og_route(a.region,a.fmt,a.fps,proxy)!=ROUTE_HS50) return -97;
                vlog("HS200 LAB preflight PAL HS50 q8 422 10bit proxy=off; color risk");
#else
                return -97;
#endif
            }
            route4=og_route(a.region,a.fmt,a.fps,proxy);
            pal50_active=route4==ROUTE_HS50;
#endif
#if !PILOT_OG50_LAB || PILOT_OG_UNIFIED
            /* Reject foreign layers before native_begin can change a Sony bank.
             * The older PAL50 experiment selects its table after native_begin. */
            g_screen=screen;
            rc=check_4k_source(1);
            if (rc) return rc;
#endif
        }
        og_proxy=1;
#if PILOT_OG_PROXY_TEST
        if (to==VM_OG4K && g_cell_proxy && *g_cell_proxy==0) {
            /* No codec conversion or synthetic proxy dimensions. A preselected
             * tuple must already pass the regular 4K whitelist. */
            struct rec_state before;
            if (!rec_snapshot_proxy(&before,0) || !rec_snapshot_proxy(&target,0) ||
                !same_record(&before,&target) || *g_cell_proxy!=0 ||
                !og_rate(target.fmt,target.region,target.fps) ||
                !og_quality(rec_bank(&target,2),target.quality)) return -72;
            og_proxy=0;
            native_saved=before;
            vlog("4K retaining Sony Proxy ON; no proxy geometry change");
        } else
#endif
        {
            rc=native_begin(to);
            if (!rc && !rec_snapshot(&target)) rc=-91;
        }
        if (rc) vlogf("native prepare failed",rc);
        else {
            char line[140];
            snprintf(line,sizeof line,"Sony saved region=%u fmt=%u fps=%u q=%u; target fmt=%u fps=%u",
                     native_saved.region,native_saved.fmt,native_saved.fps,native_saved.quality,
                     target.fmt,target.fps);
            vlog(line);
        }
    }
    if (!rc) rc=pipeline_locked(to);
    if (!rc && entering4 && g_mode==VM_OG4K) native_commit_4k(&target);
    if (og4_fault) return -45;
    if (g_mode==VM_STOCK && native_pending) {
        /* Automatic monitor exits never replay native settings in the background. */
        if (!g_busy || grey_count || native_restore()) {
            vlog("pipeline stock; Sony restore pending: Movie > Standard");
            return -92;
        }
        vlog(native_keep_4k ? "Standard: kept compatible Sony format/rate/quality" :
                             "native format/rate/quality restored");
    }
    return rc;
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

/* The Sony menu can commit a different bank after its setter returns. Only
 * adopt a tuple that is stable, allowed at entry and legal in that bank.
 * This worker confirms Sony settings, not the dimensions of a captured file. */
static enum og_verdict og_sample(struct og_tracker *t,const struct rec_state *s,
                                 unsigned region,unsigned codecs)
{
    if (!s) { t->samples=0; return OG_WAIT; }
    if (s->fmt<6 || s->fmt>7 || !(codecs & (1u<<s->fmt)) || s->region!=region ||
        !route_matches(s->fmt,region,s->fps) || !og_rate(s->fmt,region,s->fps) || !og_quality(rec_bank(s,2),s->quality)) {
        t->samples=0;
        return OG_INVALID;
    }
    if (!t->samples || !same_record(&t->last,s)) {
        t->last=*s; t->samples=1; return OG_WAIT;
    }
    if (t->samples==2) return OG_UNCHANGED;
    t->samples=2;
    return OG_CONFIRMED;
}

static void og_report(const char *tag,const struct rec_state *s)
{
    char line[144];
    snprintf(line,sizeof line,"%s region=%u fmt=%u fps=%u quality=%u proxy=%u allowed=%x",
             tag,s->region,s->fmt,s->fps,s->quality,*g_cell_proxy,og_codecs);
    vlog(line);
}

static void monitor_enforce_locked(void)
{
    if (!og_resolve_cells()) return;
    if (*g_cell_expo==2u) {
        vlog_state("monitor sq-detected");
        int rc=transition_locked(VM_STOCK);
        vlogf("monitor sq rollback",rc);
        toast(rc== -92 ? "Exit S&Q, select Standard in Movie" : "Check Standard after S&Q");
        return;
    }
    const volatile uint32_t *movie=fx_ptr(0x293c9e4)();
    if (!movie || *movie!=1) {
        if (!og_paused) vlog("4K readback paused outside Movie");
        og_paused=1; og_track.samples=0; og_failures=0;
        return;
    }
    if (og_paused) vlog("Movie re-entry: checking 4K settings");
    og_paused=0;
    struct rec_state s={fx_region(),fx_get(FX_FMT_GET)(),UINT32_MAX,UINT32_MAX};
    if (s.fmt==6 || s.fmt==7) {
        s.fps=fx_get(rate_banks[s.fmt-6]->get)();
        const struct bank *q=rec_bank(&s,2);
        if (q) s.quality=fx_get(q->get)();
    }
    /* A setter and its backing cell need not commit in the same tick. */
    if (s.fmt!=*g_cell_fmt || s.region!=fx_region() || *movie!=1) {
        og_track.samples=0; og_failures=0; return;
    }
    enum og_verdict v=og_sample(&og_track,&s,native_saved.region,
                               *g_cell_proxy==og_proxy ? og_codecs : 0);
    if (v==OG_INVALID) {
        if (!og_failures) og_report("4K incompatible",&s);
        if (++og_failures>=3) {
            og_report("4K rollback",&s);
            int rc=transition_locked(VM_STOCK);
            vlogf("monitor failure rollback",rc);
            toast(rc== -92 ? "Select Standard in Movie to restore" : "Check 4K mode and Sony settings");
            og_failures=0;
        }
        return;
    }
    og_failures=0;
    if (v==OG_CONFIRMED) {
        og_fmt=s.fmt;
        og_report("4K Sony settings confirmed",&s);
#if PILOT_OG_HS200_LAB
        if (hs50_color_risk(&s)) {
            vlog("HS200 LAB stable Sony readback; check color and clip manually");
            toast(pilot_ui_get_language()==1 ? "HS 200M 测试：注意偏色" : "HS200 test: check color");
            return;
        }
#endif
        toast("4K settings OK; verify 3:2 on LCD");
    }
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
    for (;;) {
        usleep(150000);
        pthread_mutex_lock(&g_state_lock);
#ifdef PILOT_OG_QEMU_TEST
        qemu_control_locked();
#endif
        if (!og4_fault && g_enforcer_enabled && g_mode==VM_OG4K) monitor_enforce_locked();
        pthread_mutex_unlock(&g_state_lock);
    }
    return NULL;
}

/* ---------- menu ---------- */
#if PILOT_OG_INTENT_LAB
/* A preference, never evidence about the running pipeline. Match the entire
 * versioned record, including redundant mode bytes. No saved patch data. */
static _Atomic int saved_gate;
static const char intent_stock[]="OG1:OFF:OFF";
static const char intent_4[]="OG1:4KG:4KG";
static const char intent_57[]="OG1:57G:57G";
static int intent_load(void)
{
    const PilotFileApi *f=g_api ? g_api->file : NULL;
    char buf[sizeof intent_stock]; size_t n=0;
    if (!f || f->struct_size<offsetof(PilotFileApi,read_bytes)+sizeof f->read_bytes ||
        !f->read_bytes || f->read_bytes(f,"og.pref",buf,sizeof buf,&n)!=PILOT_STATUS_OK ||
        n!=sizeof intent_stock-1) return -1;
    if (!memcmp(buf,intent_4,n)) return VM_OG4K;
    if (!memcmp(buf,intent_57,n)) return VM_OG57;
    if (!memcmp(buf,intent_stock,n)) return VM_STOCK;
    return -1;
}
static int intent_read(void)
{
    int m=intent_load();
    return m<0 ? VM_STOCK : m;
}
static int intent_save(int mode)
{
    const PilotFileApi *f=g_api ? g_api->file : NULL;
    if (mode==VM_HDOS) mode=VM_STOCK;
    const char *record=mode==VM_OG4K ? intent_4 : mode==VM_OG57 ? intent_57 : intent_stock;
    if (!f || f->struct_size<offsetof(PilotFileApi,write_bytes)+sizeof f->write_bytes ||
        !f->read_bytes || !f->write_bytes ||
        f->write_bytes(f,"og.pref",record,sizeof intent_stock-1)!=PILOT_STATUS_OK ||
        intent_load()!=mode) return 0;
    saved_gate=mode;
    return 1;
}
#endif
static void set_video_standard(uint32_t region);
/* Picker order differs from legacy mode IDs (HD=2, 5.7K=3). */
static const int video_modes[] = { VM_STOCK, VM_OG4K, VM_OG57, VM_HDOS };
static int video_index(int mode)
{
    for (size_t i=0;i<REC_LEN(video_modes);++i)
        if (video_modes[i]==mode) return (int)i;
    return 0;
}
static void on_video_mode(PilotUiOption *opt, void *user)
{
    (void)user;
    if (!opt) return;
    if ((unsigned)opt->value>=REC_LEN(video_modes)) {
        set_video_standard(UINT32_MAX); /* status row is not a mode */
        return;
    }
    int desired=video_modes[opt->value];
    if (pthread_mutex_trylock(&g_state_lock)) { set_video_standard(UINT32_MAX); return; }
    g_busy=1; vlogf("mode request",desired);
    int rc;
    if (desired!=VM_STOCK && !og_resolve_cells()) rc=-77;
    else if (desired!=VM_STOCK && fx_region()>=2) rc=-79;
    else rc=transition_locked(desired);
#if PILOT_OG_INTENT_LAB
    int save_failed=!rc && !intent_save(desired);
    if (save_failed) vlog("OG preference write/readback failed; check card");
#endif
    g_busy=0; set_video_standard(g_cell_region ? *g_cell_region : UINT32_MAX);
    pthread_mutex_unlock(&g_state_lock);
    if (rc==0) {
#if PILOT_OG_INTENT_LAB
        if (save_failed) toast("Mode set; preference not saved");
        else
#endif
        if (desired==VM_OG57) toast("5.7K recording only; playback blocked");
        else if (desired==VM_OG4K) toast("Checking 4K OG settings...");
        else if (desired==VM_HDOS) toast(pilot_ui_get_language()==1 ? "1080P超采 - XAVC S HD" : "HD Oversampling - XAVC S HD");
        else toast("Video mode: stock");
        vlogf("mode switched to",desired);
    } else {
        if (og4_fault) toast("OG fault: stop; manual recovery required");
        else if (rc==-97) toast(pilot_ui_get_language()==1 ? "HS 50p 200M 偏色，请换规格" : "HS50 200M color fault: change preset");
        else if (rc==-90) toast("Use Movie mode, Proxy off, exit S&Q");
        else if (rc==-91) toast("Sony rejected format, fps or bitrate");
        else if (rc==-92) toast("Restore pending: retry Standard in Movie");
        else if (rc==-79) toast("Select a supported video region");
        else if (rc==-72) toast("Check proxy and preset compatible 4K settings");
        else if (rc==-88) toast("5.7K mode busy; use Still to recover");
        else if (rc==-61 || rc==-62) toast("LCD state mismatch; check Standard");
        else if (rc==-89) toast("Playback guard unavailable; check module");
        else if (rc==-95) toast("5.7K pending camera validation");
        else if (rc==-94) toast("5.7K failed. Restore Standard in Still");
        else if (rc==-86) toast("Restore Standard first");
        else if (rc==-85) toast("Use Standard and XAVC S HD up to 60p");
        else if (rc==-77) toast("Open Gate refused: appFw cells not ready");
        else toast("Video mode failed - check settings");
        vlogf("mode switch failed",rc);
    }
}

#ifdef PILOT_HS_PROFILE_LAB
#include "hs_profile.inc"
#endif

static int os_native_ready(void)
{
    if (og4_fault || g_mode!=VM_STOCK || !g_appfw || !valid_bank(&bank_format) ||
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

static const char *const k_video_mode_choices[] = {
    "Standard", "4K Open Gate", "5.7K Open Gate (Test)", "HD Oversampling",
    "Pending: Movie > Standard"
};
static PilotUiOption g_opts[] = {
    {.label="Video Mode", .kind=PILOT_UI_OPT_ENUM, .value=VM_STOCK,
     .choices=k_video_mode_choices, .choice_count=4, .on_change=on_video_mode},
};

static void video_language(int language) { (void)language; }

/* Only UI-thread callers update the registered rows. on_apply rechecks the
 * live standard under the transaction lock before any mode change. */
static void set_video_standard(uint32_t region)
{
    (void)region;
    int mode=g_mode;
    int pending=mode==VM_STOCK && native_pending;
#if PILOT_OG_INTENT_LAB
    static const char *const wait4[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling","4K OG: not applied"};
    static const char *const wait57[]={"Standard","4K Open Gate","5.7K Open Gate (Test)","HD Oversampling","5.7K OG: not applied"};
    static const char *const cn4[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采","4K OG 待应用"};
    static const char *const cn57[]={"标准","4K OpenGate","5.7K OpenGate-测","1080P超采","5.7K OG 待应用"};
    int want=saved_gate;
    g_opts[0].choices=k_video_mode_choices;
    if (mode==VM_STOCK && !pending && !og4_fault && !recovery57 && want) {
        g_opts[0].choices=want==VM_OG4K ? wait4 : wait57;
        if (pilot_ui_get_language()==1) g_opts[0].choices=want==VM_OG4K ? cn4 : cn57;
        pending=1; /* display only: select a real mode to run its normal checks */
    }
#endif
    g_opts[0].choice_count=REC_LEN(video_modes)+pending;
    g_opts[0].value=pending ? (int)REC_LEN(video_modes) : video_index(mode);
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
        api->cp_mem->struct_size < offsetof(PilotCpMemApi, patch_async) + sizeof(api->cp_mem->patch_async) ||
        !api->cp_mem->read || !api->cp_mem->write)
        return PILOT_STATUS_UNSUPPORTED;
    g_api = api;
    cp = api->cp_mem;
#ifdef PILOT_OG_QEMU_TEST
    const char *module_name = "opengate.so";
#else
    const char *module_name = "pilot_videomodel.so";
#endif
#if PILOT_OG_INTENT_LAB
    saved_gate=intent_read();
    vlogf("saved OG choice only; manual apply",saved_gate);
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
#if PILOT_OG_UNIFIED
    vlog("OG v4 unified: PAL HS50 / S50 order / proxy base / Movie57; map-locked rows");
#elif PILOT_OG4_ORDER_LAB
    vlog("OG4 order=1 HS_profile=0 proxy_lab=0 OG50=0");
#else
    vlog("OG4 order=0");
#endif
#if PILOT_OG_HS200_LAB
    vlog("HS200 LAB enabled: 4K OG PAL HS50 422 q8 Proxy off only");
#endif
    vlogf("OG57",PILOT_OG57_LAB);
    vlogf("OG57 Movie lab",PILOT_OG57_MOVIE_LAB);
#if PILOT_OG50_LAB
    vlog("PAL50 lab on");
#endif
#ifdef PILOT_HS_PROFILE_LAB
    vlog("HS profile lab on");
#endif
#if PILOT_OG_PROXY_TEST
    vlog("4K proxy lab: preserve native setting; geometry unverified");
#endif
    vlog("ready (Sony bank readback v3; explicit restore)");
    return st;
}
