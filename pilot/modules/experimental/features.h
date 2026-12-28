#ifndef FX30_EXPERIMENTAL_H
#define FX30_EXPERIMENTAL_H
#include <stddef.h>
#include <stdint.h>
/* Host-only. Y8 is full-range, one byte per pixel, no chroma or UI. */
typedef struct { const uint8_t *y; size_t bytes, width, height, stride; } Y8Frame;
static inline int valid_y8(Y8Frame f) {
    return f.y && f.width && f.height && f.width <= 16384 && f.height <= 16384 &&
           f.stride >= f.width && f.bytes >= f.width &&
           f.height-1 <= (f.bytes-f.width)/f.stride;
}
typedef struct { uint32_t x,y,w,h; } Rect;
/* Caller owns non-overlapping output. Density layout: [255-Y][column]. */
int waveform(Y8Frame f, uint32_t *density, size_t columns, size_t capacity_words);
int histogram(Y8Frame f, uint32_t bins[256]);
int og_guide(Rect active, uint32_t aspect_w, uint32_t aspect_h, Rect *out);
#endif
