#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "../modules/creative-look/cl.c"

struct fixture {
    unsigned char index[MAP_BYTES];
    unsigned char grid[5][WINDOW];
    unsigned char aux[7][WINDOW];
    unsigned writes;
    int fail_reads, fail_replaces;
};

static int fix_read(void *ctx, unsigned address, unsigned char *out, unsigned size)
{
    struct fixture *f = ctx;
    if (f->fail_reads) return 0;
    if (address == INDEX && size == MAP_BYTES) {
        memcpy(out, f->index, size);
        return 1;
    }
    for (unsigned i = 0; i < 5; ++i)
        if (address == GRID - 40 + 2*i*STRIDE && size == WINDOW) {
            memcpy(out, f->grid[i], size);
            return 1;
        }
    for (unsigned i = 0; i < 7; ++i)
        if (address == AUX + i*STRIDE && size == WINDOW) {
            memcpy(out, f->aux[i], size);
            return 1;
        }
    return 0;
}

static int fix_replace(void *ctx, unsigned address, const unsigned char *expected,
                       const unsigned char *desired, unsigned size)
{
    struct fixture *f = ctx;
    unsigned char live[WINDOW];
    if (f->fail_replaces || size > sizeof live ||
        !fix_read(ctx, address, live, size) || memcmp(live, expected, size)) return 0;
    if (address == INDEX) memcpy(f->index, desired, size);
    else {
        int done = 0;
        for (unsigned i = 0; i < 7; ++i)
            if (address == AUX + i*STRIDE) {
                memcpy(f->aux[i], desired, size);
                done = 1;
            }
        if (!done) return 0;
    }
    ++f->writes;
    return 1;
}

static void fix_indices(struct fixture *f, int pack)
{
    memcpy(f->index + 30, stock_indices, sizeof stock_indices);
    if (pack == 1) {
        f->index[30+43] = 22; f->index[30+44] = 24;
        f->index[30+47] = 23; f->index[30+48] = 25;
    } else if (pack) {
        static const unsigned char offsets[] = {0,1,6,21,22,27,41,42,43,44,45,46,47,48};
        static const unsigned char combined[] = {22,24,23,22,24,23,26,25,27,28,26,25,27,28};
        for (unsigned i = 0; i < sizeof offsets; ++i)
            f->index[30+offsets[i]] = combined[i];
    }
}

static void fix_init(struct fixture *f, int pack)
{
    memset(f, 0, sizeof *f);
    for (unsigned i = 0; i < MAP_BYTES; ++i) f->index[i] = (unsigned char)(0x40 + i);
    fix_indices(f, pack);
    for (unsigned i = 0; i < 5; ++i) {
        memset(f->grid[i], 0xa5, WINDOW);
        memcpy(f->grid[i] + 40, stock_matrices + i*MATRIX, MATRIX);
    }
    for (unsigned i = 0; i < 7; ++i) {
        memset(f->aux[i], 0xa5, WINDOW);
        memcpy(f->aux[i] + 40, matrix(pack, i), MATRIX);
    }
}

static int live_matches(struct fixture *f, int pack)
{
    unsigned char expected[MAP_BYTES];
    memcpy(expected, f->index, MAP_BYTES);
    indices(expected + 30, pack);
    if (memcmp(f->index, expected, MAP_BYTES)) return 0;
    for (unsigned i = 0; i < 7; ++i)
        if (memcmp(f->aux[i] + 40, matrix(pack, i), MATRIX)) return 0;
    return 1;
}

static int expect(int cond, const char *name)
{
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", name);
        return 1;
    }
    printf("PASS %s\n", name);
    return 0;
}

int main(void)
{
    int fails = 0;
    struct fixture f;

    for (int p = 0; p <= 3; ++p) {
        fix_init(&f, p);
        atomic_store(&current, p);
        char name[64];
        snprintf(name, sizeof name, "exact live pack %d is read-only", p);
        fails += expect(!ramfx_cl_reconcile(&f, fix_read, fix_replace) && !f.writes, name);
    }

    fix_init(&f, 0);
    atomic_store(&current, 2);
    fails += expect(!ramfx_cl_reconcile(&f, fix_read, fix_replace) &&
                    ramfx_cl_current() == 2 && live_matches(&f, 2) && f.writes,
                    "warm-reset stock reapplies fuji");
    unsigned writes = f.writes;
    fails += expect(!ramfx_cl_reconcile(&f, fix_read, fix_replace) && f.writes == writes,
                    "reapplied fuji is idempotent");

    fix_init(&f, 2);
    atomic_store(&current, 0);
    fails += expect(!ramfx_cl_reconcile(&f, fix_read, fix_replace) &&
                    ramfx_cl_current() == 0 && live_matches(&f, 0),
                    "live fuji can be restored to stock");

    fix_init(&f, 3);
    atomic_store(&current, -1);
    fails += expect(!ramfx_cl_reconcile(&f, fix_read, fix_replace) &&
                    ramfx_cl_current() == 3 && !f.writes,
                    "unknown state adopts complete live pack");

    fix_init(&f, 0);
    f.fail_replaces = 1;
    atomic_store(&current, 2);
    fails += expect(ramfx_cl_reconcile(&f, fix_read, fix_replace) == -1 &&
                    ramfx_cl_current() == 2 && !f.writes,
                    "clean transaction failure keeps watchdog desired state");

    fix_init(&f, 2);
    f.aux[3][41] ^= 1;
    atomic_store(&current, 2);
    fails += expect(ramfx_cl_reconcile(&f, fix_read, fix_replace) == -1 &&
                    ramfx_cl_current() == 2 && !f.writes,
                    "mixed live state refuses writes");

    fix_init(&f, 0);
    atomic_store(&current, 2);
    f.fail_reads = 1;
    fails += expect(ramfx_cl_reconcile(&f, fix_read, fix_replace) == -1 && !f.writes,
                    "read failure refuses writes");

    fprintf(stderr, fails ? "cl-reconcile: %d failure(s)\n" : "cl-reconcile: all passed\n", fails);
    return fails != 0;
}
