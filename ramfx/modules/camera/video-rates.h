#ifndef RAMFX_VIDEO_RATES_H
#define RAMFX_VIDEO_RATES_H

/* FX30 native rate IDs. High-speed and DCI modes are not interchangeable. */
static inline int ramfx_hd_os_rate_ok(unsigned region, unsigned rate)
{
    if (region == 0) return rate == 4 || rate == 2 || rate == 0;
    if (region == 1) return rate == 3 || rate == 1;
    return 0;
}

static inline int ramfx_og_rate_ok(unsigned region, unsigned rate, int is57)
{
    /* NTSC 29.97p (rate 2) has no open-gate encoder descriptors in any
     * reference design (23.98p/25p only); record-start reboots confirmed
     * on camera at both 5.7K and 4K (XAVC S).  Both OG modes are strictly
     * 23.98p/25p, PAL 50p is 4K only. */
    if (region == 0) return rate == 4;
    if (region == 1) return rate == 3 || (!is57 && rate == 1);
    return 0;
}
#endif
