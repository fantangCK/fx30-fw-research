/* SPDX-License-Identifier: GPL-3.0-only */
/* FX30 6.01 — OG+Proxy 1920x1280 (3:2) EXPERIMENTAL candidate injection.
 *
 * NOT CAMERA-VERIFIED / NOT DEPLOYABLE. Same DMA transaction style as the 4K
 * OG output step (og-output-cp.c l16_run): read the 64-byte CP line, verify
 * pre-image guards, classify stock/target, write, read back, roll back on
 * mismatch. It edits ONLY the height u16 of size-table entries 11 and 13
 * (1920x1080 -> 1920x1280) and refuses to run unless 4K OG is already active
 * (entry7 height == 2560), so Stock+Proxy stays 1920x1080 untouched.
 *
 * ramfx_og_proxy_cp(op): 0 = putback(stock 1080), 1 = apply(target 1280),
 *                        2 = report-only classify stock, 3 = report-only target.
 * Returns 0 ok, -1 retryable/not-applied, -2 fatal (guard/verify/undo).
 */
#include "og-proxy-sites.h"
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <string.h>

/* glibc 2.34 merged the dynamic loader into libc and bumped the default
 * versions; the camera's glibc (2.17) rejects GLIBC_2.34 symbols. Pin them. */
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlopen,dlopen@GLIBC_2.17");
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
__asm__(".symver dlclose,dlclose@GLIBC_2.17");
#endif

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;

enum { PAGE = 4096, OPENAT = 56, CLOSE = 57, WRITE = 64, GETEUID = 175, MUNMAP = 215, MMAP = 222 };
typedef u64 (*alloc_fn)(u32, u32 *);
typedef u64 (*release_fn)(u32);
typedef u32 (*dma_fn)(u32, u64, u64, u32);

static dma_fn transfer;
static u64 g_phys;      /* DMA bounce buffer physical address */

