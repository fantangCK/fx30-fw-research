// SPDX-License-Identifier: GPL-3.0-only
/* FX30 6.01 OG playback backend: the complete 3:2 in-camera playback fix
   (pbformat + avdec8k + pbaspect code rows, dimension data row) through
   /dev/mem.  Guards, ordering and cache maintenance mirror the readcheck
   P29/P30 implementation, extended to three code pages like the a6700 fix. */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <unistd.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
#include "pb-data.h"

#define AVCAM_PHYS 0x401000000ULL
#define AD_PAGE 0x1000UL

struct pb_ctx {
    int fd, apply;
    volatile u8 *code[PB_NPAGES], *data;
    void *reservation[PB_NPAGES];
    u8 do_code[PB_NPAGES][4], do_data[PB_ND];
};

static const char *pb_reason = "none";

static int pb_fail(const char *why)
{
    pb_reason = why;
    return 0;
}

const char *ramfx_og_playback_detail(void) { return pb_reason; }

static int pb_eq(const u8 *a, const volatile u8 *b, u32 n)
{
    for (u32 i = 0; i < n; i++)
        if (a[i] != b[i])
            return 0;
    return 1;
}

static int pb_kview(const struct pb_ctx *ctx, u64 off, u8 *out, u32 len)
{
    return pread(ctx->fd, out, len, (off_t)(AVCAM_PHYS + off)) == (ssize_t)len;
}

static u64 pb_ctr(void)
{
    u64 value;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(value));
    return value;
}

static void pb_sync_all(struct pb_ctx *ctx)
{
    for (u32 p = 0; p < PB_NPAGES; p++) {
        volatile u8 *mem = ctx->code[p];
        const struct pb_site *sites = pb_site_tables[p];
        u32 page = pb_pages[p];
        for (u64 i = 0; i < pb_site_counts[p]; i++)
            __asm__ volatile("dc cvau, %0" :: "r"(mem + sites[i].off - page) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
        for (u64 i = 0; i < pb_site_counts[p]; i++)
            __asm__ volatile("ic ivau, %0" :: "r"(mem + sites[i].off - page) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
        __asm__ volatile("isb" ::: "memory");
    }
}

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
        return pb_fail("code page kernel view unreadable");
    for (u64 i = 0; i < AD_PAGE; i++) {
        int in_site = 0;
        if (mem[i] != kernel[i])
            return pb_fail("mapping differs from kernel view");
        for (u64 j = 0; j < count; j++)
            if (page + i >= sites[j].off && page + i < sites[j].off + 4)
                in_site = 1;
        if (!in_site && kernel[i] != pb_guards[p][i])
            return pb_fail("code page guard differs from firmware file");
    }
    for (u64 i = 0; i < count; i++) {
        const struct pb_site *site = sites + i;
        u8 word[4];
        const u8 *from = ctx->apply ? site->stock : site->changed;
        const u8 *to = ctx->apply ? site->changed : site->stock;
        ctx->do_code[p][i] = 0;
        if (site->off < page || site->off + 4 > page + AD_PAGE || (site->off & 3))
            return pb_fail("site outside its page");
        if (!pb_kview(ctx, site->off, word, 4))
            return pb_fail("site kernel view unreadable");
        if (!pb_eq(word, mem + site->off - page, 4))
            return pb_fail("site mapping differs from kernel view");
        if (pb_eq(from, mem + site->off - page, 4))
            ctx->do_code[p][i] = 1;
        else if (!pb_eq(to, mem + site->off - page, 4))
            return pb_fail("site holds neither stock nor target bytes");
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
        if (row->len > 16 || row->off < PB_DATA_PAGE || row->off + row->len > PB_DATA_PAGE + AD_PAGE)
            return pb_fail("data row outside its page");
        if (row->kind && (row->len != 4 || (row->off & 3)))
            return pb_fail("data row is not one aligned word");
        if (!pb_kview(ctx, row->off, kernel, row->len))
            return pb_fail("data row kernel view unreadable");
        if (!pb_eq(kernel, mem + row->off - PB_DATA_PAGE, row->len))
            return pb_fail("data mapping differs from kernel view");
        if (!row->kind) {
            if (!pb_eq(row->stock, mem + row->off - PB_DATA_PAGE, row->len))
                return pb_fail("data guard differs from firmware file");
            continue;
        }
        if (pb_eq(from, mem + row->off - PB_DATA_PAGE, 4))
            ctx->do_data[i] = 1;
        else if (!pb_eq(to, mem + row->off - PB_DATA_PAGE, 4))
            return pb_fail("data row holds neither stock nor target bytes");
    }
    return 1;
}

static int pb_is(volatile u8 *mem, u64 page, const struct pb_ctx *ctx, u64 off, const u8 *want)
{
    u8 kernel[4];
    return pb_eq(want, mem + off - page, 4) && pb_kview(ctx, off, kernel, 4) && pb_eq(want, kernel, 4);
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
            *(volatile u32 *)(ctx->code[p] + site->off - pb_pages[p]) = pb_word(to);
            if (!pb_is(ctx->code[p], pb_pages[p], ctx, site->off, to))
                return pb_fail("code write not visible in both views");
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
        *(volatile u32 *)(ctx->data + row->off - PB_DATA_PAGE) = pb_word(to);
        if (!pb_is(ctx->data, PB_DATA_PAGE, ctx, row->off, to))
            return pb_fail("data write not visible in both views");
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
        *(volatile u32 *)(ctx->data + row->off - PB_DATA_PAGE) = pb_word(from);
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
            *(volatile u32 *)(ctx->code[p] + site->off - pb_pages[p]) = pb_word(from);
            if (!pb_is(ctx->code[p], pb_pages[p], ctx, site->off, from))
                ok = 0;
        }
    }
    return ok;
}

