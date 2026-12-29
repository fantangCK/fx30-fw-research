/* Controller only. The provider owns the native RAW pool and all of its
 * handles. Keep just a bounded, ordered list of exposure identities here. */
static uint64_t attach_raw(FxRawIo io,void *user)
{
    pthread_mutex_lock(&lock);
    uint64_t id=0;
    if(!writer && !session && !enabled && !writing && !stopping && generation!=UINT64_MAX) {
        memset(&raw,0,sizeof raw);
        clock_us=level_us=press=released=0;
        saved=failed=cancelled=0;
        raw.io=io;raw.user=user;
        levels=LEVEL_RAW;
        options[1].choice_count=RAW_CHOICES;
        id=session=++generation;
    }
    pthread_mutex_unlock(&lock);
    return id;
}
uint64_t pilot_precapture_attach_raw_v1(void) { return attach_raw(NULL,NULL); }
uint64_t pilot_precapture_attach_raw_io_v1(FxRawIo io,void *user)
{
    return io?attach_raw(io,user):0;
}
#include "still_owner.inc"
static int raw_session(uint64_t id)
{
    return levels==LEVEL_RAW && id==session && !stopping && enabled && !raw.busy;
}
static int raw_pending(void)
{
    for(unsigned i=0;i<count;i++) if(raw.pending[(head+i)%SLOTS]) return 1;
    return 0;
}
FxPreResult pilot_precapture_raw_sample_v1(uint64_t id,const FxStillProfile *profile,
                        const FxStillPool *pool,unsigned flags,uint64_t now,FxRawBatch *out)
{
    FxPreResult result=FX_PRE_REJECTED;
    FxRawBatch snapshot={0};
    pthread_mutex_lock(&lock);
    if(id==session && raw.io && !raw.busy && !armed && !writing && raw.owner) {
        if(!advance_locked(now) || !raw_drain_locked()) goto done;
    }
    if(!raw_session(id)) goto done;
    FxStillPlan plan;
    uint64_t ticket=0;
    int active=armed || writing;
    /* Changes in provider pool geometry invalidate even a numerically equal
     * plan. Pool units are not the AP raw_max or the number of output files. */
    if(!out || !fx_still_plan(profile,pool,(unsigned)(window/1000),raw.limit,&plan) ||
       (active && (pool->pool_units!=raw.pool.pool_units || pool->reserve!=raw.pool.reserve ||
                   pool->units_per_frame!=raw.pool.units_per_frame))) {
        (void)advance_locked(now);
        cancel();
        goto sync;
    }
    result=sample_locked(flags,now,&ticket);
    if(!writing) raw.awaiting_origin=0; /* empty or S2-tied batch */
    if(result!=FX_PRE_REJECTED) raw.keys=flags&(FX_PRE_S1|FX_PRE_S2);
    /* Freeze once at S2, never re-window using a later completion time. A
     * nonempty batch implies an exposure strictly before now, so now != 0. */
    if(result==FX_PRE_QUEUED) raw.edge_us=now;
    if(raw.edge_us) {
        if(now-raw.edge_us>LEVEL_FRESH_US) {
            failed=1;
            cancel();
            result=FX_PRE_REJECTED;
            goto sync;
        }
        result=raw.awaiting_origin?FX_PRE_WAIT_ORIGIN:raw_pending()?FX_PRE_WAIT_READ:FX_PRE_QUEUED;
    }
    if(result==FX_PRE_ARMED || raw.edge_us) {
        if(active && raw.native && camera.abi_version && !fx_photo_media_idle(&camera,appfw_base)) {
            cancel();
            result=FX_PRE_REJECTED;
            goto sync;
        }
        if(result==FX_PRE_WAIT_READ || result==FX_PRE_WAIT_ORIGIN) goto sync;
        if(!active) {
            if(camera.abi_version && !fx_photo_quiet(&camera,appfw_base,&raw.baseline)) {
                cancel();
                result=FX_PRE_REJECTED;
                goto sync;
            }
            raw.pool=*pool;
            raw.plan=plan;
            raw.last_id=raw.last_us=0;
            raw.native=0;
        }
        snapshot.ticket=result==FX_PRE_ARMED?ticket:press;
        snapshot.plan=raw.plan;
        snapshot.count=count;
        if(result==FX_PRE_QUEUED) {
            snapshot.trigger_us=raw.edge_us;
            raw.edge_us=0;
        }
        for(unsigned i=0;i<count;i++) {
            const Photo *f=&queue[(head+i)%SLOTS];
            snapshot.frames[i]=(FxRawExposure){f->exposure,f->time};
        }
    }
sync:
    if(raw.io && !raw_sync_locked(result,&snapshot,NULL)) result=FX_PRE_REJECTED;
done:
    if(out) *out=result==FX_PRE_REJECTED?(FxRawBatch){0}:snapshot;
    pthread_mutex_unlock(&lock);
    return result;
}
static int raw_frame(uint64_t id,uint64_t ticket,uint64_t exposure,const FxRawIdentity *frame,
                     uint64_t captured,uint64_t delivered,int pending)
{
    int ok=0;
    pthread_mutex_lock(&lock);
    if(!raw_session(id) || !armed || ticket!=press || (pending && !raw.io)) goto done;
    if(!advance_locked(delivered) || !expire(delivered)) goto sync;
    if(delivered-level_us>LEVEL_FRESH_US || !photo_gate(FX_PRE_S1,0) ||
       !exposure || exposure<=raw.last_id || captured<start || captured>delivered ||
       (raw.last_id && captured<=raw.last_us)) {
        cancel();
        goto sync;
    }
    if((frame && camera.abi_version && !fx_photo_media_idle(&camera,appfw_base)) ||
       (raw.last_id && raw.native!=!!frame) || (frame && raw.last_id &&
       (frame->sequence!=raw.last_native.sequence || frame->cont<=raw.last_native.cont))) {
        cancel();
        goto sync;
    }
    if(frame) {
        /* 1017 cannot distinguish two live entries with the same capture ID. */
        for(unsigned i=0;i<count;i++) if(raw.identity[(head+i)%SLOTS].capture==frame->capture) {
            cancel();
            goto sync;
        }
        raw.native=1;
        raw.last_native=*frame;
    }
    raw.last_id=exposure;
    raw.last_us=captured;
    if(window && delivered-captured>window) goto sync;
    if(count==raw.plan.frames) pop();
    raw.pending[(head+count)%SLOTS]=pending;
    if(frame) raw.identity[(head+count)%SLOTS]=*frame;
    queue[(head+count)%SLOTS]=(Photo){.time=captured,.exposure=exposure};
    ++count;
    ok=1;
sync:
    if(raw.io && !raw_sync_locked(FX_PRE_ARMED,NULL,ok?&(FxRawExposure){exposure,captured}:NULL)) ok=0;
done:
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_raw_frame_v1(uint64_t id,uint64_t ticket,uint64_t exposure,
                                  uint64_t captured,uint64_t delivered)
{
    return raw_frame(id,ticket,exposure,NULL,captured,delivered,0);
}
int pilot_precapture_native_frame_v1(uint64_t id,uint64_t ticket,const FxRawIdentity *frame,
                                     uint64_t captured,uint64_t delivered)
{
    return raw_frame(id,ticket,frame?(uint64_t)frame->exposure+1:0,frame,captured,delivered,0);
}
int pilot_precapture_native_exposed_v1(uint64_t id,uint64_t ticket,const FxRawIdentity *frame,
                                       uint64_t captured,uint64_t delivered)
{
    return raw_frame(id,ticket,frame?(uint64_t)frame->exposure+1:0,frame,captured,delivered,1);
}
static int same_frame(FxRawIdentity x,FxRawIdentity y)
{
    return x.sequence==y.sequence && x.exposure==y.exposure && x.cont==y.cont && x.capture==y.capture;
}
int pilot_precapture_native_ready_v1(uint64_t id,uint64_t ticket,const FxRawIdentity *frame,uint64_t delivered)
{
    int ok=0;
    pthread_mutex_lock(&lock);
    if(!frame || !raw_session(id) || !raw.io || ticket!=press || (!armed && !raw.edge_us)) goto done;
    for(unsigned i=0;i<count;i++) {
        unsigned k=(head+i)%SLOTS;
        if(!raw.pending[k] || !same_frame(*frame,raw.identity[k])) continue;
        if(!advance_locked(delivered) || delivered-level_us>LEVEL_FRESH_US ||
           (raw.edge_us && delivered-raw.edge_us>LEVEL_FRESH_US)) {
            failed=1;
            cancel();
            (void)raw_drain_locked();
        } else {
            /* A read completion cannot refresh the shutter or trigger a submit. */
            raw.pending[k]=0;
            ok=1;
        }
        break;
    }
done:
    pthread_mutex_unlock(&lock);
    return ok;
}
/* Files may arrive out of order. Require a bijection between frozen IDs and
 * output groups, each containing exactly one durable ARW and one JPEG. */
static int raw_pairs(const FxRawReceipt *files,size_t n)
{
    if(!files || !count || n!=2*count) return 0;
    uint64_t groups[SLOTS]={0};
    unsigned seen[SLOTS]={0};
    for(size_t i=0;i<n;i++) {
        FxRawReceipt f=files[i];
        if(!f.group || (f.kind!=FX_RAW_ARW && f.kind!=FX_RAW_JPEG)) return 0;
        unsigned j=0;
        while(j<count && queue[(head+j)%SLOTS].exposure!=f.id) ++j;
        if(j==count || (seen[j]&f.kind) || (groups[j] && groups[j]!=f.group)) return 0;
        for(unsigned k=0;k<count;k++) if(k!=j && groups[k]==f.group) return 0;
        seen[j]|=f.kind;
        groups[j]=f.group;
    }
    return 1; /* 2*count unique (id,kind) slots filled */
}
/* Match independent native evidence, never infer a file from the other one.
 * Bounds are a single frozen ring. Do not reorder the actual camera FIFO. */
static int native_pairs(const FxRawRecord *records,size_t n,const FxRawFile *files,size_t m)
{
    if(!records || !files || !count || n!=count || m!=2*n) return 0;
    unsigned seen[SLOTS]={0};
    for(size_t i=0;i<n;i++) {
        const FxRawRecord *r=records+i;
        FxRawIdentity x=r->exported;
        if(r->record_ok!=1 || x.sequence!=r->entry_sequence || x.sequence!=r->info_sequence ||
           x.capture!=r->entry_capture || x.capture!=r->info_capture || x.cont!=r->info_cont) return 0;
        unsigned j=0;
        for(;j<count;j++) {
            FxRawIdentity held=raw.identity[(head+j)%SLOTS];
            if(same_frame(x,held)) break;
        }
        if(j==count) return 0;
        for(size_t k=0;k<i;k++)
            if(records[k].exported.exposure==x.exposure ||
               (records[k].media==r->media && records[k].unique==r->unique)) return 0;
    }
    for(size_t i=0;i<m;i++) {
        const FxRawFile *f=files+i;
        if(f->durable!=1 || (f->type!=1 && f->type!=2)) return 0;
        size_t k=0;
        while(k<n && (records[k].media!=f->media || records[k].unique!=f->unique)) ++k;
        if(k==n || (seen[k]&f->type)) return 0;
        seen[k]|=f->type;
    }
    return 1; /* 2*n distinct files for n distinct frozen exposures */
}
static int raw_finish(uint64_t id,uint64_t ticket,uint64_t now,const FxRawReceipt *generic,
                      const FxRawRecord *records,size_t n,const FxRawFile *files,size_t m)
{
    int ok=0;
    pthread_mutex_lock(&lock);
    if(raw_session(id) && writing && !raw.edge_us && ticket==press && advance_locked(now)) {
        ok=now-level_us<=LEVEL_FRESH_US && photo_gate(raw.keys,0) &&
           (raw.native?native_pairs(records,n,files,m):raw_pairs(generic,n));
        saved=ok?count:0;
        failed=!ok;
        writing=0;
        cancel();
    }
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_raw_finish_v1(uint64_t id,uint64_t ticket,const FxRawReceipt *files,size_t n,uint64_t now)
{
    return raw_finish(id,ticket,now,files,NULL,n,NULL,0);
}
int pilot_precapture_native_finish_v1(uint64_t id,uint64_t ticket,const FxRawRecord *records,size_t n,
                                      const FxRawFile *files,size_t m,uint64_t now)
{
    return raw_finish(id,ticket,now,NULL,records,n,files,m);
}
