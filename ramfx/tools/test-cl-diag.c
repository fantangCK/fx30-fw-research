#include <assert.h>
#define RAMFX_CL_RB_TEST
#define RAMFX_CL_DIAG
#include "../modules/creative-look/cl.h"

static unsigned reads, bad_map;
static int sample(void *ctx, unsigned addr, unsigned char *out, unsigned size)
{
    memset(out, 0, size);
    unsigned i = reads++;
    if (!i) {
        assert(addr == INDEX && size == MAP_BYTES);
        indices(out + 30, 2);
        out[31] ^= bad_map;
        return 1;
    }
    assert(i <= 7 && addr == AUX + (i-1)*STRIDE && size == WINDOW);
    int pack = *(int *)ctx;
    if (pack < 0) return i != 3;
    memcpy(out + 40, matrix(pack, i-1), MATRIX);
    return 1;
}

int main(void)
{
    const char *slots[] = {"0000000", "1111000", "FFFFFFF", "LLLLLLL", "RRRRRRR"};
    for (int p = -1; p <= 4; ++p) {
        reads = 0;
        bad_map = p == 0;
        /* A call to the NULL write callback would fail the test. */
        assert(ramfx_cl_transaction(&p, 4, sample, NULL) == -1);
        puts(ramfx_cl_failure());
        assert(reads == (p < 0 ? 4 : 8) && ramfx_cl_current() == 0);
        assert(strstr(failure, p < 0 ? "00!----" : slots[p]));
        assert(strstr(failure, bad_map ? "M?" : "MC"));
        assert(strstr(failure, "i00:16 n14 P0"));
    }
}
