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
    /* 4K open gate: NTSC 23.98p/29.97p, PAL 25p (50p for 4K only).
     * NTSC 29.97p is user-enabled although the reference kit never validated
     * its encoder path; treat its output as unverified. */
    if (region == 0) return rate == 4 || rate == 2;
    if (region == 1) return rate == 3 || (!is57 && rate == 1);
    return 0;
}
#endif
