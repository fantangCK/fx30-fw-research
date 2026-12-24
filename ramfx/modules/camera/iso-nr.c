#include "../features.h"
#include <stdio.h>
#include <string.h>

/* High ISO NR enum recovered from the 6.01 appFw strings:
 * VAL_setting_still_high_iso_nr_STILL_HIGH_ISO_NR_{HIGH,NORMAL,LOW,OFF,INVALID}.
 * Menu order is the enum order, INVALID is 4. */
static const char *const labels[] = {"High", "Normal", "Low", "Off"};

/* FX30 6.01 appFw.so, pinned to stock sha256
 * 72d9136ff0ace1a10220f3da354fb61b1b8aa61236b62f5a42d5cbe4afb24883.
 * Model setting id 0x3f8 is "setting_still_high_iso_nr" in the settings
 * registry.
 * 0x1e35318 is the generated model setter: w0 = enum value, it writes both
 * model cells (0x2935800/0x2935814) and fires the observers, so the native
 * PID_SET_NR_LEVEL sequence runs exactly as after a menu change.
 * 0x1de9954 is the matching locked read-back of the first cell. The setter,
 * getter prologues, and the setting-name string are checked before calling
 * either address. */
#define ISO_NR_NAME     0x39b9bb5u   /* "setting_still_high_iso_nr" */
#define ISO_NR_SET      0x1e35318u
#define ISO_NR_GET      0x1de9954u

static int site_ok(uintptr_t base)
{
    static const unsigned char set_prologue[8] = {
        0xfd, 0x7b, 0xba, 0xa9, 0xfd, 0x03, 0x00, 0x91
    };
    static const unsigned char get_prologue[8] = {
        0xfd, 0x7b, 0xbd, 0xa9, 0xfd, 0x03, 0x00, 0x91
    };
    if (!base) return 0;
    const void *set = (const void *)(base + ISO_NR_SET);
    const void *get = (const void *)(base + ISO_NR_GET);
    if (memcmp(set, set_prologue, sizeof set_prologue)) return 0;
    if (memcmp(get, get_prologue, sizeof get_prologue)) return 0;
    /* The setting-name pool is part of the executable image and is a safer
     * identity check than guessing a generated registry stride.  In 6.01 the
     * descriptor table is not laid out as id * 0x18; do not reject a valid
     * image because of that implementation detail. */
    static const char name[] = "setting_still_high_iso_nr";
    return memcmp((const void *)(base + ISO_NR_NAME), name, sizeof name - 1) == 0;
}

/* Contract: 0 on success with the native read-back in *after, non-zero
 * without touching base when this is not the pinned 6.01 image. */
static int native_apply(uintptr_t base, unsigned value, unsigned *after)
{
    if (!site_ok(base)) return -1;
    ((void (*)(unsigned))(base + ISO_NR_SET))(value);
    *after = ((unsigned (*)(void))(base + ISO_NR_GET))();
    return 0;
}

const char *ramfx_iso_nr_label(unsigned value)
{
    return value < 4 ? labels[value] : "Unknown";
}

const char *ramfx_iso_nr_select(uintptr_t base, unsigned value)
{
    if (value >= 4)
        return "ISO NR invalid";
    unsigned after = 4;
    if (native_apply(base, value, &after)) {
        fprintf(stderr, "FX30_RAMFX_ISO_NR requested=%u label=%s unverified=site\n",
                value, labels[value]);
        return "ISO NR pending";
    }
    fprintf(stderr, "FX30_RAMFX_ISO_NR requested=%u after=%u\n", value, after);
    if (after >= 4)
        return "ISO NR unreadable";
    return after == value ? NULL : "ISO NR rejected";
}
