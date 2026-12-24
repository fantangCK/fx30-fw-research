#include "look-check.h"
/* FX30 6.01. Probe only, independent of the active matrix pack. */
#include "look-check-data.h"
char look_check_text[32];

static int check_look_tables(void *ctx, int (*read_span)(void *, unsigned, unsigned char *, unsigned))
{
    static const struct {
        unsigned address, size;
        const unsigned char *expected;
    } ranges[] = {
        {0xd29318, sizeof check_modes, check_modes},
        {0x1043a6c, sizeof check_descs, check_descs},
        {0x13285c8, sizeof check_cmap, check_cmap},
        {0x1328618, sizeof check_colors, check_colors},
        {0x10b000, 17280, NULL}
    };
    unsigned char buf[1024];
    char status[] = "-----";
    unsigned first = 0;
    for (unsigned i = 0; i < sizeof ranges / sizeof ranges[0]; ++i) {
        unsigned start = ranges[i].address, end = start + ranges[i].size;
        status[i] = '+';
        for (unsigned addr = start & ~63u; addr < end;) {
            unsigned n = ((end - addr) + 63u) & ~63u;
            if (n > sizeof buf) n = sizeof buf;
            if (n > 4096 - (addr & 4095)) n = 4096 - (addr & 4095);
            if (!read_span(ctx, addr, buf, n)) {
                status[i] = '!';
                if (!first) first = addr;
                break;
            }
            for (unsigned k = 0; k < n && addr+k < end; ++k) {
                if (addr+k < start) continue;
                unsigned char want = ranges[i].expected ? ranges[i].expected[addr+k-start] : 0;
                if (buf[k] != want) {
                    status[i] = 'X';
                    if (!first) first = addr+k;
                    break;
                }
            }
            if (status[i] != '+') break;
            addr += n;
        }
    }
    snprintf(look_check_text, sizeof look_check_text, "MDCUG %s %08X", status, first);
    return 0;
}

