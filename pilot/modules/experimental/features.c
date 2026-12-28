#include "features.h"
#include <string.h>

int histogram(Y8Frame f, uint32_t bins[256]) {
    if (!valid_y8(f) || !bins) return 0;
    memset(bins,0,256*sizeof(*bins));
    for (size_t y=0;y<f.height;y++)
        for (size_t x=0;x<f.width;x++) bins[f.y[y*f.stride+x]]++;
    return 1;
}

int waveform(Y8Frame f, uint32_t *density, size_t columns, size_t capacity_words) {
    if (!valid_y8(f) || !density || !columns || columns>f.width || capacity_words<256*columns) return 0;
    memset(density,0,256*columns*sizeof(*density));
    for (size_t y=0;y<f.height;y++) {
        const uint8_t *row=f.y+y*f.stride;
        for (size_t x=0;x<f.width;x++)
            density[(255-row[x])*columns+x*columns/f.width]++;
    }
    return 1;
}

/* Fit inside the active image, not the LCD. Odd spare pixels go right/bottom. */
int og_guide(Rect a, uint32_t aw, uint32_t ah, Rect *out) {
    if (!out || !aw || !ah || !a.w || !a.h || a.x>UINT32_MAX-a.w || a.y>UINT32_MAX-a.h) return 0;
    uint32_t w=a.w,h=a.h;
    if ((uint64_t)w*ah > (uint64_t)h*aw) w=(uint64_t)h*aw/ah;
    else h=(uint64_t)w*ah/aw;
    if (!w || !h) return 0;
    *out=(Rect){a.x+(a.w-w)/2,a.y+(a.h-h)/2,w,h};
    return 1;
}
