#pragma once
#include <stdint.h>

/* Local FX30 protocol, not binary-compatible with A7M4. One request per
 * connection. Epoch changes at service restart, generation on transitions.
 * Explicit commands never invert whatever state happens to be current. */
#define SSD_PROTOCOL 0x53534402u
#define SSD_ENDPOINT "/tmp_wbshd/pilot_usbssd.sock"
enum SsdCommand { SSD_QUERY, SSD_ENABLE, SSD_DISABLE, SSD_SLOT1, SSD_SLOT2, SSD_EJECT };
enum SsdPhase { SSD_OFF, SSD_WAIT_CC, SSD_LINK, SSD_VERIFY, SSD_READY, SSD_DRAIN,
                SSD_EJECTED, SSD_SUSPENDED, SSD_ERROR, SSD_RECOVERY };
typedef struct {
    uint64_t device, interface, block, sectors;
} SsdIdentity;
typedef struct {
    uint32_t protocol, op;
    uint64_t epoch, generation;
} SsdRequest;
typedef struct {
    uint32_t protocol, op;
    uint64_t epoch, generation;
    int32_t result;
    uint32_t phase, slot, media_online, recording_busy, open_count;
    SsdIdentity disk; /* Only present for a verified online volume. */
} SsdReply;
_Static_assert(sizeof(SsdRequest)==24 && sizeof(SsdReply)==80,"SSD IPC layout");

static inline int ssd_reply_valid(const SsdRequest *q,const SsdReply *r)
{
    if (r->protocol!=SSD_PROTOCOL || r->op!=q->op || !r->epoch || !r->generation ||
        r->slot<1 || r->slot>2 || r->phase>SSD_RECOVERY || r->result>0 ||
        r->media_online!=(r->phase==SSD_READY) || r->recording_busy>1) return 0;
    if (r->media_online && (!r->disk.device || !r->disk.interface || !r->disk.block ||
                            !r->disk.sectors)) return 0;
    if (q->op==SSD_QUERY) return !r->result;
    if (r->epoch!=q->epoch || r->generation<q->generation) return 0;
    if (r->result) return 1;
    if (r->generation==q->generation) return 0;
    switch (q->op) {
    case SSD_ENABLE: return r->phase==SSD_WAIT_CC;
    case SSD_DISABLE: return r->phase==SSD_DRAIN || r->phase==SSD_OFF;
    case SSD_EJECT: return r->phase==SSD_DRAIN || r->phase==SSD_EJECTED;
    case SSD_SLOT1: case SSD_SLOT2: return r->slot==(q->op==SSD_SLOT1?1u:2u) &&
        (r->phase==SSD_OFF || r->phase==SSD_EJECTED);
    default: return 0;
    }
}
