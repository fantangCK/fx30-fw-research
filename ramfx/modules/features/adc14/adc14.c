/* FX30 6.01: enum table, not a measurement of ADC bit depth. */
#include "adc14.h"
#include <string.h>

static const char *last = "Not probed";
const char *ramfx_adc14_status(void) { return last; }
/* Force only the two selector immediates; exact preimages are checked by the
 * DMA transaction in og4-live.c.  This is reversible and not an ADC register write. */
int ramfx_adc14_force(unsigned mode) { (void)mode; return -1; }

int ramfx_adc14_decode(const unsigned char data[64])
{
    /* cpapp-b-stock.bin offset 0x118dc0, tools/adc14/adc14_check.c */
    static const unsigned char tail[] = {0x70,0x47,0,0xbf};
    static const unsigned char guard[] = {
        1,0xa0,0,0, 2,0xa0,0,0, 1,0xa1,0,0, 2,0xa1,0,0,
        0xf0,0xb5,3,0xaf,0x2d,0xe9,0,7,5,0x46,0x0c,0x46,0xe9,0x6d,0x8e,0x68
    };
    if (!data) return -2;
    if (memcmp(data,tail,sizeof tail) || memcmp(data+12,guard,sizeof guard))
        return -3;
    for (unsigned i=4; i<=8; i+=4)
        if (data[i] || data[i+2] || data[i+3] ||
            (data[i+1]!=0xa0 && data[i+1]!=0xa1)) return -4;
    return (data[5]==0xa1)*2 + (data[9]==0xa1);
}

/* FX30 6.01 only. No write callback or caller-selected CP address. */
int ramfx_adc14_bridge(void *ctx, adc14_stable_reader read_line)
{
    unsigned char data[64] = {0};
    if (!ctx || !read_line) return -1;
    if (read_line(ctx, 0x220dc0u, data, sizeof data) != 1) return -2;
    return ramfx_adc14_decode(data);
}

#ifdef RAMFX_ADC14_LAB
/* The adapter rechecks the complete preimage immediately before DMA.
 * A failed transfer may have landed: never blindly retry or roll back. */
int ramfx_adc14_transaction(void *ctx, unsigned mode, adc14_stable_reader read_line,
                            adc14_replace replace)
{
    static const unsigned char suffix[] = {
        8,0x68,0x31,0x88,0x6f,0xf2,0x8c,0xf4,0x40,0xf2,
        0x6e,0x18,0,0x28,0xe0,0x60,0xc0,0xf2,0xa3,0x28
    };
    unsigned char before[64], after[64], actual[64];
    const unsigned addr = 0x220dc0u;
    if (!ctx || !read_line || !replace || mode < 1 || mode > 3) return -1;
    if (read_line(ctx, addr, before, 64) != 1) return -2;
    int state = ramfx_adc14_decode(before);
    if (state < 0) return state;
    if (memcmp(before+44, suffix, sizeof suffix)) return -3;
    if (state == 2) return -5;
    int target = mode == 1 ? 3 : mode == 2 ? 0 : 1;
    if (state == target) return state;
    if (state != 1 && target != 1) return -6;
    memcpy(after, before, 64);
    after[5] = 0xa0 + (target >> 1);
    after[9] = 0xa0 + (target & 1);
    int ok = replace(ctx, addr, before, after, 64);
    if (read_line(ctx, addr, actual, 64) != 1 || ok != 1 || memcmp(actual, after, 64))
        return -7;
    return target;
}
#endif

const char *ramfx_adc14_select(unsigned mode)
{
    static const char *const states[] = {
        "Table A000/A000", "Stock A000/A100", "Mixed A100/A000", "Table A100/A100"
    };
#ifdef RAMFX_ADC14_LAB
    int rc = mode ? ramfx_adc14_change(mode) : ramfx_adc14_probe();
    if (rc == -5) return last = "Mixed table: refused";
    if (rc == -6) return last = "Restore Stock first";
    if (rc == -7) return last = "Unverified: probe again";
#else
    if (mode) return "Mode changes disabled";
    int rc = ramfx_adc14_probe();
#endif
    if ((unsigned)rc < sizeof states / sizeof states[0]) {
        last = states[rc];
        return NULL;
    }
    last = rc == -2 ? "CP read unstable/failed" : rc == -3 ? "CP guard mismatch" :
           rc == -4 ? "Unknown CP table" : "CP setup failed";
    return last;
}
