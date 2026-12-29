#include "features.h"
#include <string.h>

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

int og_guide(Rect a, uint32_t aw, uint32_t ah, Rect *out) {
    return fit_rect(a,aw,ah,out);
}
