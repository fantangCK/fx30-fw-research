/* SPDX-License-Identifier: GPL-3.0-only */
#include "../features.h"
#include "cl-data.h"
#include "cl.h"
#include "look-engine.h"
#include <string.h>
#include <stdatomic.h>

/* Native menu callbacks are serialized. The paint thread reads only the committed pack. */
static atomic_int current;
#if defined(RAMFX_CL_RB_TEST) || defined(RAMFX_DIAGNOSTICS)
#include <stdio.h>
static const char *failure = "Look Idle";
const char *ramfx_cl_failure(void) { return failure; }
void ramfx_cl_mark_success(void) { failure = "Look Applied"; }
void ramfx_cl_reset_failure(void) { failure = "CL: DMA setup"; }
#define CL_STAGE(message) (failure = "CL: " message)
#else
#define CL_STAGE(message) ((void)0)
#endif
enum { CL_ORIGINAL = 0, CL_FL2_FL3 = 1, CL_FUJIFILM = 2, CL_LEICA = 3, CL_RB_SWAP = 4,
       INDEX = 0x01329a40, AUX = 0x0132dc80, GRID = 0x01329aa8,
       STRIDE = 768, MATRIX = 576, WINDOW = 640, MAP_BYTES = 128 };
static const unsigned char *const packs[] = {NULL, fl2fl3, fuji, leica};

/* Deliberate lab surface: keep only the four validated non-stock paths. */
static int allowed_pack(int pack)
{
    return pack >= CL_ORIGINAL && pack <= CL_RB_SWAP;
}
static const unsigned char zeros[MATRIX];
#ifdef RAMFX_CL_RB_TEST
/* Q10 off-diagonal encoding for rows [0,0,1], [0,1,0], [1,0,0]. */
static const short rb_swap[48][6] = {
    [0 ... 47] = {0, -1024, 0, 0, -1024, 0}
};
_Static_assert(sizeof rb_swap == MATRIX, "CL test slot size");
#endif
static unsigned char before[7][WINDOW], after[7][WINDOW];

int ramfx_cl_current(void) { return atomic_load(&current); }
#ifdef RAMFX_LOOK_TONE
/* Tone engine is a separate translation unit; see look-engine.h. */
#endif

