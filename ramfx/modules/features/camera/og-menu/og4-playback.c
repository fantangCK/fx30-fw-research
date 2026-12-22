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
#include "../../capture/playback/pb-geometry.inc"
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
#include "../menu/diagnostics/avdec8k-test.inc"
#ifdef RAMFX_PB_EXACT
#include "../../capture/playback/pb-geometry-write.inc"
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
        ctx.code[p] = mmap((void *)va, AD_PAGE, PROT_READ | (write_enabled == (p==1 ? 1 : 2) ? PROT_WRITE : 0), MAP_SHARED | MAP_FIXED,
                           ctx.fd, (off_t)(AVCAM_PHYS + page));
        if ((uintptr_t)ctx.code[p] != va || ((va ^ (PB_KVA + page)) & (PB_ALIGN - 1))) {
            fail_at(3, "alias", page, va, (long)ctx.code[p]);
            goto done;
        }
    }
    MENU_LOG("RAMFX_PB begin data map page=%lx\n", PB_DATA_PAGE);
    ctx.data = mmap(NULL, AD_PAGE, PROT_READ | (write_enabled == 1 ? PROT_WRITE : 0), MAP_SHARED, ctx.fd, AVCAM_PHYS + PB_DATA_PAGE);
    if (ctx.data == MAP_FAILED) {
        fail_at(3, "data-map", PB_DATA_PAGE, 0, -1);
        goto done;
    }
#ifdef RAMFX_AVDEC8K_TEST
#ifdef RAMFX_PB_EXACT
    if (write_enabled==2) rc=geometry_change(&ctx,3-requested,requested);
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
