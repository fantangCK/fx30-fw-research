/* cc -std=c11 -Wall -Wextra -Werror tests/test-adc14.c modules/features/adc14.c */
#include "../modules/features/adc14.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* cpapp-b-stock.bin + 0x118dc0, through the last checked guard. */
static unsigned char line[64] = {
    0x70,0x47,0,0xbf, 0,0xa0,0,0, 0,0xa1,0,0,
    1,0xa0,0,0, 2,0xa0,0,0, 1,0xa1,0,0, 2,0xa1,0,0,
    0xf0,0xb5,3,0xaf,0x2d,0xe9,0,7,5,0x46,0x0c,0x46,0xe9,0x6d,0x8e,0x68
};
static int reads, ok = 1;
static int mock(void *ctx, unsigned addr, unsigned char *out, unsigned n)
{
    assert(ctx == line && addr == 0x220dc0 && n == sizeof line);
    ++reads;
    memcpy(out, line, n);
    return ok;
}
int ramfx_adc14_probe(void) { return ramfx_adc14_bridge(line, mock); }
int main(void)
{
    assert(!strcmp(ramfx_adc14_status(), "Not probed"));
    assert(!ramfx_adc14_select(0));
    assert(!strcmp(ramfx_adc14_status(), "Stock A000/A100"));
    for (unsigned i=1; i<=4; ++i)
        assert(!strcmp(ramfx_adc14_select(i), "Mode changes disabled"));
    assert(reads == 1 && !strcmp(ramfx_adc14_status(), "Stock A000/A100"));
    for (unsigned i=0; i<44; ++i) {
        line[i] ^= 0x80;
        assert(ramfx_adc14_probe() == (i>=4 && i<12 ? -4 : -3));
        line[i] ^= 0x80;
    }
    for (int i=0; i<4; ++i) {
        line[5] = 0xa0 + (i>>1);
        line[9] = 0xa0 + (i&1);
        assert(ramfx_adc14_probe() == i);
    }
    for (ok=0; ok>=-1; --ok) {
        assert(ramfx_adc14_select(0));
        assert(!strcmp(ramfx_adc14_status(), "CP read unstable/failed"));
    }
    assert(ramfx_adc14_bridge(NULL, mock) == -1);
    assert(ramfx_adc14_bridge(line, NULL) == -1);
    assert(ramfx_adc14_decode(NULL) == -2);
    puts("ADC14 bridge tests passed");
}
