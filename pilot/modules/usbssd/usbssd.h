#ifndef USBSSD_H
#define USBSSD_H
#include <stdint.h>

enum usbssd_host_state {
    USBSSD_HOST_UNKNOWN, USBSSD_HOST_OFF, USBSSD_HOST_ON,
    USBSSD_HOST_GADGET, USBSSD_HOST_PROBE_FAIL
};
enum usbssd_disk_state {
    USBSSD_DISK_NONE, USBSSD_DISK_PRESENT, USBSSD_DISK_MOUNTED,
    USBSSD_DISK_PROBE_FAIL, USBSSD_DISK_AMBIGUOUS
};

typedef struct {
    int host_state, disk_state, read_only;
    int vbus, bus_ok, roots, devices, storage_if, path_ok, subtree, changed;
    unsigned queue_kb, requests;
    char fs[32], mount_dev[32], interface[48];
    uint64_t interface_ino, device_ino;
    char host_error[48];
    char disk_name[16], disk_model[64], disk_vendor[64];
    uint64_t disk_sectors; /* sysfs size in 512-byte sectors */
    char disk_mount[160], disk_trans[16], disk_speed[16];
} UsbSsdStatus;
#endif
