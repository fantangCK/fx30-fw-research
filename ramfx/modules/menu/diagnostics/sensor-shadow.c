#include "sensor-shadow.h"
/* FX30 6.01 descriptor RAM, not physical register readback. Each row is
 * {u16 command, u8 data, u8 reserved}. Stock loader columns 11 and 12. */
int sensor_shadow(void *ctx, adc14_stable_reader read_line, unsigned char out[7])
{
    static const struct { unsigned addr, cmd; unsigned char slow, fast; } fields[] = {
        {0x1123de8, 0x001, 1, 2}, {0x1123ef8, 0x052, 0x7e, 0x90},
        {0x1123efc, 0x053, 0, 4}, {0x1123f78, 0x0d7, 0x82, 2},
        {0x1123f7c, 0x0d8, 0x11, 0x10}, {0x112400c, 0x515, 3, 0},
        {0x11241e8, 0xa83, 3, 1}
    };
    unsigned char buf[64];
    int slow = 1, fast = 1;
    for (unsigned pass=0; pass<2; ++pass) {
        unsigned prev = 0;
        for (unsigned i=0; i<7; ++i) {
            unsigned base = fields[i].addr & ~63u, k = fields[i].addr & 63u;
            if (base != prev && read_line(ctx, base, buf, sizeof buf) != 1) return -2;
            prev = base;
            if ((buf[k] | ((unsigned)buf[k+1]<<8)) != fields[i].cmd) return -3;
            unsigned char v = buf[k+2];
            if (pass && out[i] != v) return -4;
            out[i] = v;
            slow &= v == fields[i].slow;
            fast &= v == fields[i].fast;
        }
    }
    return slow ? 11 : fast ? 12 : 0;
}

