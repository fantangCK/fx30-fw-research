#pragma once
#include <stdint.h>
#include <stddef.h>
#define FX_PUBLIC __attribute__((visibility("default")))
/* Independent metering adapter. Bind on the menu thread only for a verified
 * OPD producer and private panel presenter; stop/drain and bind(0) on loss,
 * suspend or shutdown. Rebind for a geometry/sequence reset. No LCD input.
 * Submit even when Off: a valid grid establishes receipt, not freshness.
 * Nonzero increasing serials (wrap allowed). Grid is stable, little-endian
 * 12-bit RGGB as in opd_scope.h. Supply a separate aligned, tightly packed
 * straight RGBA4444 panel (R high nibble), capacity in bytes. No retention.
 * Present ONLY on 1; on 0 hide the panel (off/busy/invalid/unbound). */
enum { PILOT_OPD_WIDTH=336, PILOT_OPD_HEIGHT=180,
       PILOT_OPD_PIXELS=PILOT_OPD_WIDTH*PILOT_OPD_HEIGHT };
typedef struct {
    const uint8_t *grid;
    size_t bytes;
    unsigned cols,rows;
    uint32_t sequence;
} PilotMonitorOpdFrameV1;
FX_PUBLIC int pilot_monitor_bind_opd_v1(int available);
FX_PUBLIC int pilot_monitor_opd_source_v1(void);
FX_PUBLIC int pilot_monitor_submit_opd_v1(const PilotMonitorOpdFrameV1 *frame,
                                         uint16_t *panel,size_t capacity);

/* Last validated manual or live sample. Capacity in bytes. Returns 1 only
 * after a validated sample with a selected scope. Never auto-present. */
FX_PUBLIC int pilot_monitor_copy_snapshot_v1(uint16_t *panel,size_t capacity);
