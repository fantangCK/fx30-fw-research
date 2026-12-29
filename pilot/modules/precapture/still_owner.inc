#include "still_cp.h"
#include <time.h>
/* CP reads and provider calls run unlocked. Cancellation can clear the ring,
 * not the owner ticket. Never block ABORT on AP activity or a slow read. */
static uint64_t raw_monotonic_us(void)
{
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (uint64_t)t.tv_sec*1000000u+t.tv_nsec/1000u;
}
static int raw_quiet_locked(void)
{
    if(!camera.abi_version) return 1;
    FxPhotoLedger end;
    return rec_agrees(0) && fx_photo_quiet(&camera,appfw_base,&end) &&
           end.capacity==raw.baseline.capacity && end.alloc>=raw.baseline.alloc &&
           end.cp>=raw.baseline.cp && end.mp>=raw.baseline.mp;
}
static int raw_call_locked(FxRawOp op,const FxRawExposure *frame,const FxRawBatch *submit)
{
    FxRawBatch b={.ticket=raw.owner,.plan=raw.plan};
    if(submit) b=*submit;
    if(frame) { b.count=1;b.frames[0]=*frame; }
    raw.busy=1;
    pthread_mutex_unlock(&lock);
    int allowed=1;
    if(camera.abi_version && (op==FX_RAW_BEGIN || op==FX_RAW_IDLE)) {
        uint64_t begin=raw_monotonic_us();
        allowed=begin && fx_cp_boundary(&camera,appfw_base,op==FX_RAW_BEGIN?FX_PRE_S1:0);
        /* CP checks can span UI cancellation or the start of an unrelated
         * capture. Recheck the AP ledger before delegating, never gate ABORT. */
        pthread_mutex_lock(&lock);
        if(allowed && op==FX_RAW_BEGIN) {
            FxPhotoLedger v;
            allowed=armed && enabled && !stopping && photo_gate(FX_PRE_S1,0) &&
                    fx_photo_quiet(&camera,appfw_base,&v) && v.capacity==raw.baseline.capacity &&
                    v.alloc==raw.baseline.alloc && v.cp==raw.baseline.cp && v.mp==raw.baseline.mp;
        } else if(allowed) allowed=raw_quiet_locked();
        uint64_t end=raw_monotonic_us();
        allowed=allowed && end>=begin && end-begin<=LEVEL_FRESH_US;
        pthread_mutex_unlock(&lock);
    }
    int rc=allowed?raw.io(raw.user,op,&b):0;
    pthread_mutex_lock(&lock);
    raw.busy=0;
    return rc;
}
static int raw_drain_locked(void)
{
    if(armed || writing || raw.busy) return 0;
    raw.retired=0;
    if(!raw.owner) return 1;
    if(!raw.draining) {
        raw.draining=1;
        if(raw_call_locked(FX_RAW_ABORT,NULL,NULL)!=1) failed=1;
    }
    if(!raw_quiet_locked() || raw_call_locked(FX_RAW_IDLE,NULL,NULL)!=1) {
        released=0; /* do not rearm from an idle sample taken during drain */
        return 0;
    }
    raw.owner=0;
    raw.draining=0;
    return 1;
}
int pilot_precapture_raw_drain_v1(uint64_t id)
{
    pthread_mutex_lock(&lock);
    int ok=raw.io && id==session && !stopping && raw_drain_locked();
    pthread_mutex_unlock(&lock);
    return ok;
}
/* A refused mutation has no effect; if the ticket was open we still owe
 * exactly one abort. Unknown/partial execution quarantines the entire ticket. */
static int raw_step_locked(FxRawOp op,const FxRawExposure *frame,const FxRawBatch *batch)
{
    int rc=raw_call_locked(op,frame,batch);
    if(rc!=1) {
        if(rc!=0) raw.draining=1;
        else if(op==FX_RAW_BEGIN) raw.owner=0;
        failed=1;
        cancel();
    } else if(op==FX_RAW_SUBMIT) raw.draining=1;
    return rc==1 && (armed || writing);
}
static int raw_sync_locked(FxPreResult result,const FxRawBatch *batch,const FxRawExposure *frame)
{
    if(!armed && !writing) return raw_drain_locked();
    if(!raw.owner) {
        raw.owner=press;
        if(!raw_step_locked(FX_RAW_BEGIN,NULL,NULL)) goto stop;
    }
    /* Evictions, including the S2-tied tail, precede a hold or submission.
     * This never temporarily consumes an additional reserved pool unit. */
    for(unsigned i=0;i<raw.retired;i++)
        if(!raw_step_locked(FX_RAW_DROP,&raw.drops[i],NULL)) goto stop;
    raw.retired=0;
    if(frame && !raw_step_locked(FX_RAW_HOLD,frame,NULL)) goto stop;
    if(result==FX_PRE_QUEUED && !raw_step_locked(FX_RAW_SUBMIT,NULL,batch)) goto stop;
    return 1;
stop:
    (void)raw_drain_locked();
    return 0;
}
