#ifndef RAMFX_OG_PROXY_SITES_H
#define RAMFX_OG_PROXY_SITES_H
/* FX30 6.01 — OG+Proxy 1920x1280 (3:2) EXPERIMENTAL candidate sites.
 *
 * NOT CAMERA-VERIFIED / NOT DEPLOYABLE. This is a research injection that
 * mirrors the 4K OG DMA transaction style. It edits ONLY the two 1920x1080
 * movie size-table OUTPUT entries' height u16 (1080 -> 1280) inside the
 * single 64-byte CP line at 0x155d440, leaving width, memory ids and every
 * other byte (including the 4K OG entry7 height at 0x155d446) untouched.
 *
 * Table base 0x155d3bc, first entry 0x155d40c, 8B/entry, filled at runtime
 * by 0x4644bc. Layout of the entries touched (all inside CP page 0x155d000,
 * 64B line 0x155d440):
 *   entry11 @0x155d464: w=0x0780 h=0x0438 mem=0x0295   (line off 0x24)
 *   entry12 @0x155d46c: w=0x0780 h=0x0438 mem=0x043e   (line off 0x2c, raw)
 *   entry13 @0x155d474: w=0x0780 h=0x0438 mem=0x04fa   (line off 0x34)
 *   entry6  @0x155d43c: w=0x0f00 h=0x0870 mem=0x043e   (line off -4.. ; raw)
 *   entry7  @0x155d444: w=0x0f00 h=0x0870/0x0a00 mem=0x02d9 (4K OG entry)
 * Height edits: line offset 0x26 (entry11) and 0x36 (entry13),
 *   0x0438 -> 0x0500 (1080 -> 1280).
 * OG gate: entry7 height (line offset 0x06) must be the active 4K or 5.7K marker. When OG
 * is NOT active the module refuses, so Stock+Proxy keeps 1920x1080.
 */
#define OGPROXY_LINE_BASE   0x155d440u   /* CP physical line base (also DMA page 0x155d000) */
#define OGPROXY_LINE_LEN    64u

/* line offsets */
#define OGPROXY_E7_H_OFF    0x06u        /* entry7 height u16 */
#define OGPROXY_4K_OG_H     0x0a00u      /* 3840x2560 */
#define OGPROXY_57K_OG_H    0x0f00u      /* 5.7K OG entry7 height (3840) */
#define OGPROXY_E11_H_OFF   0x26u        /* entry11 height u16 */
#define OGPROXY_E13_H_OFF   0x36u        /* entry13 height u16 */

#define OGPROXY_H_STOCK     0x0438u      /* 1080 */
#define OGPROXY_H_TARGET    0x0500u      /* 1280 */

#endif
