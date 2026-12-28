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
#if (PILOT_OG_HS100_LAB || PILOT_OG_HS200_LAB) && !PILOT_OG_UNIFIED
#error HS 50p 422 experiments require the unified PAL route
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
#include "og_si_data.h"
#if !PILOT_OG_UNIFIED && PILOT_OG4_ORDER_LAB && (PILOT_HS_PROFILE_LAB || PILOT_OG_PROXY_TEST)
#error Isolate the 4K order experiment
#endif
/* og_xavcsi_fx30_601 is an additive layer over the 4K OG tables.  Fold it
 * into the active table, deduplicating byte-identical sites (OG50 already
 * carries the PAL 25p/23.98p S-I rows); any conflicting duplicate refuses. */
static size_t vm_patch_merge(struct vm_patch *dst,const struct vm_patch *a,size_t na,
                             const struct vm_patch *b,size_t nb)
{
    size_t n=0;
    for (size_t i=0;i<na;i++) dst[n++]=a[i];
    for (size_t i=0;i<nb;i++) {
        size_t j=0;
        for (;j<n;j++) if (dst[j].addr==b[i].addr) break;
        if (j<n) {
            if (dst[j].len!=b[i].len || memcmp(dst[j].stock,b[i].stock,b[i].len) ||
                memcmp(dst[j].patch,b[i].patch,b[i].len)) return (size_t)-1;
            continue;
        }
        dst[n++]=b[i];
    }
    return n;
}
static _Atomic int og4_fault;
static int og4_probe; /* scoped to one read-only pass under g_state_lock */
#if PILOT_OG50_LAB
#if !PILOT_OG_UNIFIED && (PILOT_OG4_ORDER_LAB || PILOT_HS_PROFILE_LAB || PILOT_OG_PROXY_TEST)
#error Do not combine the PAL 50p trial with other encoder experiments
#endif
#include "og50_data.h"
static int pal50_active, pal50_fault;
#if !PILOT_OG_UNIFIED
static int use_pal50(int is57, unsigned region, unsigned fmt, unsigned fps)
{
    return !is57 && region==1 && fmt==6 && fps==1;
}
#endif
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

/* FX30 6.01 Sony step boundary hooks, derived offline from the pinned stock
 * appFw.so with Arcane Lantern's steps.py at 709800d5.  The slots are the
 * run pointers in the sequence_mode_transition / sequence_set_movie_format /
 * sequence_set_movie_rec_param class tables.  They are RAM-only vtable hooks;
 * no Sony instruction byte is patched. */
#define FX_SYSMODE_PTR       0x292fe28u
#define FX_MODE_IN           0x822adacu
#define FX_STEP_MODE_TO      0xf6d8u
#define FX_STEP_MODE_SLOT    0x46ee0b0u
#define FX_STEP_FORMAT_SLOT  0x46f47b8u
#define FX_STEP_REC_SLOT     0x46f4808u
#define FX_STEP_MODE_RUN     0x2d2e808u
#define FX_STEP_FORMAT_RUN   0x2d94ca0u
#define FX_STEP_REC_RUN      0x2d94da0u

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
    const struct vm_patch *av, *avg;
    size_t n, ng;
    struct vm_patch merged[520], merged_g[64];
    if (profile57) {
        av=OG57_AV; avg=OG57_AV_GUARDS;
        n=sizeof OG57_AV/sizeof *av;
        ng=sizeof OG57_AV_GUARDS/sizeof *avg;
    } else {
        const struct vm_patch *base, *baseg;
        size_t bn, bng;
#if PILOT_OG50_LAB
        if (pal50_active) {
            base=OG50_AV; bn=sizeof OG50_AV/sizeof *base;
            baseg=OG50_GUARDS; bng=sizeof OG50_GUARDS/sizeof *baseg;
        } else
#endif
        {
            base=OG_AVCAM; bn=sizeof OG_AVCAM/sizeof *base;
            baseg=OG_AVCAM_GUARDS; bng=sizeof OG_AVCAM_GUARDS/sizeof *baseg;
        }
#if PILOT_OG4_ORDER_LAB
        /* Issue #29: rewrite the 16-byte memory-order patch at 0x3926e8 on a
         * copy; the generated tables themselves stay immutable. */
        struct vm_patch ordered[520];
        int ordered_ok =
#if PILOT_OG50_LAB
            pal50_active ? og_order_copy(ordered,base,bn) :
#endif
            og4_order(ordered,OG_AVCAM);
        if (!ordered_ok) { close(fd); return -44; }
        base=ordered;
#endif
        n=vm_patch_merge(merged,base,bn,OG_SI_AV,sizeof OG_SI_AV/sizeof *OG_SI_AV);
        if (n==(size_t)-1) { close(fd); return -44; }
        ng=vm_patch_merge(merged_g,baseg,bng,OG_SI_AV_GUARDS,
                          sizeof OG_SI_AV_GUARDS/sizeof *OG_SI_AV_GUARDS);
        if (ng==(size_t)-1) { close(fd); return -44; }
        av=merged; avg=merged_g;
    }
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

