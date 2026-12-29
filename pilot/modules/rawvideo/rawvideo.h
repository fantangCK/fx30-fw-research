// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stddef.h>
#include <stdint.h>

/* The provider must independently verify all conditions before begin and
 * each frame. A stock video mode alone is not proof of a safe RAW source. */
enum {
    FX_RV_MOVIE=1, FX_RV_SOURCE=2, FX_RV_STORAGE=4, FX_RV_EXCLUSIVE=8,
    FX_RV_REQUIRED=FX_RV_MOVIE|FX_RV_SOURCE|FX_RV_STORAGE|FX_RV_EXCLUSIVE
};
typedef struct {
    uint32_t width,height,stride;  /* stride in uint16_t samples */
    uint32_t black,white,fps_num,fps_den;
    uint8_t cfa[4];                /* 2x2, row-major: R=0 G=1 B=2 */
    int32_t xyz_to_camera[9];      /* D65 ColorMatrix1, denominator 10000 */
    uint32_t neutral[3];           /* relative linear RGB, normalized to G */
} FxRawFormat;
typedef struct {
    uint64_t seq,time_us;          /* source counter and monotonic capture time */
    uint32_t flags;
    const uint16_t *pixels;        /* right-aligned 12-bit, immutable until return */
    size_t bytes;
} FxRawFrame;

/* One serialized I/O worker, NOT the UI or sensor callback. Caller owns
 * a private parent directory; begin exclusively creates Cxxxxxxx below it.
 * Return 0 on error. A rejected frame from the active session stops the clip. */
#define FX_RV_API __attribute__((visibility("default")))
FX_RV_API uint64_t pilot_rawvideo_begin_v1(int parent_fd, uint32_t clip,
                                          const FxRawFormat *fmt, uint32_t flags);
FX_RV_API int pilot_rawvideo_frame_v1(uint64_t session, const FxRawFrame *frame);
FX_RV_API int pilot_rawvideo_end_v1(uint64_t session);
