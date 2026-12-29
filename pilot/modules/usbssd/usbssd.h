#ifndef USBSSD_H
#define USBSSD_H
#include <stdint.h>

enum usbssd_host_state {
    USBSSD_HOST_UNKNOWN, USBSSD_HOST_OFF, USBSSD_HOST_ON,
    USBSSD_HOST_GADGET, USBSSD_HOST_PROBE_FAIL,
    USBSSD_HOST_OBSERVED /* FX30 dual extcon + corroboration; not ownership */
};
enum usbssd_disk_state {
    USBSSD_DISK_NONE, USBSSD_DISK_PRESENT, USBSSD_DISK_MOUNTED,
    USBSSD_DISK_PROBE_FAIL, USBSSD_DISK_AMBIGUOUS, USBSSD_DISK_NO_CAPACITY
};

enum usbssd_udc_state { UDC_MISSING, UDC_UNKNOWN, UDC_IDLE, UDC_ATTACHED, UDC_CONFIGURED, UDC_SUSPENDED };

enum usbssd_control { USB_CTRL_UNKNOWN, USB_CTRL_AUTO, USB_CTRL_ON };
enum usbssd_pm_state { USB_PM_UNKNOWN, USB_PM_ACTIVE, USB_PM_SUSPENDED };

typedef struct {
    enum usbssd_udc_state udc;
    enum usbssd_pm_state parent_pm, controller_pm;
    enum usbssd_control parent_control, controller_control;
    int host_state, disk_state, read_only;
    int vbus, bus_ok, roots, devices, storage_if, path_ok, subtree, changed;
    int fsys_letter; /* zero=unobserved binding, negative=unknown; neither grants access */
    int raw_veto; /* optional proc fd check: positive = open, negative = scan failed */
    unsigned queue_kb, requests;
    char fs[32], mount_dev[32], interface[48];
    uint64_t interface_ino, device_ino, block_ino, mount_id;
    char host_error[48];
    char disk_name[16], disk_model[64], disk_vendor[64];
    uint64_t disk_sectors; /* sysfs size in 512-byte sectors */
    char disk_mount[160], disk_trans[16], disk_speed[16];
} UsbSsdStatus;
#endif