static const unsigned char *matrix(int pack, unsigned slot)
{
    if (!pack || (pack == 1 && slot >= 4)) return zeros;
#ifdef RAMFX_CL_RB_TEST
    if (pack == CL_RB_SWAP) return (const unsigned char *)rb_swap;
#endif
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

#if defined(RAMFX_DIAGNOSTICS) || (defined(RAMFX_CL_RB_TEST) && defined(RAMFX_CL_DIAG))
static void diagnose(void *ctx, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                     const unsigned char *map, unsigned first, unsigned count, int old)
{
    static char detail[32];
    unsigned char expected[sizeof stock_indices], buf[WINDOW];
    char kind = '?', slots[] = "-------";
    /* Fuji, Leica and RB share the same index map. */
    for (int p = 0; p <= 2; ++p) {
        indices(expected, p);
        if (!memcmp(map, expected, sizeof expected)) kind = "01C"[p];
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (!read_window(ctx, AUX + i*STRIDE, buf, WINDOW)) {
            slots[i] = '!';
            break;
        }
        slots[i] = '?';
#ifdef RAMFX_CL_RB_TEST
        const int last_pack = 4;
#else
        const int last_pack = 3;
#endif
        for (int p = 0; p <= last_pack; ++p) {
            if (p == 1 && i >= 4) continue; /* unused FL slots are zero */
            if (!memcmp(buf + 40, matrix(p, i), MATRIX))
                slots[i] = slots[i] == '?' ? "01FLR"[p] : '*';
        }
    }
#ifdef RAMFX_DIAGNOSTICS
    indices(expected, old);
    snprintf(detail, sizeof detail, "M%c A%s %02u:%02X/%02X N%02u",
             kind, slots, first, (unsigned)map[first], (unsigned)expected[first], count);
#else
    snprintf(detail, sizeof detail, "CL M%c A%s i%02u:%02X n%02u P%d",
             kind, slots, first, (unsigned)map[first], count, old);
#endif
    failure = detail;
}
#endif

#ifdef RAMFX_LOOK_RECOVERY
/* A newly loaded menu can start with an already populated CP table.
   Fuji and Leica share indices, so require exactly one complete match. */
static int identify_pack(void *ctx, const unsigned char *map,
                         int (*read_window)(void *, unsigned, unsigned char *, unsigned))
{
    unsigned char expected[sizeof stock_indices], buf[WINDOW];
    unsigned candidates = 0;
    for (int p = 1; p <= 3; ++p) {
        indices(expected, p);
        if (!memcmp(map, expected, sizeof expected)) candidates |= 1u << p;
    }
    for (unsigned i = 0; candidates && i < 7; ++i) {
        if (!read_window(ctx, AUX + i*STRIDE, buf, WINDOW)) return 0;
        for (int p = 1; p <= 3; ++p)
            if ((candidates & (1u << p)) && memcmp(buf + 40, matrix(p, i), MATRIX))
                candidates &= ~(1u << p);
    }
    for (int p = 1; p <= 3; ++p)
        if (candidates == (1u << p)) return p;
    return 0;
}
#endif

/* Identify the live CP pack without trusting the module-local `current`.
 * The index bytes are only a partial discriminator (Fuji and Leica share a
 * map), so a non-stock candidate must also match every auxiliary matrix.
 * Returns 0..3 for a complete stock/custom state, or -1 for read failure,
 * mixed state, or foreign bytes. */
static int identify_live_pack(void *ctx, int (*read_window)(void *, unsigned, unsigned char *, unsigned))
{
    unsigned char original[MAP_BYTES], expected[MAP_BYTES], buf[WINDOW];
    if (!read_window(ctx, INDEX, original, MAP_BYTES)) return -1;
    unsigned candidates = 0;
    for (int p = 0; p <= 3; ++p) {
        memcpy(expected, original, MAP_BYTES);
        indices(expected + 30, p);
        if (!memcmp(original, expected, MAP_BYTES)) candidates |= 1u << p;
    }
    if (!candidates) return -1;
    for (unsigned i = 0; i < 5; ++i) {
        if (!read_window(ctx, GRID - 40 + 2*i*STRIDE, buf, WINDOW) ||
            memcmp(buf + 40, stock_matrices + i*MATRIX, MATRIX)) return -1;
    }
    for (unsigned i = 0; i < 7; ++i) {
        if (!read_window(ctx, AUX + i*STRIDE, buf, WINDOW)) return -1;
        for (int p = 0; p <= 3; ++p)
            if ((candidates & (1u << p)) && memcmp(buf + 40, matrix(p, i), MATRIX))
                candidates &= ~(1u << p);
    }
    for (int p = 0; p <= 3; ++p)
        if (candidates == (1u << p)) return p;
    return -1;
}

/* Reconcile the desired menu pack with the live CP state.  This is the only
 * entry point suitable for a resume watchdog: if the CP table was reset while
 * AP memory survived, the live stock state is adopted as the transaction
 * baseline before re-applying the desired pack.  Mixed/foreign CP bytes are
 * left untouched. */
int ramfx_cl_reconcile(void *ctx, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                       int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned))
{
    int live = identify_live_pack(ctx, read_window);
    if (live < 0) return -1;
    int desired = ramfx_cl_current();
    if (desired < 0) {
        /* A previous transaction ended in an unknown state, but the live
         * probe has now proved a complete pack.  Adopt it rather than
         * overwriting a state the user may have recovered manually. */
        atomic_store(&current, live);
        return 0;
    }
    if (live == desired) return 0;
    atomic_store(&current, live);
    int rc = ramfx_cl_transaction(ctx, desired, read_window, replace);
    if (rc == -1) {
        /* A clean refusal/rollback can be retried after CP becomes ready.
         * Preserve the user's desired pack as the watchdog state; the next
         * reconcile will probe and adopt the live baseline again.  A -2
         * incomplete/unknown transaction still wins and disables rewriting. */
        atomic_store(&current, desired);
    }
    return rc;
}