static int pb_run(struct pb_ctx *ctx)
{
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
    return ok ? -1 : -2;
}

static int pb_backend(int op)
{
    struct pb_ctx ctx = {.fd = -1};
    int rc = -1, mapped = 1;
    pb_reason = "none";
    ctx.apply = op & 1;
    if (op < 0 || op > 3)
        return -1;
    if (op < 2 && ((pb_ctr() >> 14) & 3) < 2)
        return pb_fail("instruction cache neither PIPT nor VIPT") - 1;
    ctx.fd = open("/dev/mem", op >= 2 ? O_RDONLY : O_RDWR);
    if (ctx.fd < 0)
        return pb_fail("cannot open /dev/mem") - 1;
    ctx.data = 0;
    for (u32 p = 0; p < PB_NPAGES; p++) {
        uint64_t want, va;
        void *res;
        ctx.code[p] = 0;
        ctx.reservation[p] = 0;
        res = mmap(NULL, PB_ALIGN + AD_PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (res == MAP_FAILED) {
            pb_reason = "no code page reservation";
            mapped = 0;
            break;
        }
        ctx.reservation[p] = res;
        want = (PB_KVA + pb_pages[p]) & (PB_ALIGN - 1);
        va = (uintptr_t)res + ((want - (uintptr_t)res) & (PB_ALIGN - 1));
        ctx.code[p] = mmap((void *)va, AD_PAGE, op >= 2 ? PROT_READ : PROT_READ | PROT_WRITE,
                           MAP_SHARED | MAP_FIXED, ctx.fd, (off_t)(AVCAM_PHYS + pb_pages[p]));
        if (ctx.code[p] == MAP_FAILED || ctx.code[p] != (volatile u8 *)va) {
            pb_reason = "code page mapping refused";
            mapped = 0;
            break;
        }
        if (((uintptr_t)ctx.code[p] ^ (PB_KVA + pb_pages[p])) & (PB_ALIGN - 1)) {
            pb_reason = "code page alias wrong";
            mapped = 0;
            break;
        }
    }
    if (mapped) {
        ctx.data = mmap(NULL, AD_PAGE, op >= 2 ? PROT_READ : PROT_READ | PROT_WRITE,
                        MAP_SHARED, ctx.fd, (off_t)(AVCAM_PHYS + PB_DATA_PAGE));
        if (ctx.data == MAP_FAILED) {
            pb_reason = "data page mapping refused";
            mapped = 0;
        }
    }
    if (mapped) {
        if (op >= 2) {
            rc = 0;
            for (u32 p = 0; p < PB_NPAGES && !rc; p++)
                rc = pb_code_pass1(&ctx, p) ? 0 : -1;
            if (!rc)
                rc = pb_data_pass1(&ctx) ? 0 : -1;
            for (u32 p = 0; p < PB_NPAGES && !rc; p++)
                for (u64 i = 0; !rc && i < pb_site_counts[p]; i++)
                    rc = ctx.do_code[p][i] ? -1 : 0;
            for (u64 i = 0; !rc && i < PB_ND; i++)
                rc = ctx.do_data[i] ? -1 : 0;
        } else {
            rc = pb_run(&ctx);
        }
    }
    if (ctx.data && ctx.data != MAP_FAILED)
        munmap((void *)ctx.data, AD_PAGE);
    for (u32 p = 0; p < PB_NPAGES; p++)
        if (ctx.reservation[p])
            munmap(ctx.reservation[p], PB_ALIGN + AD_PAGE);
    close(ctx.fd);
    return rc;
}

int ramfx_og_playback_backend(int op)
{
    return pb_backend(op);
}
