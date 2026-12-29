#ifndef FX30_USBSSD_WRITER_H
#define FX30_USBSSD_WRITER_H
#include <stddef.h>
#include <stdint.h>

/* Ephemeral consent scope: keep the original private directory fd open.
 * Never persist this identity or silently refresh it on reconnect/resume. */
typedef struct {
    uint64_t mount_id, dev, dir_ino, device_ino, interface_ino, block_ino;
} UsbSsdTarget;

enum {
    USBSSD_WRITTEN = 1, USBSSD_INVALID = -1, USBSSD_TARGET = -2,
    USBSSD_IO = -4, USBSSD_BUSY = -5, USBSSD_DISABLED = -6,
    USBSSD_UNCERTAIN = -7
};

/* Read-only candidate check. Caller must independently confirm the target
 * and source before writing. A successful probe is not authorization. */
__attribute__((visibility("default")))
int pilot_usbssd_target_v1(int dirfd, UsbSsdTarget *out);
/* A trusted still provider attaches an independently confirmed private directory
 * on its worker. Attach/detach never update UI labels. A new session always starts OFF. Stop the producer, drain
 * writes, then detach on disconnect, suspend, mode change or provider teardown.
 * Zero means not attached/detached. Never reuse a previous session after resume. */
__attribute__((visibility("default")))
uint64_t pilot_usbssd_photo_attach_v1(int dirfd, const UsbSsdTarget *confirmed);
__attribute__((visibility("default")))
int pilot_usbssd_photo_detach_v1(uint64_t session);
/* Worker only. Borrow a complete immutable original AFTER normal card save.
 * One call per file, not per shutter event. Never retry UNCERTAIN: the final
 * name may exist but its durability could not be established. */
__attribute__((visibility("default")))
int pilot_usbssd_photo_save_v1(uint64_t session, const char *filename,
                               const void *data, size_t bytes);
#endif
