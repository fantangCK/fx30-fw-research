#define _GNU_SOURCE
#include "pilot_ui.h"
#include "usbssd.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
#endif
#ifndef PILOT_USBSSD_HOST_LAB
#define PILOT_USBSSD_HOST_LAB 0
#endif
PILOT_DECLARE_MODULE_MODEL();

#ifdef USBSSD_FIXTURE
static char g_usbssd_root[384];
#else
#define g_usbssd_root ""
#endif

/* Single-line sysfs attributes: never accept a partial read as a value. */
static int attribute(const char *base, const char *leaf, char *out, size_t cap)
{
    char path[1536];
    out[0] = 0;
    if ((size_t)snprintf(path, sizeof path, "%s/%s", base, leaf) >= sizeof path)
        return 0;
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    int ok = fgets(out, cap, f) && strchr(out, '\n') && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!ok) out[0] = 0;
    out[strcspn(out, "\n")] = 0;
    return ok;
}

#include "usbssd_usb.inc"
#include "usbssd_storage.inc"

/* No persistent snapshot. Bracket the storage scan with role reads and
 * reject disagreement between two independent passes (not an atomic lock). */
static void usbssd_pass(UsbSsdStatus *s)
{
    int before = usbctl_extcon_state(NULL, 0);
    usbssd_probe_disk(s); /* zero-initializes the entire snapshot */
    s->bus_ok = usbssd_bus(s);
    s->vbus = usbssd_vbus();
    s->host_state = usbctl_extcon_state(s->host_error, sizeof s->host_error);
    s->changed = before != s->host_state;
}

static void usbssd_reconcile(const UsbSsdStatus *first, UsbSsdStatus *s)
{
    if (s->changed || memcmp(first, s, sizeof *s)) {
        memset(s, 0, sizeof *s);
        s->changed = 1;
        s->vbus = -1;
        s->host_state = USBSSD_HOST_PROBE_FAIL;
        s->disk_state = USBSSD_DISK_PROBE_FAIL;
        strcpy(s->host_error, "Changed; rescan");
    }
}

static void usbssd_sample(UsbSsdStatus *s)
{
    UsbSsdStatus first;
    usbssd_pass(&first);
    usbssd_pass(s);
    usbssd_reconcile(&first, s);
}

#if PILOT_USBSSD_HOST_LAB
#include "usbssd_host_lab.inc"
#endif
#include "usbssd_menu.inc"

__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof *api)
        return PILOT_STATUS_INVALID_ARGUMENT;
#if PILOT_USBSSD_HOST_LAB
    usbssd_load_config(api);
    usbssd_options[4].value = g_valid && g_cfg.enabled;
    if (!g_valid) atomic_store(&g_result, LAB_CONFIG);
#endif
    return pilot_ui_register_options("pilot_usbssd.so", usbssd_options,
                                     sizeof usbssd_options / sizeof usbssd_options[0]);
}
