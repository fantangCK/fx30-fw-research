/* Host-only model of the production Looks table and aligned write windows. */
#include <assert.h>
#define RAMFX_DIAGNOSTICS
#include "../modules/creative-look/cl.h"

static unsigned char map[MAP_BYTES], aux[7][WINDOW];
static unsigned reject;

static int sample(void *ctx, unsigned address, unsigned char *out, unsigned n)
{
    (void)ctx;
    if (address == INDEX) {
        assert(n == MAP_BYTES);
        memcpy(out, map, n);
    } else if (address >= AUX) {
        unsigned i = (address - AUX) / STRIDE;
        assert(n == WINDOW && i < 7 && address == AUX + i*STRIDE);
        memcpy(out, aux[i], n);
    } else {
        unsigned i = (address - GRID + 40) / (2*STRIDE);
        assert(n == WINDOW && i < 5 && address == GRID - 40 + 2*i*STRIDE);
        memset(out, 0, n);
        memcpy(out + 40, stock_matrices + i*MATRIX, MATRIX);
    }
    return 1;
}

static int replace(void *ctx, unsigned address, const unsigned char *from,
                   const unsigned char *to, unsigned n)
{
    unsigned char actual[WINDOW];
    sample(ctx, address, actual, n);
    assert(!memcmp(actual, from, n));
    if (address == reject) return 0;
    memcpy(address == INDEX ? map : aux[(address - AUX)/STRIDE], to, n);
    return 1;
}

int main(void)
{
    indices(map + 30, 0);
    assert(!strcmp(ramfx_cl_failure(), "Look Idle"));
    assert(ramfx_cl_transaction(NULL, 4, sample, replace) == -2);
    indices(map + 30, 2);
    assert(ramfx_cl_transaction(NULL, 2, sample, NULL) == -1);
    assert(!strcmp(ramfx_cl_failure(), "MC A0000000 00:16/00 N14"));
    indices(map + 30, 0);
    map[31] ^= 1;
    assert(ramfx_cl_transaction(NULL, 2, sample, NULL) == -1);
    assert(!strcmp(ramfx_cl_failure(), "M? A0000000 01:03/02 N01"));
    map[31] ^= 1;
    for (int p = 1; p <= 3; ++p) {
        assert(!ramfx_cl_transaction(NULL, p, sample, replace));
#ifdef RAMFX_LOOK_RECOVERY
        atomic_store(&current, 0);
        aux[6][40] ^= 1;
        assert(ramfx_cl_transaction(NULL, p, sample, NULL) == -1);
        assert(!ramfx_cl_current());
        aux[6][40] ^= 1;
        assert(!ramfx_cl_transaction(NULL, p, sample, NULL));
        assert(ramfx_cl_current() == p);
        atomic_store(&current, 0);
#endif
        reject = INDEX;
        assert(ramfx_cl_transaction(NULL, 0, sample, replace) == -1);
        assert(!strcmp(ramfx_cl_failure(), "CL: detach map"));
        reject = AUX + STRIDE;
        assert(ramfx_cl_transaction(NULL, 0, sample, replace) == -1);
        assert(!strcmp(ramfx_cl_failure(), "CL: aux write"));
        assert(ramfx_cl_current() == p);
        reject = 0;
        assert(!ramfx_cl_transaction(NULL, 0, sample, replace));
        assert(!ramfx_cl_current());
        assert(!memcmp(map + 30, stock_indices, sizeof stock_indices));
        for (unsigned i = 0; i < 7; ++i)
            assert(!memcmp(aux[i] + 40, zeros, MATRIX));
    }
    puts("PASS Looks restore, rejected writes and rollback");
}
