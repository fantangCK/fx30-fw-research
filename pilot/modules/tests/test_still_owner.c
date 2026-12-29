#define _GNU_SOURCE
#include <assert.h>
#include "../precapture/pilot_precapture.c"

/* Model a small camera-owned pool. Producer slots can be reused as soon as
 * their reference count drops to zero; only the native consumer can finish
 * frames it accepted. Distinct bytes catch a stale ID or early slot reuse. */
static struct { uint64_t id; unsigned char data[64]; int native; } slots[5];
static FxStillProfile profile={2,1,1,0,1,5,1};
static FxStillPool pool={16,2,6,1};
static uint64_t id,now,owner;
static FxRawBatch batch;
static unsigned calls[FX_RAW_IDLE+1];
static FxRawOp fault,interrupt;
static int ambiguous,drained=1;
static int lookup(uint64_t seq)
{
    for(int i=0;i<5;i++) if(slots[i].id==seq) return i;
    return -1;
}
static int io(void *user,FxRawOp op,const FxRawBatch *b)
{
    assert(user==slots && b->ticket && op<=FX_RAW_IDLE);
    ++calls[op];
    FxPreStatus status;assert(pilot_precapture_status_v1(&status)); /* outside the lock */
    assert(!pilot_precapture_detach_v1(id) && !pilot_precapture_raw_drain_v1(id));
    FxRawBatch nested;
    assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED,now,&nested)==FX_PRE_REJECTED);
    if(op==FX_RAW_BEGIN) {assert(!owner && b->plan.frames==(options[1].value==4?2u:5u) && !b->count);}
    else assert(owner==b->ticket);
    if(op==interrupt) pilot_precapture_cancel_v1();
    if(op==fault) return ambiguous?-1:0;
    switch(op) {
    case FX_RAW_BEGIN: owner=b->ticket;break;
    case FX_RAW_HOLD: {
        int i=lookup(0);assert(i>=0 && b->count==1 && lookup(b->frames[0].id)<0);
        slots[i].id=b->frames[0].id;memset(slots[i].data,(int)slots[i].id,sizeof slots[i].data);break;
    }
    case FX_RAW_DROP: {
        int i=lookup(b->frames[0].id);assert(i>=0 && b->count==1 && !slots[i].native);
        slots[i].id=0;break;
    }
    case FX_RAW_SUBMIT:
        assert(b->count && b->trigger_us);
        for(unsigned i=0;i<b->count;i++) {
            int k=lookup(b->frames[i].id);assert(k>=0 && !slots[k].native);
            assert(b->frames[i].us<b->trigger_us);
            if(i) assert(b->frames[i-1].id<b->frames[i].id);
            slots[k].native=1;
        }
        drained=0;break;
    case FX_RAW_ABORT:
        for(int i=0;i<5;i++) { assert(!slots[i].native);slots[i].id=0; }
        break;
    case FX_RAW_IDLE:
        if(!drained) return 0;
        for(int i=0;i<5;i++) assert(!slots[i].id);
        owner=0;break;
    }
    return 1;
}
static FxPreResult poll_keys(unsigned keys)
{
    return pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|keys,++now,&batch);
}
static void arm_raw(void)
{
    assert(poll_keys(0)==FX_PRE_IDLE);
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED && owner==batch.ticket);
}
static int offer(unsigned seq)
{
    now+=90000;
    return pilot_precapture_raw_frame_v1(id,batch.ticket,seq,now,now);
}
static void finish_output(FxRawBatch b)
{
    FxRawReceipt files[10];
    for(unsigned i=0;i<b.count;i++) {
        uint64_t seq=b.frames[i].id;
        int k=lookup(seq);assert(k>=0 && slots[k].native);
        for(size_t j=0;j<sizeof slots[k].data;j++) assert(slots[k].data[j]==seq);
        files[i]=(FxRawReceipt){seq,seq+100,FX_RAW_ARW};
        files[2*b.count-i-1]=(FxRawReceipt){seq,seq+100,FX_RAW_JPEG};
        slots[k].id=slots[k].native=0;
    }
    assert(pilot_precapture_raw_finish_v1(id,b.ticket,files,2*b.count,++now));
    assert(!pilot_precapture_raw_drain_v1(id) && !pilot_precapture_detach_v1(id));
    assert(poll_keys(FX_PRE_S1)==FX_PRE_REJECTED);
    drained=1;assert(pilot_precapture_raw_drain_v1(id) && !owner);
}
int main(void)
{
    assert(!pilot_precapture_attach_raw_io_v1(NULL,slots));
    id=pilot_precapture_attach_raw_io_v1(io,slots);assert(id);
    options[0].value=1;change(options,NULL);
    options[1].value=9;change(options+1,NULL);
    arm_raw();assert(offer(1) && offer(2));
    assert(poll_keys(0)==FX_PRE_IDLE && calls[FX_RAW_ABORT]==1 && !owner);
    assert(!calls[FX_RAW_SUBMIT]);
    arm_raw();
    for(unsigned i=1;i<=40;i++) { assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED);assert(offer(i)); }
    assert(calls[FX_RAW_DROP]==35 && calls[FX_RAW_BEGIN]==2);
    assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==5 && batch.frames[0].id==36);
    FxRawBatch b=batch;
    assert(poll_keys(FX_PRE_S2)==FX_PRE_WAIT_RELEASE && calls[FX_RAW_SUBMIT]==1);
    assert(poll_keys(0)==FX_PRE_WAIT_RELEASE && calls[FX_RAW_ABORT]==1);
    finish_output(b);
    arm_raw();assert(offer(1) && offer(2));
    assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S2,now,&batch)==FX_PRE_QUEUED);
    assert(batch.count==1 && !slots[1].id && calls[FX_RAW_DROP]==36);finish_output(batch);
    arm_raw();assert(offer(1));pilot_precapture_cancel_v1();
    assert(!pilot_precapture_detach_v1(id));assert(pilot_precapture_raw_drain_v1(id) && !owner);
    arm_raw();assert(offer(1));now+=500001;assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !owner);
    arm_raw();assert(offer(1));profile.speed=1;assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !owner);profile.speed=0;
    fault=FX_RAW_BEGIN;assert(poll_keys(0)==FX_PRE_IDLE);
    assert(poll_keys(FX_PRE_S1)==FX_PRE_REJECTED && !owner && !batch.ticket);
    fault=FX_RAW_HOLD;arm_raw();assert(!offer(1) && !owner);fault=0;
    interrupt=FX_RAW_HOLD;arm_raw();assert(!offer(1) && !owner);interrupt=0;
    /* Expiry frees frames without waiting for the next incoming exposure. */
    options[1].value=4;change(options+1,NULL);
    arm_raw();assert(offer(1));now+=100000;
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED && !batch.count && lookup(1)<0);
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !owner);
    options[1].value=9;change(options+1,NULL);
    arm_raw();for(int i=1;i<=5;i++) assert(offer(i));
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED);
    fault=FX_RAW_DROP;assert(!offer(6) && !owner && lookup(6)<0);fault=0;
    arm_raw();assert(offer(1));options[0].value=0;change(options,NULL);
    assert(!enabled && !strcmp(options[2].action_text,"RAW drain pending"));
    assert(poll_keys(0)==FX_PRE_REJECTED && !owner);
    options[0].value=1;change(options,NULL);
    arm_raw();assert(offer(1));drained=0;
    assert(poll_keys(0)==FX_PRE_REJECTED && owner);
    drained=1;assert(pilot_precapture_raw_drain_v1(id));
    assert(poll_keys(FX_PRE_S1)==FX_PRE_WAIT_RELEASE); /* need a fresh released sample */
    fault=FX_RAW_SUBMIT;arm_raw();assert(offer(1));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !owner && !batch.count);
    unsigned aborts=calls[FX_RAW_ABORT];
    ambiguous=1;arm_raw();assert(offer(1));drained=0;
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && owner && !batch.count);
    assert(!pilot_precapture_raw_drain_v1(id) && !pilot_precapture_detach_v1(id));
    assert(calls[FX_RAW_ABORT]==aborts && calls[FX_RAW_SUBMIT]==4);
    /* Only independent idle proof recovers ambiguous ownership. */
    fault=ambiguous=0;drained=1;memset(slots,0,sizeof slots);
    assert(pilot_precapture_raw_drain_v1(id) && !owner);
    /* An abort that timed out cannot be blindly repeated. */
    arm_raw();assert(offer(1));fault=FX_RAW_ABORT;ambiguous=1;drained=0;
    assert(poll_keys(0)==FX_PRE_REJECTED && owner);
    assert(!pilot_precapture_raw_drain_v1(id) && !pilot_precapture_raw_drain_v1(id));
    ++aborts;assert(calls[FX_RAW_ABORT]==aborts);
    fault=ambiguous=0;drained=1;memset(slots,0,sizeof slots);
    assert(pilot_precapture_raw_drain_v1(id));
    interrupt=FX_RAW_SUBMIT;arm_raw();assert(offer(1));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && slots[0].native && calls[FX_RAW_ABORT]==aborts);
    assert(!pilot_precapture_raw_drain_v1(id));memset(slots,0,sizeof slots);drained=1;
    assert(pilot_precapture_raw_drain_v1(id));
    interrupt=0;
    /* Only exposures with a retained lease may wait across the S2 edge. */
    const FxRawIdentity first={9,0,0,70},wrong={9,0,0,99};
    unsigned submits=calls[FX_RAW_SUBMIT];
    arm_raw();uint64_t stale=batch.ticket;
    assert(pilot_precapture_native_exposed_v1(id,stale,&first,now,now));
    assert(poll_keys(0)==FX_PRE_IDLE && !owner);
    arm_raw();uint64_t current=batch.ticket;
    assert(pilot_precapture_native_exposed_v1(id,current,&first,now,now));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_WAIT_READ && !batch.count);
    assert(!pilot_precapture_native_ready_v1(id,stale,&first,++now));
    assert(!pilot_precapture_native_ready_v1(id,current,&wrong,++now));
    assert(!pilot_precapture_native_finish_v1(id,current,NULL,0,NULL,0,++now) && writing);
    now+=300000;assert(poll_keys(0)==FX_PRE_WAIT_READ);
    now+=200000;assert(poll_keys(0)==FX_PRE_REJECTED && !owner && !writing);
    assert(!pilot_precapture_native_ready_v1(id,current,&first,++now));
    assert(calls[FX_RAW_SUBMIT]==submits);
    arm_raw();current=batch.ticket;
    assert(pilot_precapture_native_exposed_v1(id,current,&first,now,now));
    assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S2,now,&batch)==FX_PRE_REJECTED);
    assert(!owner && !count); /* tie is not a pre-trigger exposure */
    arm_raw();current=batch.ticket;
    for(unsigned i=0;i<7;i++) {
        assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED);
        now+=90000;
        FxRawIdentity x={9,i,i,70+i};
        if(i==0 || i>=4) assert(pilot_precapture_native_exposed_v1(id,current,&x,now,now));
        else assert(pilot_precapture_native_frame_v1(id,current,&x,now,now));
        if(i==4) assert(pilot_precapture_native_ready_v1(id,current,&x,now));
    }
    assert(lookup(1)<0 && lookup(2)<0 && !pilot_precapture_native_ready_v1(id,current,&first,++now));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_WAIT_READ && !batch.ticket && writing);
    uint64_t edge=now;
    FxRawIdentity a={9,5,5,75},b6={9,6,6,76},extra={9,7,7,77};
    assert(!pilot_precapture_native_exposed_v1(id,current,&extra,edge-1,++now));
    assert(pilot_precapture_native_ready_v1(id,current,&b6,++now));
    assert(!pilot_precapture_native_ready_v1(id,current,&b6,++now));
    assert(poll_keys(0)==FX_PRE_WAIT_READ && calls[FX_RAW_SUBMIT]==submits);
    assert(pilot_precapture_native_ready_v1(id,current,&a,++now));
    assert(poll_keys(0)==FX_PRE_QUEUED && batch.count==5 && batch.trigger_us==edge);
    assert(calls[FX_RAW_SUBMIT]==submits+1 && !pilot_precapture_native_ready_v1(id,current,&a,++now));
    FxRawRecord records[5];FxRawFile files[10];
    for(unsigned i=2;i<7;i++) {
        unsigned k=i-2;
        assert(batch.frames[k].id==i+1 && slots[lookup(i+1)].native);
        records[k]=(FxRawRecord){{9,i,i,70+i},9,70+i,9,70+i,i,4,i,1};
        files[k]=(FxRawFile){4,i,2,1};files[9-k]=(FxRawFile){4,i,1,1};
    }
    assert(pilot_precapture_native_finish_v1(id,batch.ticket,records,5,files,10,++now));
    assert(!pilot_precapture_raw_drain_v1(id));
    memset(slots,0,sizeof slots);drained=1;
    assert(pilot_precapture_raw_drain_v1(id) && pilot_precapture_detach_v1(id));
    puts("OK: RAW ownership, bounded slot reuse, native commit, cancellation and verified drain");
}
