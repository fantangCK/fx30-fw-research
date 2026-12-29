#pragma once
#include <stdint.h>
#include <stddef.h>
#define FX_PUBLIC __attribute__((visibility("default")))
/* Source owns shutter events and monotonically increasing timestamps (us).
 * Writer receives one complete encoded still; return 1 only after durable
 * commit. Run trigger on an I/O worker, never from a shutter/UI callback. */
typedef int (*FxPhotoWriter)(const void *,size_t,uint64_t);
FX_PUBLIC int pilot_precapture_bind_v1(FxPhotoWriter writer);
FX_PUBLIC int pilot_precapture_half_v1(uint64_t now);
FX_PUBLIC int pilot_precapture_push_v1(const void *frame,size_t bytes,uint64_t now);
FX_PUBLIC int pilot_precapture_trigger_v1(uint64_t now);
FX_PUBLIC void pilot_precapture_cancel_v1(void);
FX_PUBLIC unsigned pilot_precapture_tick_v1(uint64_t now);
/* Optional POSIX sink for a provider-owned, private, writable directory.
 * Binding duplicates the fd; close the original after binding. No DCIM assumptions. */
FX_PUBLIC int pilot_precapture_bind_dir_v1(int dirfd);

/* Async adapter: on the UI thread bind a sink, attach while disabled, then
 * enable via menu. A nonzero session is exclusive; legacy half/push/tick/
 * trigger are disabled until detach. Serialize events and complete encoded
 * frames on a common monotonic microsecond timeline. Provider must check
 * still mode/storage/interlocks, tick periodically and abort on unsafe state.
 * FULL freezes the ring and queues I/O; RELEASE discards only untriggered
 * frames. ABORT/global cancel stops after any in-flight write. Event returns
 * acceptance (TICK: still armed), not durable success. No automatic rearm.
 * Stop callbacks before detach. Busy detach returns 0 without cancelling;
 * retry after writing clears. Success joins worker and unbinds sink. Keep
 * both modules loaded until then. No automatic hardware discovery. */
typedef enum {
    FX_PRE_HALF=1, FX_PRE_FULL, FX_PRE_RELEASE, FX_PRE_TICK, FX_PRE_ABORT
} FxPreEvent;
typedef struct {
    unsigned sink,provider,enabled,armed,writing,failed,cancelled,count,saved;
    size_t bytes;
} FxPreStatus;
FX_PUBLIC uint64_t pilot_precapture_attach_v1(void);
FX_PUBLIC int pilot_precapture_detach_v1(uint64_t session);
FX_PUBLIC int pilot_precapture_event_v1(uint64_t session,FxPreEvent event,uint64_t now);
FX_PUBLIC int pilot_precapture_frame_v1(uint64_t session,const void *frame,size_t bytes,uint64_t now);
FX_PUBLIC int pilot_precapture_status_v1(FxPreStatus *out);
/* Level adapter, alternative to attach_v1. Positive evidence required for
 * every sample. Feed a safe idle baseline, then changes and periodic samples
 * on a monotonic us clock. FULL is authoritative even if HALF drops with it.
 * A new cycle requires both switches released. ABORT via event_v1 is allowed.
 * Only ARMED returns a nonzero press ticket; tag work at capture, not delivery.
 * QUEUED is not a commit: poll status_v1 until !writing. */
enum {
    FX_PRE_STILL=1, FX_PRE_STORAGE_OK=2, FX_PRE_SOURCE_OK=4, FX_PRE_SAFE=8,
    FX_PRE_REQUIRED=FX_PRE_STILL|FX_PRE_STORAGE_OK|FX_PRE_SOURCE_OK|FX_PRE_SAFE,
    FX_PRE_S1=16, FX_PRE_S2=32
};
typedef enum {
    FX_PRE_REJECTED=0, FX_PRE_IDLE, FX_PRE_ARMED, FX_PRE_QUEUED, FX_PRE_WAIT_RELEASE,
    FX_PRE_WAIT_READ, /* only for explicitly split native RAW deliveries */
    FX_PRE_WAIT_ORIGIN /* managed native: CAP observed, AP has not confirmed user S2 */
} FxPreResult;
typedef struct { const void *data; size_t bytes; } FxPrePart;
FX_PUBLIC uint64_t pilot_precapture_attach_levels_v1(void);
/* Strict main JPEG variant of attach_levels. Supply independently verified
 * encoded size (before EXIF rotation). One complete baseline JPEG per parts
 * call. A mismatched envelope aborts the press; no thumbnail/opaque fallback. */
FX_PUBLIC uint64_t pilot_precapture_attach_jpeg_v1(unsigned width,unsigned height);
FX_PUBLIC FxPreResult pilot_precapture_sample_v1(uint64_t session,unsigned flags,
                                                 uint64_t now,uint64_t *ticket);
/* One complete encoded still in 1..32 ordered, nonempty spans. Borrowed until
 * return. Capture time may precede the last poll, never the press or previous
 * accepted frame. Delivery and sample times must be serialized. Frames
 * timestamped exactly at S2 are excluded from the pre-trigger batch. */
FX_PUBLIC int pilot_precapture_parts_v1(uint64_t session,uint64_t ticket,
                                       const FxPrePart *parts,size_t n,
                                       uint64_t captured,uint64_t delivered);

/* Video pre-record is planned separately; this module currently exposes photo pre-capture only. */