/* The transport compares the entire aligned window before each write and reads it back. */
int ramfx_cl_transaction(void *ctx, int pack, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                         int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned))
{
    int old = ramfx_cl_current();
#ifdef RAMFX_CL_RB_TEST
    if (!allowed_pack(old) || !allowed_pack(pack)) return -2;
#else
    if (!allowed_pack(old) || pack == CL_RB_SWAP) return -2;
#endif
    unsigned char original[MAP_BYTES], stock[MAP_BYTES], target[MAP_BYTES], buffer[WINDOW];
    CL_STAGE("index read");
    if (!read_window(ctx, INDEX, original, MAP_BYTES)) return -1;
    memcpy(stock, original, MAP_BYTES);
    indices(stock + 30, old);
#ifdef RAMFX_LOOK_RECOVERY
    if (!old && memcmp(original, stock, MAP_BYTES)) {
        old = identify_pack(ctx, original + 30, read_window);
        indices(stock + 30, old);
    }
#endif
    CL_STAGE("index mismatch");
    if (memcmp(original, stock, MAP_BYTES)) {
#if defined(RAMFX_CL_RB_TEST) || defined(RAMFX_DIAGNOSTICS)
        unsigned first = 0, count = 0;
        for (unsigned i = 0; i < sizeof stock_indices; ++i) {
            if (original[30+i] == stock[30+i]) continue;
            if (!count++) first = i;
        }
#if defined(RAMFX_CL_DIAG) || defined(RAMFX_DIAGNOSTICS)
        diagnose(ctx, read_window, original + 30, first, count, old);
#else
        static char detail[32];
        snprintf(detail, sizeof detail, "CL i%02u got%02X exp%02X n%02u P%d",
                 first, (unsigned)original[30+first], (unsigned)stock[30+first], count, old);
        failure = detail;
#endif
#endif
        return -1;
    }
    indices(stock + 30, 0);
    memcpy(target, stock, MAP_BYTES);
    indices(target + 30, pack);
    CL_STAGE("stock check");
    for (unsigned i = 0; i < 5; ++i) {
        if (!read_window(ctx, GRID - 40 + 2*i*STRIDE, buffer, WINDOW) ||
            memcmp(buffer + 40, stock_matrices + i*MATRIX, MATRIX)) return -1;
    }
    CL_STAGE("aux check");
    for (unsigned i = 0; i < 7; ++i) {
        if (!read_window(ctx, AUX + i*STRIDE, before[i], WINDOW) ||
            memcmp(before[i] + 40, matrix(old, i), MATRIX)) return -1;
        memcpy(after[i], before[i], WINDOW);
        memcpy(after[i] + 40, matrix(pack, i), MATRIX);
    }
#ifdef RAMFX_LOOK_RECOVERY
    if (old != ramfx_cl_current()) {
        CL_STAGE("index changed");
        if (!read_window(ctx, INDEX, buffer, MAP_BYTES) ||
            memcmp(buffer, original, MAP_BYTES)) return -1;
        atomic_store(&current, old);
    }
#endif
    if (pack == old) return 0;
    /* Disconnect live auxiliary slots before reusing them. Publish the new map last. */
    unsigned attempted = 0;
    CL_STAGE("detach map");
    if (old && !replace(ctx, INDEX, original, stock, MAP_BYTES)) goto rollback;
    CL_STAGE("aux write");
    while (attempted < 7) {
        unsigned i = attempted++;
        if (memcmp(before[i], after[i], WINDOW) &&
            !replace(ctx, AUX + i*STRIDE, before[i], after[i], WINDOW)) goto rollback;
    }
    CL_STAGE("map write");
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


