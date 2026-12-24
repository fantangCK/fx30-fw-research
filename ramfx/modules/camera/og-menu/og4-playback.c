// SPDX-License-Identifier: GPL-3.0-only
/* FX30 6.01. Default builds expose only the read-only playback probe.
   Retain the transaction for offline fixture tests only. */
#define _GNU_SOURCE
#include <errno.h>
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include "menu-log.h"
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
#include "../capture/playback/pb-data.h"

#define AVCAM_PHYS 0x401000000ULL
#define AD_PAGE 0x1000UL

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define PB_CAP COUNT(pb_sites_aspect)
_Static_assert(PB_NPAGES == 3 && COUNT(pb_sites_fmt) <= PB_CAP &&
               COUNT(pb_sites_dec) <= PB_CAP && COUNT(pb_data) == PB_ND,
               "playback table layout changed");

struct pb_ctx {
    int fd, apply;
    volatile u8 *code[PB_NPAGES], *data;
    void *reservation[PB_NPAGES];
    u8 do_code[PB_NPAGES][PB_CAP], do_data[PB_ND];
};

#ifdef RAMFX_RELEASE
#define PB_RESTART(detail) "Cold Boot Required"
#else
#define PB_RESTART(detail) detail
#endif
static char pb_reason[32];
const char *ramfx_og_playback_detail(void) { return pb_reason; }

static int fail_at(int code, const char *stage, u32 off, long expected, long actual)
{
    int err = errno;
#ifdef RAMFX_RELEASE
    (void)code;
    snprintf(pb_reason, sizeof(pb_reason), "Playback Failed");
#else
    snprintf(pb_reason, sizeof(pb_reason), "PB-E%02d @%X", code, off);
#endif
    MENU_LOG("RAMFX_PB %s stage=%s page=%x off=%x expected=%lx actual=%lx rc=-1 errno=%d\n",
            pb_reason, stage, off & ~4095u, off, (unsigned long)expected,
            (unsigned long)actual, actual < 0 ? err : 0);
    return 0;
}

