/* SPDX-License-Identifier: GPL-3.0-only */
#include "features.h"
#include "cl-data.h"
#include <string.h>
#include <stdatomic.h>

/* Native menu callbacks are serialized. The paint thread reads only the committed pack. */
static atomic_int current;
enum { INDEX = 0x01329a40, AUX = 0x0132dc80, GRID = 0x01329aa8,
       STRIDE = 768, MATRIX = 576, WINDOW = 640, MAP_BYTES = 128 };
static const unsigned char *const packs[] = {NULL, fl2fl3, fuji, leica};
static const unsigned char zeros[MATRIX];
static unsigned char before[7][WINDOW], after[7][WINDOW];

int ramfx_cl_current(void) { return atomic_load(&current); }

static const unsigned char *matrix(int pack, unsigned slot)
{
    if (!pack || (pack == 1 && slot >= 4)) return zeros;
    return packs[pack] + slot * MATRIX;
}

static void indices(unsigned char *map, int pack)
{
    static const unsigned char offsets[] = {0,1,6,21,22,27,41,42,43,44,45,46,47,48};
    static const unsigned char combined[] = {22,24,23,22,24,23,26,25,27,28,26,25,27,28};
    memcpy(map, stock_indices, sizeof stock_indices);
    if (pack == 1) {
        map[43] = 22; map[44] = 24; map[47] = 23; map[48] = 25;
    } else if (pack) {
        for (unsigned i = 0; i < sizeof offsets; ++i) map[offsets[i]] = combined[i];
    }
}

/* The transport compares the entire aligned window before each write and reads it back. */
int ramfx_cl_transaction(void *ctx, int pack, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                         int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned))
{
    int old = ramfx_cl_current();
    if (old < 0 || (unsigned)pack >= 4) return -2;
    unsigned char original[MAP_BYTES], stock[MAP_BYTES], target[MAP_BYTES], buffer[WINDOW];
    if (!read_window(ctx, INDEX, original, MAP_BYTES)) return -1;
    memcpy(stock, original, MAP_BYTES);
    indices(stock + 30, old);
    if (memcmp(original, stock, MAP_BYTES)) return -1;
    indices(stock + 30, 0);
    memcpy(target, stock, MAP_BYTES);
    indices(target + 30, pack);
    for (unsigned i = 0; i < 5; ++i) {
        if (!read_window(ctx, GRID - 40 + 2*i*STRIDE, buffer, WINDOW) ||
            memcmp(buffer + 40, stock_matrices + i*MATRIX, MATRIX)) return -1;
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (!read_window(ctx, AUX + i*STRIDE, before[i], WINDOW) ||
            memcmp(before[i] + 40, matrix(old, i), MATRIX)) return -1;
        memcpy(after[i], before[i], WINDOW);
        memcpy(after[i] + 40, matrix(pack, i), MATRIX);
    }
    if (pack == old) return 0;
    /* Disconnect live auxiliary slots before reusing them. Publish the new map last. */
    unsigned attempted = 0;
    if (old && !replace(ctx, INDEX, original, stock, MAP_BYTES)) goto rollback;
    while (attempted < 7) {
        unsigned i = attempted++;
        if (memcmp(before[i], after[i], WINDOW) &&
            !replace(ctx, AUX + i*STRIDE, before[i], after[i], WINDOW)) goto rollback;
    }
    if (!replace(ctx, INDEX, stock, target, MAP_BYTES)) goto rollback;
    atomic_store(&current, pack);
    return 0;
rollback:
    if (!read_window(ctx, INDEX, buffer, MAP_BYTES)) goto recovery;
    if (!attempted && !memcmp(buffer, original, MAP_BYTES)) return -1;
    if (memcmp(buffer, stock, MAP_BYTES) &&
        !replace(ctx, INDEX, target, stock, MAP_BYTES)) goto recovery;
    while (attempted) {
        unsigned i = --attempted;
        unsigned address = AUX + i*STRIDE;
        if (!read_window(ctx, address, buffer, WINDOW)) goto recovery;
        if (memcmp(buffer, before[i], WINDOW) &&
            !replace(ctx, address, after[i], before[i], WINDOW)) goto recovery;
    }
    if (old && !replace(ctx, INDEX, stock, original, MAP_BYTES)) goto recovery;
    return -1;
recovery:
    atomic_store(&current, -1);
    return -2;
}
