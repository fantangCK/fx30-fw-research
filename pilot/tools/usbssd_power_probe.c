/* FX30 SDB RUNSO only. Never register a module or touch a USB control. */
#define _GNU_SOURCE
#include "../modules/sdb-fx30/sdb_debug_mod.h"
#include "../modules/usbssd/usbssd_power.inc"

static const char *control_name(enum usbssd_control c)
{
    return c == USB_CTRL_AUTO ? "auto" : c == USB_CTRL_ON ? "on" : "?";
}

__attribute__((visibility("default")))
int sdb_probe_main(const PilotApi *api, const char *arg, char *out, size_t cap)
{
    (void)api;
    if (!out || !cap || (arg && *arg)) return -1;
    UsbSsdStatus a, b;
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    usbssd_power_finish(&a, usbctl_extcon_state(NULL, 0));
    usbssd_power_finish(&b, usbctl_extcon_state(NULL, 0));
    usbssd_reconcile(&a, &b);
    static const char *const udc[] = {"missing", "?", "idle", "attached", "configured", "suspended"};
    int n = snprintf(out, cap, "match=%d role=%s udc=%s parent=%s/%c child=%s/%c PORT1=%c block=%s",
                     !b.changed, b.host_state == USBSSD_HOST_GADGET ? "device" :
                     b.host_state == USBSSD_HOST_OFF ? "off" : b.host_state == USBSSD_HOST_ON ? "host" : "?",
                     udc[b.udc], control_name(b.parent_control), usbssd_pm_letter(b.parent_pm),
                     control_name(b.controller_control), usbssd_pm_letter(b.controller_pm),
                     b.vbus < 0 ? '?' : b.vbus ? '1' : '0', usbssd_power_blocker(&b));
    if (n < 0 || (size_t)n >= cap) { out[0] = 0; return -1; }
    return 0;
}
