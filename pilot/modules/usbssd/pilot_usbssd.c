#define _GNU_SOURCE
#include "pilot_ui.h"
#include "usbssd.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdatomic.h>
#include <string.h>
#include <unistd.h>

PILOT_DECLARE_MODULE_MODEL();

#include "usbssd_power.inc"
#include "usbssd_port_cache.inc"
#include "usbssd_usb.inc"
#include "usbssd_fsys.inc"
#include "usbssd_storage.inc"

/* No persistent snapshot. Bracket the storage scan with role reads and
 * reject disagreement between two independent passes (not an atomic lock). */
static void usbssd_pass(UsbSsdStatus *s)
{
    int before = usbctl_extcon_state(NULL, 0);
    usbssd_probe_disk(s); /* zero-initializes the entire snapshot */
    s->bus_ok = usbssd_bus(s);
    usbssd_power_finish(s, before);
}

static void usbssd_sample(UsbSsdStatus *s)
{
    UsbSsdStatus first;
    usbssd_pass(&first);
    usbssd_pass(s);
    usbssd_reconcile(&first, s);
}

/* Photo export and slot commands must not contend for a disk. */
static atomic_flag g_busy = ATOMIC_FLAG_INIT;
#include "usbssd_writer.inc"
#include "usbssd_client.inc"
#include "usbssd_ap.inc"
static UsbApReader usb_ap_reader;
#if PILOT_USBSSD_LAN_RO
static PilotApi lan_api;
#endif
static const char *usbssd_ap_veto(void)
{
    UsbApState s;
    return usbssd_ap_sample(usb_ap_reader,&s) ? usbssd_ap_block(&s) : "AP USB unknown";
}
#include "usbssd_menu.inc"
#include "usbssd_photo.inc"

__attribute__((visibility("default"))) PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof *api)
        return PILOT_STATUS_INVALID_ARGUMENT;
    usb_ap_reader=api->memory_read;
#if PILOT_USBSSD_LAN_RO
    lan_api=(PilotApi){.abi_version=api->abi_version,.struct_size=sizeof lan_api,
                       .feature_flags=api->feature_flags,.memory_read=api->memory_read};
#endif
    return pilot_ui_register_options("pilot_usbssd.so", usbssd_options,
                                     sizeof usbssd_options / sizeof usbssd_options[0]);
}
