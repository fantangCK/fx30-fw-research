#pragma once
#include "usbssd_proto.h"
#include "usbssd.h"

/* Independent supervisor. All methods are serialized on its worker, not on
 * the UI thread. The adapter must have exclusive port ownership, bounded
 * operations and verified readback. No raw role writes live in this core. */
typedef struct {
    uint64_t epoch, generation;
    SsdIdentity disk;
    uint64_t first, sectors;
    uint32_t serial, slot, rm_index;
} SsdMedia;

/* Adapter-owned, live and exactly restorable port configuration. id is an
 * opaque identity for the complete policy, NOT a role enum, CC status or
 * the boot default. Zero means no evidence. Sequence increases on actual
 * hardware readback in this session, never on a cached log or command ack. */
typedef struct {
    uint64_t epoch, generation, id, sequence;
} SsdPolicy;

typedef struct {
    /* Unknown is not idle. While online, native_valid is for the exact
     * generation and slot, not just any drive that has mounted. */
    int known, standby, recording, peer_idle, port_owned, source_confirmed;
    int cc, exclusive, native_valid, lost;
    SsdPolicy policy;
    SsdMedia native; /* verified mount receipt, not the requested candidate */
    unsigned open_count;
    /* Always sample both runtime_status fields, even when already Host.
     * WAKE_PM acquires ownership; the next sample must confirm it. */
    UsbSsdStatus usb;
} SsdInputs;

enum SsdStep {
    SSD_WAKE_PM=1, SSD_ARM_TYPEC, SSD_SELECT_CC, SSD_ORIENT, SSD_START_HOST,
    SSD_BIND_SLOT, SSD_UNBIND_SLOT, SSD_STOP_HOST, SSD_RESTORE_ORIENT,
    SSD_RESTORE_CC, SSD_RESTORE_TYPEC, SSD_RESTORE_PM
};
/* Fixed by the adapter at initialization, never inferred from a live bus. */
enum SsdPmProfile { SSD_PM_ON_ON, SSD_PM_AUTO_ON };
typedef struct {
    void *ctx;
    /* Undo must act only on this session's recorded changes, including
     * partial failures. UNBIND must quiesce native I/O, sync a healthy
     * volume, release the handles and confirm removal before success.
     * ARM_TYPEC and RESTORE_TYPEC never dispatch through apply().
     * Never sync a physically disconnected or replaced device. */
    int (*apply)(void *ctx,enum SsdStep step,unsigned cc,const SsdMedia *media,int lost);
    /* Borrow a pinned read-only view of the exact, exclusively held disk. */
    int (*view)(void *ctx,const SsdIdentity *disk);
    /* Borrow a pinned, separate O_RDWR descriptor for the same whole disk.
     * Never reopen by name. Optional until the native proxy is installed. */
    int (*write_view)(void *ctx,const SsdIdentity *disk);
    /* WAKE_PM must first acquire a native lease scoped to media. Read
     * the settled, complete policy under that lease and identify the exact
     * desired source policy. -EAGAIN means a prior operation is unsettled.
     * Keep both snapshots pinned through verified restore. No default IDs. */
    int (*read_policy)(void *ctx,const SsdMedia *,SsdPolicy *live,uint64_t *source_id);
    /* Atomically validate lease, safety gates and expected snapshot before
     * changing policy. Bounded, one shot; even errors may have effects.
     * A driver's unconditional scalar ioctl cannot implement this contract. */
    int (*exchange)(void *ctx,const SsdPolicy *expected,uint64_t target_id);
    enum SsdPmProfile pm_profile;
} SsdAdapter;

typedef struct {
    SsdAdapter hw;
    SsdReply state;
    SsdMedia media;
    /* File identity is distinct from the sysfs block inode. */
    uint64_t view_dev, view_ino, view_rdev;
    SsdPolicy preimage;
    uint64_t source_id, last_policy;
    int previous_role, pm_check, role_confirmed;
    unsigned applied, cc, drain_to;
    int lost;
    uint64_t since, now;
} SsdDaemon;

/* No real FX30 adapter is installed until the power and slot ABI are verified. */
int ssd_init(SsdDaemon *,uint64_t epoch,const SsdAdapter *);
SsdReply ssd_command(SsdDaemon *,const SsdRequest *,const SsdInputs *);
void ssd_tick(SsdDaemon *,uint64_t now_ms,const SsdInputs *);
int ssd_suspend(SsdDaemon *,const SsdInputs *);
int ssd_resume(SsdDaemon *);
/* Service owner supplies a fresh hardware sample even on timer-only ticks.
 * Create the listener in a private runtime directory. Never replace an
 * existing socket. Caller owns its lifecycle, including path cleanup. */
typedef int (*SsdSample)(void *ctx,SsdInputs *out);
int ssd_listen(const char *path);
int ssd_dispatch(SsdDaemon *,int listener,SsdSample);
int ssd_serve_peer(SsdDaemon *,int connected_fd,const SsdInputs *);
/* For NEW routing decisions only. An existing SSD handle never falls back
 * to a physical card. Use the bind token, not the UI state generation. */
int ssd_owns_rm(const SsdDaemon *,unsigned rm_index,uint64_t epoch,uint64_t generation);

/* Serialized MediaCommon boundary. Whole-disk LBAs, 512 bytes per sector.
 * During staged mount the only permitted operation is a probe read. */
enum SsdIo { SSD_PROBE_READ, SSD_READ, SSD_WRITE, SSD_FLUSH };
int ssd_transfer(SsdDaemon *,const SsdInputs *,const SsdMedia *handle,
                 enum SsdIo,uint64_t lba,unsigned sectors,void *buffer);
