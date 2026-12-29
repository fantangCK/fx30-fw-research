#pragma once
#include <stdint.h>
/* FX30 phase 1A: one opaque LCD layer, not upstream's general-purpose
 * pilot_shared_canvas_v1. Synchronous, tightly packed 336x180 0xRGBA.
 * Destroy also queues a clear. Zero is never a valid layer or receipt. */
#define FX_CANVAS_ABI 1u
#define FX_CANVAS_RENEW UINT64_MAX
typedef struct {
    unsigned abi;
    uint64_t (*create)(void);
    int (*blit)(uint64_t,const uint16_t *,unsigned,unsigned);
    int (*destroy)(uint64_t);
    /* LCD passes for the current submission only. RENEW: validated new host,
     * discard in-flight work and acquire a new layer before sampling. */
    uint64_t (*tick)(uint64_t);
} FxCanvasMonitor;
typedef const FxCanvasMonitor *(*FxCanvasGet)(void);