static int pb_eq(const u8 *a, const volatile u8 *b, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static int pb_kview(const struct pb_ctx *ctx, u64 off, u8 *out, u32 len)
{
    MENU_LOG("RAMFX_PB begin read off=%lx len=%u\n", (unsigned long)off, len);
    ssize_t n = pread(ctx->fd, out, len, (off_t)(AVCAM_PHYS + off));
    return n == len || fail_at(2, "pread", off, len, n);
}

#ifdef RAMFX_PB_FIXTURE
static void pb_sync_all(struct pb_ctx *ctx) { (void)ctx; }
#endif

static u32 pb_word(const u8 *p)
{
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static int pb_code_pass1(struct pb_ctx *ctx, u32 p)
{
    const u32 page = pb_pages[p];
    const struct pb_site *sites = pb_site_tables[p];
    const u8 count = pb_site_counts[p];
    volatile u8 *mem = ctx->code[p];
    u8 kernel[AD_PAGE];
    if (!pb_kview(ctx, page, kernel, AD_PAGE))
        return 0;
    for (u64 i = 0; i < AD_PAGE; i++) {
        int in_site = 0;
        if (mem[i] != kernel[i])
            return fail_at(3, "map", page+i, kernel[i], mem[i]);
        for (u64 j = 0; j < count; j++)
            if (page + i >= sites[j].off && page + i < sites[j].off + 4)
                in_site = 1;
        if (!in_site && kernel[i] != pb_guards[p][i])
            return fail_at(4, "guard", page+i, pb_guards[p][i], kernel[i]);
    }
    for (u64 i = 0; i < count; i++) {
        const struct pb_site *site = sites + i;
        u8 word[4];
        const u8 *from = ctx->apply ? site->stock : site->changed;
        const u8 *to = ctx->apply ? site->changed : site->stock;
        ctx->do_code[p][i] = 0;
        if (site->off < page || site->off - page > AD_PAGE - 4 || (site->off & 3))
            return fail_at(5, "bounds", site->off, page, site->off);
        if (!pb_kview(ctx, site->off, word, 4))
            return 0;
        if (!pb_eq(word, mem + (site->off - page), 4))
            return fail_at(3, "site-map", site->off, pb_word(kernel + (site->off-page)), pb_word(word));
        if (pb_eq(from, mem + (site->off - page), 4))
            ctx->do_code[p][i] = 1;
        else if (!pb_eq(to, mem + (site->off - page), 4))
            return fail_at(5, "site", site->off, pb_word(site->stock), pb_word(word));
    }
    return 1;
}

static int pb_data_pass1(struct pb_ctx *ctx)
{
    volatile u8 *mem = ctx->data;
    for (u64 i = 0; i < PB_ND; i++) {
        const struct pb_drow *row = pb_data + i;
        u8 kernel[16];
        const u8 *from = ctx->apply ? row->stock : row->changed;
        const u8 *to = ctx->apply ? row->changed : row->stock;
        ctx->do_data[i] = 0;
        if (!row->len || row->len > 16 || row->off < PB_DATA_PAGE || row->off - PB_DATA_PAGE > AD_PAGE - row->len)
            return fail_at(6, "bounds", row->off, 16, row->len);
        if (row->kind && (row->len != 4 || (row->off & 3)))
            return fail_at(6, "alignment", row->off, 4, row->len);
        if (!pb_kview(ctx, row->off, kernel, row->len))
            return 0;
        for (u32 j = 0; j < row->len; j++) {
            u8 seen = mem[row->off - PB_DATA_PAGE + j];
            if (kernel[j] != seen)
                return fail_at(3, "data-map", row->off+j, kernel[j], seen);
            if (!row->kind && kernel[j] != row->stock[j])
                return fail_at(6, "data-guard", row->off+j, row->stock[j], kernel[j]);
        }
        if (!row->kind) continue;
        if (pb_eq(from, mem + (row->off - PB_DATA_PAGE), 4))
            ctx->do_data[i] = 1;
        else if (!pb_eq(to, mem + (row->off - PB_DATA_PAGE), 4))
            return fail_at(6, "data", row->off, pb_word(row->stock), pb_word(kernel));
    }
    return 1;
}

/* Return the observed state. Never normalize a partially changed image. */
#ifdef RAMFX_PB_EXACT

/* BEGIN inlined implementation: pb-geometry.c */
/* Explicit second stage. Keep decoder-only and compatibility states distinct. */
#include "pb-exact.h"
static unsigned exact_page(u32 off) { return off < pb_pages[1] ? 0 : 2; }

static int exact_check(struct pb_ctx *c, unsigned p, unsigned *changed)
{
    u8 buf[AD_PAGE];
    u32 base = pb_pages[p];
    if (!pb_kview(c,base,buf,AD_PAGE)) return 0;
    for (unsigned j=0;j<AD_PAGE;j++)
        if (buf[j]!=c->code[p][j])
            return fail_at(3,"page-map",base+j,buf[j],c->code[p][j]);
    for (unsigned i=0;i<COUNT(exact_words);i++) {
        u32 off=exact_words[i].off;
        if (exact_page(off)!=p) continue;
        if ((off&3) || off-base>AD_PAGE-4 || (i && exact_words[i-1].off>=off))
            return fail_at(1,"geometry-table",off,base,off);
        u32 j=off-base;
        if (pb_word(buf+j)==exact_words[i].value) {
            (*changed)++;
            memcpy(buf+j,pb_guards[p]+j,4);
        }
    }
    for (unsigned j=0;j<AD_PAGE;j++)
        if (buf[j]!=pb_guards[p][j])
            return fail_at(4,"geometry-guard",base+j,pb_guards[p][j],buf[j]);
    return 1;
}


/* END inlined implementation: pb-geometry.c */
#endif
static int pb_state(struct pb_ctx *ctx)
{
    const size_t lengths[] = {COUNT(pb_sites_fmt), COUNT(pb_sites_dec), COUNT(pb_sites_aspect)};
    u32 changed = 0, total = 0;
#ifdef RAMFX_PB_EXACT
    unsigned geometry = 0;
#endif
#ifdef RAMFX_AVDEC8K_TEST
    if (pb_site_tables[1] != pb_sites_dec || pb_pages[1] != 0x217000 ||
        pb_data[0].off != 0xbf6570 || !pb_data[0].kind || pb_data[0].len != 4)
        return fail_at(1,"decoder-layout",0,1,0)-1;
    for (u32 i=1; i<PB_ND; i++)
        if (pb_data[i].kind) return fail_at(1,"decoder-layout",pb_data[i].off,0,1)-1;
#endif
    ctx->apply = 0;
    for (u32 p = 0; p < PB_NPAGES; p++) {
        if (pb_site_counts[p] != lengths[p])
            return fail_at(1, "count", pb_pages[p], lengths[p], pb_site_counts[p]) - 1;
#ifdef RAMFX_PB_EXACT
        if (p!=1) {
            if (!exact_check(ctx,p,&geometry)) return -1;
            continue;
        }
#endif
        if (!pb_code_pass1(ctx, p)) return -1;
        for (u32 i = 0; i < pb_site_counts[p]; i++) {
#ifdef RAMFX_AVDEC8K_TEST
            if (p != 1) {
                if (ctx->do_code[p][i])
                    return fail_at(7,"foreign-site",pb_site_tables[p][i].off,0,1)-1;
                continue;
            }
#endif
            changed += ctx->do_code[p][i];
            total++;
        }
    }
    if (!pb_data_pass1(ctx)) return -1;
    for (u32 i = 0; i < PB_ND; i++) {
        changed += ctx->do_data[i];
        total += !!pb_data[i].kind;
    }
#ifdef RAMFX_PB_EXACT
    if (geometry) {
        if (geometry==COUNT(exact_words) && changed==total) return 2;
        return fail_at(7,"geometry-mixed",0,COUNT(exact_words),geometry)-1;
    }
#endif
    if (changed && changed != total) {
        fail_at(7, "mixed", 0, total, changed);
        strcpy(pb_reason, PB_RESTART("PB-E07 Mixed state"));
        return -1;
    }
    return !!changed;
}

#ifdef RAMFX_PB_FIXTURE
static int pb_is(volatile u8 *mem, u64 page, const struct pb_ctx *ctx, u64 off, const u8 *want)
{
    u8 kernel[4];
    return pb_eq(want, mem + (off - page), 4) && pb_kview(ctx, off, kernel, 4) && pb_eq(want, kernel, 4);
}

static int pb_write_code(struct pb_ctx *ctx)
{
    for (u32 p = 0; p < PB_NPAGES; p++) {
        const struct pb_site *sites = pb_site_tables[p];
        for (u64 i = 0; i < pb_site_counts[p]; i++) {
            const struct pb_site *site = sites + i;
            const u8 *to = ctx->apply ? site->changed : site->stock;
            if (ctx->do_code[p][i] != 1)
                continue;
            ctx->do_code[p][i] = 2;
            *(volatile u32 *)(ctx->code[p] + (site->off - pb_pages[p])) = pb_word(to);
            if (!pb_is(ctx->code[p], pb_pages[p], ctx, site->off, to))
                return fail_at(9, "code", site->off, pb_word(to), -1);
        }
    }
    return 1;
}

static int pb_write_data(struct pb_ctx *ctx)
{
    for (u64 i = 0; i < PB_ND; i++) {
        const struct pb_drow *row = pb_data + i;
        const u8 *to = ctx->apply ? row->changed : row->stock;
        if (ctx->do_data[i] != 1)
            continue;
        ctx->do_data[i] = 2;
        *(volatile u32 *)(ctx->data + (row->off - PB_DATA_PAGE)) = pb_word(to);
        if (!pb_is(ctx->data, PB_DATA_PAGE, ctx, row->off, to))
            return fail_at(9, "data", row->off, pb_word(to), -1);
    }
    return 1;
}

static int pb_undo(struct pb_ctx *ctx)
{
    int ok = 1;
    for (u64 i = 0; i < PB_ND; i++) {
        const struct pb_drow *row = pb_data + i;
        const u8 *from = ctx->apply ? row->stock : row->changed;
        if (ctx->do_data[i] != 2)
            continue;
        *(volatile u32 *)(ctx->data + (row->off - PB_DATA_PAGE)) = pb_word(from);
        if (!pb_is(ctx->data, PB_DATA_PAGE, ctx, row->off, from))
            ok = 0;
    }
    for (u32 p = 0; p < PB_NPAGES; p++) {
        const struct pb_site *sites = pb_site_tables[p];
        for (u64 i = 0; i < pb_site_counts[p]; i++) {
            const struct pb_site *site = sites + i;
            const u8 *from = ctx->apply ? site->stock : site->changed;
            if (ctx->do_code[p][i] != 2)
                continue;
            *(volatile u32 *)(ctx->code[p] + (site->off - pb_pages[p])) = pb_word(from);
            if (!pb_is(ctx->code[p], pb_pages[p], ctx, site->off, from))
                ok = 0;
        }
    }
    return ok;
}

static int pb_run(struct pb_ctx *ctx)
{
    int target = ctx->apply;
    int state = pb_state(ctx);
    ctx->apply = target;
    if (state < 0 || state == target) return state < 0 ? -1 : 0;
    u32 todo = 0;
    int ok;
    for (u32 p = 0; p < PB_NPAGES; p++)
        if (!pb_code_pass1(ctx, p))
            return -1;
    if (!pb_data_pass1(ctx))
        return -1;
    for (u32 p = 0; p < PB_NPAGES; p++)
        for (u64 i = 0; i < pb_site_counts[p]; i++)
            todo += ctx->do_code[p][i] == 1;
    for (u64 i = 0; i < PB_ND; i++)
        todo += ctx->do_data[i] == 1;
    pb_sync_all(ctx);
    if (!todo)
        return 0;
    /* apply: all code first, the data row last.  restore: data first, then code. */
    if (ctx->apply) {
        ok = pb_write_code(ctx);
        pb_sync_all(ctx);
        if (ok)
            ok = pb_write_data(ctx);
    } else {
        ok = pb_write_data(ctx);
        if (ok) {
            ok = pb_write_code(ctx);
            pb_sync_all(ctx);
        }
    }
    if (ok)
        return 0;
    ok = pb_undo(ctx);
    pb_sync_all(ctx);
    if (!ok) fail_at(10, "rollback", 0, 1, 0);
    return ok ? -1 : -2;
}

#endif

#ifdef RAMFX_AVDEC8K_TEST

/* BEGIN inlined implementation: avdec8k-test.c */
/* FX30 6.01 avdec8k only. No format/aspect or libmpr writes. */
enum { DEC_PAGE = 1, DEC_WORDS = 5 };
_Static_assert(COUNT(pb_sites_dec) == DEC_WORDS-1, "unexpected decoder table");

static int dec_matches(struct pb_ctx *c, volatile u32 *ptr, u32 off, u32 want)
{
    u8 bytes[4];
    if (!pb_kview(c, off, bytes, 4)) return 0;
    u32 seen = *ptr;
    return (seen == want && pb_word(bytes) == want) ||
        fail_at(9, "decoder-readback", off, want, seen != want ? seen : pb_word(bytes));
}

#ifdef RAMFX_DEC_FIXTURE
static int inject_failure;
static void dec_sync(struct pb_ctx *c) { (void)c; }
#else
static void dec_sync(struct pb_ctx *c)
{
    MENU_LOG("RAMFX_PB begin decoder cache sync\n");
    for (unsigned i=0; i<COUNT(pb_sites_dec); i++) {
        volatile u8 *a = c->code[DEC_PAGE] + (pb_sites_dec[i].off - pb_pages[DEC_PAGE]);
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (unsigned i=0; i<COUNT(pb_sites_dec); i++) {
        volatile u8 *a = c->code[DEC_PAGE] + (pb_sites_dec[i].off - pb_pages[DEC_PAGE]);
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish\n isb" ::: "memory");
}
#endif

static int dec_change(struct pb_ctx *c, int target)
{
    int state = pb_state(c);
#ifdef RAMFX_PB_EXACT
    if (state>1 || target<0 || target>1) return fail_at(7,"decoder-state",0,1,state)-1;
#endif
    if (state < 0 || state == target) return state;
    struct change { volatile u32 *ptr; u32 off, before, after; } log[DEC_WORDS];
    unsigned done = 0;
    /* Reverse order for Off, including the selection word. */
    for (unsigned k=0; k<DEC_WORDS; k++) {
        unsigned i = target ? k : DEC_WORDS-1-k;
        int data = i == DEC_WORDS-1;
        const struct pb_site *s = data ? NULL : &pb_sites_dec[i];
        u32 off = data ? pb_data[0].off : s->off;
        volatile u8 *addr = data ? c->data + (off-PB_DATA_PAGE) :
            c->code[DEC_PAGE] + (off-pb_pages[DEC_PAGE]);
        u32 stock = pb_word(data ? pb_data[0].stock : s->stock);
        u32 changed = pb_word(data ? pb_data[0].changed : s->changed);
        struct change *w = &log[done];
        *w = (struct change){(volatile u32 *)addr, off, target ? stock : changed,
                             target ? changed : stock};
        if (!dec_matches(c,w->ptr,off,w->before)) goto undo;
        MENU_LOG("RAMFX_PB begin decoder write off=%x expected=%x target=%x\n",
                off,w->before,w->after);
        done++;
        *w->ptr = w->after;
#ifdef RAMFX_DEC_FIXTURE
        if (inject_failure == (int)done) {
            fail_at(9,"fixture",off,w->after,-1);
            goto undo;
        }
#endif
        if (!dec_matches(c,w->ptr,off,w->after)) goto undo;
        if (!data && (target ? i==DEC_WORDS-2 : i==0)) dec_sync(c);
    }
    state = pb_state(c);
    if (state == target) return state;
    if (state >= 0) fail_at(9,"final",0,target,state);
undo:
    MENU_LOG("RAMFX_PB begin rollback count=%u\n",done);
    int ok = 1;
    while (done) {
        struct change *w = &log[--done];
        if (*w->ptr != w->before) {
            if (!dec_matches(c,w->ptr,w->off,w->after)) { ok=0; continue; }
            *w->ptr = w->before;
        }
        if (!dec_matches(c,w->ptr,w->off,w->before)) ok=0;
        if (!target && done==1) dec_sync(c);
    }
    if (target) dec_sync(c);
    if (pb_state(c) != !target || !ok) {
        fail_at(10,"rollback",0,!target,-1);
        strcpy(pb_reason,PB_RESTART("PB-E10 Cold boot required"));
        return -2;
    }
    return -1;
}


/* END inlined implementation: avdec8k-test.c */
#ifdef RAMFX_PB_EXACT

/* BEGIN inlined implementation: pb-geometry-write.c */
/* Only reachable through the explicit compatibility test menu. */
static volatile u32 *geometry_ptr(struct pb_ctx *c,unsigned i)
{
    u32 off=exact_words[i].off;
    unsigned p=exact_page(off);
    return (volatile u32 *)(c->code[p]+(off-pb_pages[p]));
}
static u32 geometry_value(unsigned i, int mode)
{
    u32 off=exact_words[i].off;
    unsigned p=exact_page(off);
    return mode==2 ? exact_words[i].value : pb_word(pb_guards[p]+(off-pb_pages[p]));
}
static void geometry_sync(struct pb_ctx *c)
{
#ifndef RAMFX_DEC_FIXTURE
    for (unsigned i=0;i<COUNT(exact_words);i++)
        __asm__ volatile("dc cvau, %0" :: "r"(geometry_ptr(c,i)) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    for (unsigned i=0;i<COUNT(exact_words);i++)
        __asm__ volatile("ic ivau, %0" :: "r"(geometry_ptr(c,i)) : "memory");
    __asm__ volatile("dsb ish\n isb" ::: "memory");
#else
    (void)c;
#endif
}

static int geometry_change(struct pb_ctx *c,int source,int target)
{
    const unsigned n=COUNT(exact_words);
    unsigned done=0;
    int ok=1;
    if (!((source==1 && target==2) || (source==2 && target==1)) ||
        pb_state(c)!=source) return fail_at(7,"geometry-state",0,source,target)-1;
    MENU_LOG("RAMFX_PB geometry begin source=%d target=%d words=%u\n",source,target,n);
    /* Install the entry last and restore it first. Never touch decoder/data. */
    while (done<n) {
        unsigned i=target==2 ? n-1-done : done;
        volatile u32 *ptr=geometry_ptr(c,i);
        u32 off=exact_words[i].off, want=geometry_value(i,target);
        if (!dec_matches(c,ptr,off,geometry_value(i,source))) goto undo;
        done++;
        *ptr=want;
#ifdef RAMFX_DEC_FIXTURE
        if ((int)done==inject_failure) {
            fail_at(9,"geometry-fixture",off,want,-1);
            goto undo;
        }
#endif
        if (!dec_matches(c,ptr,off,want)) goto undo;
    }
    geometry_sync(c);
    int result=pb_state(c);
    if (result==target) return result;
    if (result>=0) fail_at(9,"geometry-final",0,target,result);
undo:
    MENU_LOG("RAMFX_PB geometry rollback count=%u\n",done);
    while (done) {
        --done;
        unsigned i=target==2 ? n-1-done : done;
        volatile u32 *ptr=geometry_ptr(c,i);
        u32 off=exact_words[i].off, old=geometry_value(i,source);
        if (*ptr!=old) {
            if (!dec_matches(c,ptr,off,geometry_value(i,target))) { ok=0; continue; }
            *ptr=old;
        }
        if (!dec_matches(c,ptr,off,old)) ok=0;
    }
    geometry_sync(c);
    if (pb_state(c)!=source || !ok) {
        strcpy(pb_reason,PB_RESTART("PB-E10 Cold boot required"));
        return -2;
    }
    return -1;
}

static int pb_validate_recovery(struct pb_ctx *c)
{
    unsigned geometry=0;
    c->apply=0;
    for (u32 p=0;p<PB_NPAGES;p++) {
        if (p!=DEC_PAGE) {
            if (!exact_check(c,p,&geometry)) return 0;
            continue;
        }
        if (!pb_code_pass1(c,p)) return 0;
    }
    return pb_data_pass1(c);
}

static int pb_current_word(struct pb_ctx *c,volatile u32 *ptr,u32 off,u32 *out)
{
    u8 bytes[4];
    if (!pb_kview(c,off,bytes,4)) return 0;
    u32 seen=*ptr;
    if (pb_word(bytes)!=seen)
        return fail_at(9,"recover-read",off,seen,pb_word(bytes));
    *out=seen;
    return 1;
}

static int pb_normalize_stock(struct pb_ctx *c)
{
    if (!pb_validate_recovery(c)) return -1;
    for (unsigned i=0;i<COUNT(exact_words);i++) {
        volatile u32 *ptr=geometry_ptr(c,i);
        u32 off=exact_words[i].off,stock=geometry_value(i,1),cur;
        if (!pb_current_word(c,ptr,off,&cur)) return -1;
        if (cur==stock) continue;
        if (cur!=exact_words[i].value)
            return fail_at(7,"geometry-recover",off,stock,cur)-1;
        *ptr=stock;
        if (!dec_matches(c,ptr,off,stock)) return -1;
    }
    geometry_sync(c);
    int code_write=0;
    for (unsigned k=0;k<DEC_WORDS;k++) {
        unsigned i=DEC_WORDS-1-k;
        int data=i==DEC_WORDS-1;
        const struct pb_site *s=data?NULL:&pb_sites_dec[i];
        u32 off=data?pb_data[0].off:s->off;
        volatile u32 *ptr=(volatile u32 *)(data?c->data+(off-PB_DATA_PAGE):
            c->code[DEC_PAGE]+(off-pb_pages[DEC_PAGE]));
        u32 stock=pb_word(data?pb_data[0].stock:s->stock);
        u32 changed=pb_word(data?pb_data[0].changed:s->changed);
        u32 cur;
        if (!pb_current_word(c,ptr,off,&cur)) return -1;
        if (cur==stock) continue;
        if (cur!=changed)
            return fail_at(7,"decoder-recover",off,stock,cur)-1;
        *ptr=stock;
        if (!dec_matches(c,ptr,off,stock)) return -1;
        if (!data) code_write=1;
    }
    if (code_write) dec_sync(c);
    int state=pb_state(c);
    if (state==0) return 0;
    if (state>=0) fail_at(9,"recover-final",0,0,state);
    return -1;
}


/* END inlined implementation: pb-geometry-write.c */
#endif
#endif

static int pb_session(int requested, int write_enabled)
{
    struct pb_ctx ctx = {.fd = -1};
    int rc = -1;
    MENU_LOG("RAMFX_PB begin requested=%d write=%d\n", requested, write_enabled);
    ctx.fd = open("/dev/mem", write_enabled ? O_RDWR : O_RDONLY);
    if (ctx.fd < 0) return fail_at(1, "open", 0, 0, -1) - 1;
    for (u32 p = 0; p < PB_NPAGES; p++) {
        u32 page = pb_pages[p];
        MENU_LOG("RAMFX_PB begin map page=%x\n", page);
        void *res = mmap(NULL, PB_ALIGN + AD_PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (res == MAP_FAILED) {
            fail_at(3, "reserve", page, 0, -1);
            goto done;
        }
        ctx.reservation[p] = res;
        uintptr_t va = (uintptr_t)res + ((PB_KVA + page - (uintptr_t)res) & (PB_ALIGN - 1));
        int writable = write_enabled == 3 || write_enabled == (p==1 ? 1 : 2);
        ctx.code[p] = mmap((void *)va, AD_PAGE, PROT_READ | (writable ? PROT_WRITE : 0), MAP_SHARED | MAP_FIXED,
                           ctx.fd, (off_t)(AVCAM_PHYS + page));
        if ((uintptr_t)ctx.code[p] != va || ((va ^ (PB_KVA + page)) & (PB_ALIGN - 1))) {
            fail_at(3, "alias", page, va, (long)ctx.code[p]);
            goto done;
        }
    }
    MENU_LOG("RAMFX_PB begin data map page=%lx\n", PB_DATA_PAGE);
    ctx.data = mmap(NULL, AD_PAGE, PROT_READ | ((write_enabled == 1 || write_enabled == 3) ? PROT_WRITE : 0), MAP_SHARED, ctx.fd, AVCAM_PHYS + PB_DATA_PAGE);
    if (ctx.data == MAP_FAILED) {
        fail_at(3, "data-map", PB_DATA_PAGE, 0, -1);
        goto done;
    }
#ifdef RAMFX_AVDEC8K_TEST
#ifdef RAMFX_PB_EXACT
    if (write_enabled==3) rc=pb_normalize_stock(&ctx);
    else if (write_enabled==2) rc=geometry_change(&ctx,3-requested,requested);
    else
#endif
    if (write_enabled) rc = dec_change(&ctx, requested);
    else
#endif
    rc = pb_state(&ctx);
    if (rc >= 0)
        snprintf(pb_reason, sizeof(pb_reason), "PB read-only: %s", rc ? "On" : "Off");
done:
    MENU_LOG("RAMFX_PB cleanup state=%d detail=%s\n", rc, pb_reason);
    if (ctx.data && ctx.data != MAP_FAILED)
        munmap((void *)ctx.data, AD_PAGE);
    for (u32 p = 0; p < PB_NPAGES; p++)
        if (ctx.reservation[p])
            munmap(ctx.reservation[p], PB_ALIGN + AD_PAGE);
    close(ctx.fd);
    return rc;
}


/* ---- og57 playback block -----------------------------------------------
 * While 5.7K OG owns the camera its stock decode path is a hard crash
 * (22 MP content in the 4096x2160 channel, battery pull to recover), and
 * no admission gate exists to patch.  Instead the create-ch channel ids in
 * av-cam are rewritten from 0x47d/0x47f to the invalid 0xffff, so decoder
 * channel allocation fails before any decode starts — the player errors
 * out instead of wedging.  Zero functional cost: during og57 the comb rows
 * already classify nothing stock, so playback is useless there anyway.
 * Symmetric and memory-driven like hs200m: foreign bytes (e.g. a leftover
 * avdec8k redirect) are never written. */
#define PB57_PAGE 0x217000UL
/* mov wN,#0xffff encodings matching pb_sites_dec register per site
 * (rd 2, 20, 2, 21); imm field bits[20:5], verified against stock ids. */
static const u8 pb57_kill[4][4] = {
    { 0xe2, 0xff, 0x9f, 0x52 }, { 0xf4, 0xff, 0x9f, 0x52 },
    { 0xe2, 0xff, 0x9f, 0x52 }, { 0xf5, 0xff, 0x9f, 0x52 },
};
_Static_assert(COUNT(pb_sites_dec) == 4, "pb57 kill table out of sync");

/* kill=1 sabotages the ids, kill=0 restores stock.  Returns the number of
 * sites in the requested end state (4 = complete), -1 on write failure or
 * foreign memory.  Best-effort protection: callers never fail OG over it. */
int ramfx_pb57_block(int kill)
{
    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        fprintf(stderr, "FX30_RAMFX_PB57 no /dev/mem\n");
        return -1;
    }
    /* the ids execute through the kernel alias PB_KVA; icache on these cores
     * is VIPT, so the write mapping must be congruent with it mod 2 MB or
     * ic ivau misses the lines the kernel executes from (pb_session trick) */
    void *res = mmap(NULL, PB_ALIGN + AD_PAGE, PROT_NONE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (res == MAP_FAILED) {
        close(fd);
        return -1;
    }
    uintptr_t va = (uintptr_t)res + ((PB_KVA + PB57_PAGE - (uintptr_t)res) & (PB_ALIGN - 1));
    volatile u8 *av = mmap((void *)va, AD_PAGE, PROT_READ | PROT_WRITE,
                           MAP_SHARED | MAP_FIXED, fd, (off_t)(AVCAM_PHYS + PB57_PAGE));
    if (av != (volatile u8 *)va ||
        ((va ^ (PB_KVA + PB57_PAGE)) & (PB_ALIGN - 1))) {
        fprintf(stderr, "FX30_RAMFX_PB57 alias mmap failed\n");
        munmap(res, PB_ALIGN + AD_PAGE);
        close(fd);
        return -1;
    }
    int done = 0, skipped = 0;
    for (unsigned i = 0; i < COUNT(pb_sites_dec); i++) {
        const struct pb_site *s = pb_sites_dec + i;
        volatile u8 *p = av + (s->off - PB57_PAGE);
        const u8 *from = kill ? s->stock : pb57_kill[i];
        const u8 *to = kill ? pb57_kill[i] : s->stock;
        if (!memcmp((const void *)p, to, 4)) { done++; continue; }
        if (memcmp((const void *)p, from, 4)) { skipped++; continue; }
        memcpy((void *)p, to, 4);
        if (!memcmp((const void *)p, to, 4)) done++; else skipped++;
    }
#if !defined(RAMFX_PB_FIXTURE) && !defined(RAMFX_DEC_FIXTURE)
    /* the ids are instructions: evict stale icache copies, dec_sync style */
    for (unsigned i = 0; i < COUNT(pb_sites_dec); i++) {
        volatile u8 *a = av + (pb_sites_dec[i].off - PB57_PAGE);
        __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish" ::: "memory");
    for (unsigned i = 0; i < COUNT(pb_sites_dec); i++) {
        volatile u8 *a = av + (pb_sites_dec[i].off - PB57_PAGE);
        __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb ish\n isb" ::: "memory");
#endif
    munmap(res, PB_ALIGN + AD_PAGE);
    close(fd);
    fprintf(stderr, "FX30_RAMFX_PB57 %s done=%d skipped=%d\n",
            kill ? "block" : "unblock", done, skipped);
    return skipped ? -1 : done;
}

int ramfx_probe_playback(int requested)
{
#ifdef RAMFX_PB_EXACT
    if (requested < 0 || requested > 2) return -1;
#else
    if (requested != 0 && requested != 1) return -1;
#endif
#ifdef RAMFX_AVDEC8K_TEST
    static int poisoned;
    if (poisoned) {
        strcpy(pb_reason,PB_RESTART("PB-E11 Cold boot required"));
        return -1;
    }
    int state = pb_session(requested, 0);
    if (state < 0) return -1;
    if (state != requested) {
#ifndef RAMFX_DEC_FIXTURE
        u64 ctr;
        MENU_LOG("RAMFX_PB begin cache policy check\n");
        __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
        if (((ctr >> 14) & 3) < 2) return fail_at(8,"cache",0,2,(ctr>>14)&3)-1;
#endif
#ifdef RAMFX_PB_EXACT
        if ((state==0 && requested==2) || (state==2 && requested==0)) {
            strcpy(pb_reason,"Select AVDEC8K On first");
            return state;
        }
        state = pb_session(requested, state==2 || requested==2 ? 2 : 1);
#else
        state = pb_session(requested, 1);
#endif
        if (state == -2) poisoned = 1;
        if (state < 0) return -1;
    }
#ifdef RAMFX_PB_EXACT
    if (state==2) {
        /* Preserve the geometry state in the user-visible diagnostic. */
        strcpy(pb_reason,"OG geometry *");
    } else
#endif
        snprintf(pb_reason,sizeof(pb_reason),"AVDEC8K: %s *",state ? "On" : "Off");
    return state;
#else
    return pb_session(requested, 0);
#endif
}

int ramfx_playback_peek(void)
{
    return pb_session(0, 0);
}

int ramfx_playback_normalize_stock(void)
{
#if defined(RAMFX_AVDEC8K_TEST) && defined(RAMFX_PB_EXACT)
    int rc = pb_session(0, 3);
    if (!rc) strcpy(pb_reason, "AVDEC8K: Off *");
    return rc;
#else
    return -1;
#endif
}
