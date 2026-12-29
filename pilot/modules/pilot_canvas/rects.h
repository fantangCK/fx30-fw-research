#pragma once
#include "pilot.h"
#include <stdint.h>
#include <stddef.h>
/* FX30 extension: copied, axis-aligned LCD rectangles with 8-bit RGBA.
 * No retained pointers. Only accepts handles from shared_canvas_v1. */
typedef struct fx_opd_rect { uint16_t x,y,w,h; uint8_t rgba[4]; } FxCanvasRect;
typedef PilotStatus (*FxCanvasRects)(uint64_t,const FxCanvasRect *,size_t);
#define FX_CANVAS_RECTS_SYMBOL "pilot_fx30_canvas_rects_v1"