static void barrier(void)
{
#if defined(__aarch64__)
    __asm__ volatile("dsb sy" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");   /* host self-test */
#endif
}

static void diag(const char *msg, int code)
{
    fprintf(stderr, "FX30_RAMFX_OGPROXY %s%s%d\n", msg, code >= 0 ? " rc=" : "", code);
}

static u32 rd16(const u8 *p, unsigned off) { return (u32)p[off] | ((u32)p[off + 1] << 8); }
static u32 rd32(const u8 *p, unsigned off)
{
    return (u32)p[off] | ((u32)p[off + 1] << 8) | ((u32)p[off + 2] << 16) | ((u32)p[off + 3] << 24);
}

/* Double-sample the line to catch a busy/short DMA. */
static int line_read(volatile u8 *buf, u8 line[OGPROXY_LINE_LEN])
{
    u8 sample[OGPROXY_LINE_LEN];
    for (unsigned pass = 0; pass < 2; pass++) {
        for (unsigned i = 0; i < OGPROXY_LINE_LEN; i++) buf[i] = pass ? (u8)~sample[i] : 0xa5;
        barrier();
        if (transfer(0, OGPROXY_LINE_BASE, g_phys, OGPROXY_LINE_LEN))
            return -1;
        barrier();
        for (unsigned i = 0; i < OGPROXY_LINE_LEN; i++) {
            u8 b = buf[i];
            if (pass && b != sample[i]) return -1;      /* unstable */
            sample[i] = b;
        }
    }
    memcpy(line, sample, OGPROXY_LINE_LEN);
    return 0;
}

static int line_write(volatile u8 *buf, const u8 line[OGPROXY_LINE_LEN])
{
    for (unsigned i = 0; i < OGPROXY_LINE_LEN; i++) buf[i] = line[i];
    barrier();
    return transfer(1, g_phys, OGPROXY_LINE_BASE, OGPROXY_LINE_LEN) == 0 ? 0 : -1;
}

/* Identity guards that must hold in both stock (1080) and target (1280) state. */
static int guard_ok(const u8 *L)
{
    if (rd16(L, 0x24) != 0x0780u) return 1;   /* entry11 width 1920 */
    if (rd32(L, 0x28) != 0x00000295u) return 2; /* entry11 mem 0x295 */
    if (rd16(L, 0x2c) != 0x0780u) return 3;   /* entry12 width */
    if (rd32(L, 0x30) != 0x0000043eu) return 4; /* entry12 mem 0x43e (raw) */
    if (rd16(L, 0x34) != 0x0780u) return 5;   /* entry13 width */
    if (rd32(L, 0x38) != 0x000004fau) return 6; /* entry13 mem 0x4fa */
    u32 h11 = rd16(L, OGPROXY_E11_H_OFF), h13 = rd16(L, OGPROXY_E13_H_OFF);
    if ((h11 != OGPROXY_H_STOCK && h11 != OGPROXY_H_TARGET) ||
        (h13 != OGPROXY_H_STOCK && h13 != OGPROXY_H_TARGET)) return 7;
    return 0;
}

/* The whole line written back, preserving every other byte. */
static void edit_heights(u8 line[OGPROXY_LINE_LEN], u32 h)
{
    line[OGPROXY_E11_H_OFF] = (u8)(h & 0xff);
    line[OGPROXY_E11_H_OFF + 1] = (u8)((h >> 8) & 0xff);
    line[OGPROXY_E13_H_OFF] = (u8)(h & 0xff);
    line[OGPROXY_E13_H_OFF + 1] = (u8)((h >> 8) & 0xff);
}

/* Core state machine run once a mapped DMA buffer `buf` is available. */
static int run_on(volatile u8 *buf, int op)
{
    u8 orig[OGPROXY_LINE_LEN], now[OGPROXY_LINE_LEN];
    if (line_read(buf, orig)) { diag("DMA ", 0); return -1; }

    int g = guard_ok(orig);
    if (g) { diag("guard", g); return -2; }

    /* OG gate: only *apply* proxy when an OG profile is already active (entry7 h is an active 4K/5.7K marker).
     * Putback is always allowed so a disabled OG never strands the line at 1280. */
    if (op == 1 && rd16(orig, OGPROXY_E7_H_OFF) != OGPROXY_4K_OG_H &&
        rd16(orig, OGPROXY_E7_H_OFF) != OGPROXY_57K_OG_H) {
        diag("og-gate-not-active", -1);
        return -1;
    }

    int h11 = (int)rd16(orig, OGPROXY_E11_H_OFF);
    int stock = (h11 == (int)OGPROXY_H_STOCK);
    int target = (h11 == (int)OGPROXY_H_TARGET);
    if (op == 2) return stock ? 0 : -1;
    if (op == 3) return target ? 0 : -1;
    if (!stock && !target) { diag("word", 0); return -2; }
    if ((op & 1) ? target : stock) { diag(op ? "already-target" : "already-stock", 0); return 0; }

    u8 next[OGPROXY_LINE_LEN];
    memcpy(next, orig, OGPROXY_LINE_LEN);
    edit_heights(next, op ? OGPROXY_H_TARGET : OGPROXY_H_STOCK);

    /* Re-read to detect a race, then write and verify. */
    if (line_read(buf, now) || memcmp(now, orig, OGPROXY_LINE_LEN)) { diag("race", 0); return -1; }
    int wok = line_write(buf, next);
    if (line_read(buf, now)) { diag("verify-dma", 0); return -2; }
    if (wok == 0 && !memcmp(now, next, OGPROXY_LINE_LEN)) { diag(op ? "apply-done" : "putback-done", 0); return 0; }

    diag("write", 0);
    if (!memcmp(now, orig, OGPROXY_LINE_LEN)) return -1;   /* unchanged, retryable */
    if (memcmp(now, next, OGPROXY_LINE_LEN)) { diag("drift", 0); return -2; }
    if (line_write(buf, orig) || line_read(buf, now) || memcmp(now, orig, OGPROXY_LINE_LEN)) {
        diag("undo-incomplete", 0);
        return -2;
    }
    return -1;
}

int ramfx_og_proxy_cp(int op)
{
    int rc = -1;
    void *lib = dlopen("libsencore.so", RTLD_LAZY | RTLD_NOLOAD);
    void *lookup = lib ? lib : RTLD_DEFAULT;
    alloc_fn alloc = (alloc_fn)dlsym(lookup, "_Z9dmm_allocjPj");
    release_fn release = (release_fn)dlsym(lookup, "_Z8dmm_freej");
    transfer = (dma_fn)dlsym(lookup, "sen_dma_transfer");
    if (!alloc || !release || !transfer) { diag("sym", -2); return -2; }

    u32 h = 0;
    u64 phys = alloc(PAGE, &h);
    if (!phys) { diag("alloc", -2); return -2; }

    if (!(phys & 63) && phys >= 0x400000000UL && phys <= 0x500000000UL - PAGE) {
        int fd = open("/dev/mem", O_RDWR | O_SYNC);
        if (fd >= 0) {
            u64 lead = phys & (PAGE - 1);
            size_t len = (lead + PAGE + PAGE - 1) & ~(u64)(PAGE - 1);
            void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(phys - lead));
            if (map != MAP_FAILED) {
                volatile u8 *buf = (volatile u8 *)map + lead;
                g_phys = phys;
                rc = run_on(buf, op);
                munmap(map, len);
            } else {
                diag("mmap", -2);
            }
            close(fd);
        } else {
            diag("devmem", -2);
        }
    } else {
        diag("phys-range", -2);
    }
    release(h);
    if (lib) dlclose(lib);
    return rc;
}
