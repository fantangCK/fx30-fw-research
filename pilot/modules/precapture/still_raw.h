#pragma once
#include "precapture.h"
#include "still_capacity.h"

/* Native provider owns retention, release, ordinary post-S2 burst and storage.
 * Never pass addresses as IDs. Use positive, increasing exposure IDs per press
 * and monotonically increasing capture times on the shutter clock (us). */
typedef struct { uint64_t id,us; } FxRawExposure;
typedef struct {
    uint64_t ticket,trigger_us;
    FxStillPlan plan;
    unsigned count;
    FxRawExposure frames[32];
} FxRawBatch;
enum { FX_RAW_ARW=1, FX_RAW_JPEG=2 };
/* One durable output per receipt. group is a nonzero, unique photo identity
 * shared by the two files, not a time estimate or a directory listing index. */
typedef struct { uint64_t id,group; unsigned kind; } FxRawReceipt;

/* UI: attach while disabled, enable via menu, detach with the existing API.
 * Serialize the following calls. Poll on every transition and <=500 ms apart.
 * ARMED: reconcile retention to the returned list, plus new accepted frames up
 * to plan.frames. QUEUED: submit exactly this list ONCE to the native writer.
 * Neither return transfers ownership. Drop unsubmitted IDs on cancel/error.
 * Keep polling until finish; never resubmit an uncertain or failed batch. */
FX_PUBLIC uint64_t pilot_precapture_attach_raw_v1(void);
FX_PUBLIC FxPreResult pilot_precapture_raw_sample_v1(uint64_t session,const FxStillProfile *profile,
                            const FxStillPool *pool,unsigned flags,uint64_t now,FxRawBatch *out);
FX_PUBLIC int pilot_precapture_raw_frame_v1(uint64_t session,uint64_t ticket,uint64_t exposure,
                                           uint64_t captured,uint64_t delivered);
/* One final report for the frozen batch only (not the following burst).
 * NULL/short/duplicate/mismatched reports fail the batch without retry. */
FX_PUBLIC int pilot_precapture_raw_finish_v1(uint64_t session,uint64_t ticket,
                                            const FxRawReceipt *files,size_t n,uint64_t now);

/* Optional FX30 ordinary continuous identity checks. Never use notifications
 * as a frame source. Supply verified main exposures at retention time. The
 * batch/IO id is (uint64_t)exposure+1; sequence, cont and capture stay separate.
 * Do not mix with the generic frame/finish functions on the same ticket. */
typedef struct { uint32_t sequence,exposure,cont,capture; } FxRawIdentity;
typedef struct {
    FxRawIdentity exported;                  /* CP -> MP 80050775 */
    uint32_t entry_sequence,entry_capture;   /* imaging 1017 */
    uint32_t info_sequence,info_capture,info_cont; /* imaging 1006 */
    uint32_t media,unique,record_ok;         /* same RecordStill call, 1=verified success */
} FxRawRecord;
/* One independently verified durable file, NOT a media summary. MPR types:
 * 1=JPEG, 2=ARW (not FX_RAW_*). Only one shared media key per pair supported.
 * Provider must prove provenance/ticket for every observation, including files. */
typedef struct {
    uint32_t media,unique,type,durable; /* durable=1 only after individual success */
} FxRawFile;
FX_PUBLIC int pilot_precapture_native_frame_v1(uint64_t session,uint64_t ticket,
                          const FxRawIdentity *frame,uint64_t captured,uint64_t delivered);
/* Optional split delivery for a managed backend that can HOLD a verified
 * exposure before read completion and safely DROP/ABORT unfinished reads.
 * exposed replaces native_frame for that ID. Report ready exactly once with
 * the original identity (completion order is independent of exposure order).
 * Do not announce speculative IDs, LV, or a read that has no retained lease.
 * WAIT_READ freezes membership at S2. Keep polling even after release: the
 * first safe poll with every read complete submits once, at most 500 ms from
 * S2. No receipt is accepted before QUEUED. Abort on any failed read. */
FX_PUBLIC int pilot_precapture_native_exposed_v1(uint64_t session,uint64_t ticket,
                          const FxRawIdentity *frame,uint64_t captured,uint64_t delivered);
FX_PUBLIC int pilot_precapture_native_ready_v1(uint64_t session,uint64_t ticket,
                          const FxRawIdentity *frame,uint64_t delivered);
FX_PUBLIC int pilot_precapture_native_finish_v1(uint64_t session,uint64_t ticket,
                          const FxRawRecord *records,size_t n,const FxRawFile *files,size_t m,uint64_t now);

/* Optional managed path for a verified native backend. Use instead of
 * attach_raw_v1. The same sample/frame calls now perform ownership changes:
 * never submit the returned QUEUED list a second time. All callbacks are
 * serialized on the provider thread, outside the module lock. Borrowed batch
 * and frame metadata expire at return. No raw buffer pointers cross the ABI.
 *
 * WAIT_ORIGIN: frozen, no submission yet. The verified S2 input and AP
 * contacts agree, but is_s2_on has not confirmed origin. Continue polling;
 * an early release aborts. Shares the 500 ms S2 deadline with WAIT_READ.
 * BEGIN: start retention for ticket/plan (not a shutter injection).
 * HOLD / DROP: acquire / return exactly frames[0] for this ticket.
 * SUBMIT: end retention and transfer the entire ordered list atomically.
 * ABORT: stop and return ALL remaining unsubmitted leases for this ticket.
 * IDLE: read-only positive proof that no leases or in-flight work remain.
 * Return 1 on success, 0 ONLY on definite no-effect refusal, anything else
 * for unknown/partial effects. Unknown ownership forbids further changes.
 * The backend must check live safety and generation again at each operation. */
typedef enum {
    FX_RAW_BEGIN=1, FX_RAW_HOLD, FX_RAW_DROP, FX_RAW_SUBMIT, FX_RAW_ABORT, FX_RAW_IDLE
} FxRawOp;
typedef int (*FxRawIo)(void *user,FxRawOp op,const FxRawBatch *batch);
FX_PUBLIC uint64_t pilot_precapture_attach_raw_io_v1(FxRawIo io,void *user);
/* Poll after UI cancellation (also when disabled), failed handoff or finish.
 * 1 = proven drained. 0 = keep the backend alive, do not detach or rearm.
 * After an uncertain change this polls IDLE only; no blind abort or retry. */
FX_PUBLIC int pilot_precapture_raw_drain_v1(uint64_t session);
