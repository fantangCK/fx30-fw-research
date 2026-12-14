// SPDX-License-Identifier: GPL-3.0-only
/* FX30 6.01 OG playback backend: avdec8k_fx30_v1 through /dev/mem.
   The guards, order and cache maintenance mirror the readcheck P29/P30 implementation. */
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
#include "expected_ad_avdec8k_fx30_v1.h"

#define AVCAM_PHYS 0x401000000ULL
#define AD_PAGE 0x1000UL
#define AD_NC (sizeof(ad_code) / sizeof(ad_code[0]))
#define AD_ND (sizeof(ad_data) / sizeof(ad_data[0]))

struct pb_ctx {
    int fd, apply;
    volatile u8 *code, *data;
    u8 do_code[AD_NC], do_data[AD_ND];
    void *reservation;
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

static void pb_sync(volatile u8 *code)
{
    for (u64 i = 0; i < AD_NC; i++)
        __asm__ volatile("dc cvau, %0" :: "r"(code + ad_code[i].off - AD_CODE_PAGE) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    for (u64 i = 0; i < AD_NC; i++)
        __asm__ volatile("ic ivau, %0" :: "r"(code + ad_code[i].off - AD_CODE_PAGE) : "memory");
    __asm__ volatile("dsb ish" ::: "memory");
    __asm__ volatile("isb" ::: "memory");
}

static u32 pb_word(const u8 *p)
{
    return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24;
}

static int pb_site_ok(const struct ad_site *site, u64 page)
{
    return site->kind && site->len == 4 && !(site->off & 3) && site->off >= page && site->off + 4 <= page + AD_PAGE;
}

static int pb_pass1(struct pb_ctx *ctx, const struct ad_site *table, u64 count, u8 *todo,
                    volatile u8 *mem, u64 page)
{
    if (page == AD_CODE_PAGE) {
        u8 kernel[AD_PAGE];
        if (!pb_kview(ctx, page, kernel, AD_PAGE))
            return pb_fail("code page kernel view unreadable");
        for (u64 i = 0; i < AD_PAGE; i++) {
            int in_site = 0;
            if (mem[i] != kernel[i])
                return pb_fail("mapping differs from kernel view");
            for (u64 j = 0; j < count; j++)
                if (page + i >= table[j].off && page + i < table[j].off + table[j].len)
                    in_site = 1;
            if (!in_site && kernel[i] != ad_code_file[i])
                return pb_fail("code page guard differs from firmware file");
        }
    }
    for (u64 i = 0; i < count; i++) {
        const struct ad_site *site = table + i;
        u8 kernel[16];
        const u8 *from = ctx->apply ? site->stock : site->changed;
        const u8 *to = ctx->apply ? site->changed : site->stock;
        todo[i] = 0;
        if (site->len > 16 || site->off < page || site->off + site->len > page + AD_PAGE)
            return pb_fail("site outside its page");
        if (site->kind && !pb_site_ok(site, page))
            return pb_fail("site is not one aligned word");
        if (page == AD_CODE_PAGE && !site->kind)
            return pb_fail("guard in code page");
        if (!pb_kview(ctx, site->off, kernel, site->len))
            return pb_fail("site kernel view unreadable");
        if (!pb_eq(kernel, mem + site->off - page, site->len))
            return pb_fail("site mapping differs from kernel view");
        if (!site->kind) {
            if (!pb_eq(site->stock, mem + site->off - page, site->len))
                return pb_fail("data guard differs from firmware file");
            continue;
        }
        if (pb_eq(from, mem + site->off - page, 4))
            todo[i] = 1;
        else if (!pb_eq(to, mem + site->off - page, 4))
            return pb_fail("site holds neither stock nor target bytes");
    }
    return 1;
}

static int pb_is(volatile u8 *mem, u64 page, const struct pb_ctx *ctx,
                 const struct ad_site *site, const u8 *want)
{
    u8 kernel[4];
    return pb_eq(want, mem + site->off - page, 4) && pb_kview(ctx, site->off, kernel, 4) && pb_eq(want, kernel, 4);
}

static int pb_write(struct pb_ctx *ctx, const struct ad_site *table, u64 count,
                    u8 *todo, volatile u8 *mem, u64 page)
{
    for (u64 i = 0; i < count; i++) {
        const struct ad_site *site = table + i;
        const u8 *to = ctx->apply ? site->changed : site->stock;
        if (todo[i] != 1)
            continue;
        todo[i] = 2;
        *(volatile u32 *)(mem + site->off - page) = pb_word(to);
        if (!pb_is(mem, page, ctx, site, to))
            return pb_fail("write not visible in both views");
    }
    return 1;
}

static int pb_undo(struct pb_ctx *ctx, const struct ad_site *table, u64 count,
                   const u8 *todo, volatile u8 *mem, u64 page)
{
    int ok = 1;
    for (u64 i = 0; i < count; i++) {
        const struct ad_site *site = table + i;
        const u8 *from = ctx->apply ? site->stock : site->changed;
        if (todo[i] != 2)
            continue;
        *(volatile u32 *)(mem + site->off - page) = pb_word(from);
        if (!pb_is(mem, page, ctx, site, from))
            ok = 0;
    }
    return ok;
}

static int pb_run(struct pb_ctx *ctx)
{
    u32 todo = 0;
    int ok;
    if (!pb_pass1(ctx, ad_code, AD_NC, ctx->do_code, ctx->code, AD_CODE_PAGE))
        return -1;
    if (!pb_pass1(ctx, ad_data, AD_ND, ctx->do_data, ctx->data, AD_DATA_PAGE))
        return -1;
    for (u64 i = 0; i < AD_NC; i++)
        todo += ctx->do_code[i] == 1;
    for (u64 i = 0; i < AD_ND; i++)
        todo += ctx->do_data[i] == 1;
    pb_sync(ctx->code);
    if (!todo)
        return 0;
    if (ctx->apply) {
        ok = pb_write(ctx, ad_code, AD_NC, ctx->do_code, ctx->code, AD_CODE_PAGE);
        pb_sync(ctx->code);
        if (ok)
            ok = pb_write(ctx, ad_data, AD_ND, ctx->do_data, ctx->data, AD_DATA_PAGE);
    } else {
        ok = pb_write(ctx, ad_data, AD_ND, ctx->do_data, ctx->data, AD_DATA_PAGE);
        if (ok) {
            ok = pb_write(ctx, ad_code, AD_NC, ctx->do_code, ctx->code, AD_CODE_PAGE);
            pb_sync(ctx->code);
        }
    }
    if (ok)
        return 0;
    ok = pb_undo(ctx, ad_data, AD_ND, ctx->do_data, ctx->data, AD_DATA_PAGE);
    ok = pb_undo(ctx, ad_code, AD_NC, ctx->do_code, ctx->code, AD_CODE_PAGE) && ok;
    pb_sync(ctx->code);
    return ok ? -1 : -2;
}

static int pb_backend(int op)
{
    struct pb_ctx ctx = {.fd = -1};
    uint64_t want, va;
    void *res;
    int rc = -1;
    pb_reason = "none";
    ctx.apply = op & 1;
    if (op < 0 || op > 3)
        return -1;
    if (op < 2 && ((pb_ctr() >> 14) & 3) < 2)
        return pb_fail("instruction cache neither PIPT nor VIPT") - 1;
    ctx.fd = open("/dev/mem", op >= 2 ? O_RDONLY : O_RDWR);
    if (ctx.fd < 0)
        return pb_fail("cannot open /dev/mem") - 1;
    res = mmap(NULL, AD_ALIGN + AD_PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (res == MAP_FAILED) {
        close(ctx.fd);
        return pb_fail("no code page reservation") - 1;
    }
    ctx.reservation = res;
    want = (AD_KVA + AD_CODE_PAGE) & (AD_ALIGN - 1);
    va = (uintptr_t)res + ((want - (uintptr_t)res) & (AD_ALIGN - 1));
    ctx.code = mmap((void *)va, AD_PAGE, op >= 2 ? PROT_READ : PROT_READ | PROT_WRITE,
                    MAP_SHARED | MAP_FIXED, ctx.fd, (off_t)(AVCAM_PHYS + AD_CODE_PAGE));
    ctx.data = MAP_FAILED;
    if (ctx.code == MAP_FAILED || ctx.code != (volatile u8 *)va)
        pb_reason = "code page mapping refused";
    else if (((uintptr_t)ctx.code ^ (AD_KVA + AD_CODE_PAGE)) & (AD_ALIGN - 1))
        pb_reason = "code page alias wrong";
    else if ((ctx.data = mmap(NULL, AD_PAGE, op >= 2 ? PROT_READ : PROT_READ | PROT_WRITE,
                              MAP_SHARED, ctx.fd, (off_t)(AVCAM_PHYS + AD_DATA_PAGE))) == MAP_FAILED)
        pb_reason = "data page mapping refused";
    else if (op >= 2) {
        rc = pb_pass1(&ctx, ad_code, AD_NC, ctx.do_code, ctx.code, AD_CODE_PAGE) &&
             pb_pass1(&ctx, ad_data, AD_ND, ctx.do_data, ctx.data, AD_DATA_PAGE) ? 0 : -1;
        for (u64 i = 0; !rc && i < AD_NC; i++)
            rc = ctx.do_code[i] ? -1 : 0;
        for (u64 i = 0; !rc && i < AD_ND; i++)
            rc = ctx.do_data[i] ? -1 : 0;
    } else {
        rc = pb_run(&ctx);
    }
    if (ctx.data != MAP_FAILED)
        munmap((void *)ctx.data, AD_PAGE);
    munmap(ctx.reservation, AD_ALIGN + AD_PAGE);
    close(ctx.fd);
    return rc;
}

int ramfx_og_playback_backend(int op)
{
    return pb_backend(op);
}
