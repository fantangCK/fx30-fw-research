/* Host self-test for the OG+Proxy experimental injection logic.
 * Includes the real module source so guard/classify/apply/rollback and the
 * exact byte offsets are exercised over an in-memory fake DMA. No hardware.
 *
 *   gcc -I../modules/camera/og-menu test-og-proxy.c -o /tmp/t && /tmp/t
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <assert.h>

/* The module is self-contained; including it here makes its static helpers
 * (transfer, g_phys, run_on, rd16/rd32) visible to the harness. */
#include "og-proxy-cp.c"

static u8 g_model[64];          /* fake CP line */
static u8 *g_fakebuf;           /* host bounce buffer (what g_phys maps to) */
static int g_fail_writes;       /* inject write failures */
static int g_writes;

static u32 fake_dma(u32 dir, u64 a, u64 b, u32 len)
{
    (void)a; (void)b;
    if (dir == 0) {             /* CP -> buf */
        memcpy(g_fakebuf, g_model, len);
        return 0;
    }
    if (g_fail_writes > 0) { g_fail_writes--; return 1; }   /* pretend DMA error, no write */
    memcpy(g_model, g_fakebuf, len);                        /* buf -> CP */
    g_writes++;
    return 0;
}

static void put16(u8 *p, unsigned off, unsigned v)
{ p[off] = (u8)v; p[off + 1] = (u8)(v >> 8); }
static void put32(u8 *p, unsigned off, uint32_t v)
{ p[off] = (u8)v; p[off + 1] = (u8)(v >> 8); p[off + 2] = (u8)(v >> 16); p[off + 3] = (u8)(v >> 24); }

/* Build a stock CP line. og_active: 0=stock, 1=4K OG, 2=5.7K OG. */
static void build_line(int og_active)
{
    memset(g_model, 0, sizeof g_model);
    put32(g_model, 0x00, 0x0000043eu);              /* entry6 mem (raw) */
    put16(g_model, 0x04, 0x0f00u);                  /* entry7 w 3840 */
    put16(g_model, 0x06, og_active == 1 ? OGPROXY_4K_OG_H :
                         og_active == 2 ? OGPROXY_57K_OG_H : 0x0870u); /* entry7 h 2560/2160 */
    put32(g_model, 0x08, 0x000002d9u);              /* entry7 mem */
    put16(g_model, 0x0c, 0x0800u); put16(g_model, 0x0e, 0x0438u); put32(g_model, 0x10, 0x0000043eu); /* e8 */
    put16(g_model, 0x14, 0x0800u); put16(g_model, 0x16, 0x0438u); put32(g_model, 0x18, 0x00000295u); /* e9 */
    put16(g_model, 0x1c, 0x0780u); put16(g_model, 0x1e, 0x0438u); put32(g_model, 0x20, 0x0000043eu); /* e10 */
    put16(g_model, 0x24, 0x0780u); put16(g_model, 0x26, 0x0438u); put32(g_model, 0x28, 0x00000295u); /* e11 */
    put16(g_model, 0x2c, 0x0780u); put16(g_model, 0x2e, 0x0438u); put32(g_model, 0x30, 0x0000043eu); /* e12 raw */
    put16(g_model, 0x34, 0x0780u); put16(g_model, 0x36, 0x0438u); put32(g_model, 0x38, 0x000004fau); /* e13 */
    put16(g_model, 0x3c, 0x0780u); put16(g_model, 0x3e, 0x0438u);                                     /* e14 w,h */
}

static unsigned h11(void) { return rd16(g_model, OGPROXY_E11_H_OFF); }
static unsigned h13(void) { return rd16(g_model, OGPROXY_E13_H_OFF); }

#define CHECK(c) do{ if(!(c)){ printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); fails++; } }while(0)

int main(void)
{
    int fails = 0;
    u8 host[64];
    g_fakebuf = host;
    transfer = fake_dma;
    g_phys = 0x414000000UL;   /* dummy */

    /* 1) apply with OG active: heights 1080 -> 1280, everything else intact,
     *    entry7 height untouched. */
    build_line(1);
    u8 snapshot[64]; memcpy(snapshot, g_model, 64);
    CHECK(run_on(host, 1) == 0);
    CHECK(h11() == 0x0500u && h13() == 0x0500u);
    CHECK(rd16(g_model, OGPROXY_E7_H_OFF) == 0x0a00u);          /* OG untouched */
    /* only 4 bytes changed (offsets 0x26,0x27,0x36,0x37) */
    int changed = 0;
    for (int i = 0; i < 64; i++) if (snapshot[i] != g_model[i]) changed++;
    CHECK(changed == 4);
    /* 2) putback: back to 1080, byte-identical to stock */
    CHECK(run_on(host, 0) == 0);
    CHECK(h11() == 0x0438u && h13() == 0x0438u);
    CHECK(memcmp(g_model, snapshot, 64) == 0);

    /* 3) same Proxy transaction under the 5.7K OG marker. */
    build_line(2);
    CHECK(run_on(host, 1) == 0);
    CHECK(h11() == 0x0500u && h13() == 0x0500u);
    CHECK(run_on(host, 0) == 0);
    CHECK(h11() == 0x0438u && h13() == 0x0438u);

    /* 4) OG gate: non-OG (entry7=2160) refuses, no change. */
    build_line(0);
    u8 s2[64]; memcpy(s2, g_model, 64);
    CHECK(run_on(host, 1) == -1);
    CHECK(memcmp(g_model, s2, 64) == 0);

    /* 5) guard: wrong entry11 mem id -> fatal, no change. */
    build_line(1);
    put32(g_model, 0x28, 0x0000043eu);
    u8 s3[64]; memcpy(s3, g_model, 64);
    CHECK(run_on(host, 1) == -2);
    CHECK(memcmp(g_model, s3, 64) == 0);

    /* 6) write failure with rollback: first write errors -> retryable, model intact. */
    build_line(1);
    u8 s4[64]; memcpy(s4, g_model, 64);
    g_fail_writes = 1; g_writes = 0;
    int rc = run_on(host, 1);
    CHECK(rc == -1);
    CHECK(memcmp(g_model, s4, 64) == 0);   /* failed write left CP unchanged */

    printf(fails ? "OGPROXY SELFTEST FAILED (%d)\n" : "OGPROXY SELFTEST PASSED\n", fails);
    return fails ? 1 : 0;
}
