#define _GNU_SOURCE
#include <assert.h>
#include "../precapture/pilot_precapture.c"

/* A simulated producer owns all images. No JPEG, RAW or hardware is involved. */
static FxStillProfile profile={2,1,1,0,1,5,1};
static FxStillPool pool={64,2,6,1};
static uint64_t id,now;
static FxRawBatch batch;
static FxPreResult poll_keys(unsigned keys)
{
    return pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|keys,++now,&batch);
}
static void arm_raw(unsigned setting)
{
    options[1].value=setting; change(options+1,NULL);
    assert(poll_keys(0)==FX_PRE_IDLE);
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED && batch.ticket && !batch.count);
}
static void exposure(uint64_t seq)
{
    now+=90909;
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED);
    assert(pilot_precapture_raw_frame_v1(id,batch.ticket,seq,now,now));
}
static FxPreStatus snapshot(void)
{
    FxPreStatus s; assert(pilot_precapture_status_v1(&s));return s;
}
static void settle(FxRawBatch b,int fault)
{
    FxRawReceipt receipts[64];
    for(unsigned i=0;i<b.count;i++) {
        receipts[i]=(FxRawReceipt){b.frames[i].id,i+1,FX_RAW_ARW};
        receipts[2*b.count-i-1]=(FxRawReceipt){b.frames[i].id,i+1,FX_RAW_JPEG};
    }
    unsigned n=b.count*2;
    if(fault==1) --n;
    if(fault==2) receipts[0]=receipts[1];
    if(fault==3) receipts[0].group=42;
    if(fault==4) receipts[0].id=999;
    if(fault==5) receipts[0].group=receipts[n-1].group=2;
    assert(!pilot_precapture_raw_finish_v1(id,b.ticket+1,receipts,n,now));
    assert(snapshot().writing);
    assert(pilot_precapture_raw_finish_v1(id,b.ticket,receipts,n,++now)==!fault);
    FxPreStatus s=snapshot();
    assert(!s.writing && !s.count && !s.bytes && s.saved==(fault?0:b.count) && !!s.failed==!!fault);
    assert(!pilot_precapture_raw_finish_v1(id,b.ticket,receipts,n,now));
}
int main(void)
{
    id=pilot_precapture_attach_raw_v1();assert(id && !pilot_precapture_attach_raw_v1());
    assert(!pilot_precapture_bind_v1(NULL));
    options[0].value=1;change(options,NULL);assert(enabled);
    assert(poll_keys(FX_PRE_S1)==FX_PRE_WAIT_RELEASE);
    arm_raw(0);assert(batch.plan.frames==11);
    uint64_t stale=batch.ticket;
    exposure(1);assert(poll_keys(0)==FX_PRE_IDLE && !snapshot().count);
    arm_raw(0);assert(stale!=batch.ticket);
    assert(!pilot_precapture_raw_frame_v1(id,stale,1,now,now));
    assert(!pilot_precapture_parts_v1(id,batch.ticket,&(FxPrePart){"a",1},1,now,now));
    assert(!pilot_precapture_sample_v1(id,FX_PRE_REQUIRED,now,&stale));
    for(unsigned i=1;i<=16;i++) exposure(i);
    assert(snapshot().count==11 && !snapshot().bytes);
    assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==11);
    FxRawBatch frozen=batch;
    for(unsigned i=0;i<11;i++) assert(batch.frames[i].id==6+i && batch.frames[i].us<batch.trigger_us);
    assert(!pilot_precapture_raw_frame_v1(id,batch.ticket,17,now,now));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_WAIT_RELEASE && !batch.count);
    assert(!pilot_precapture_detach_v1(id));
    settle(frozen,0);
    assert(poll_keys(FX_PRE_S1)==FX_PRE_WAIT_RELEASE);
    for(int fault=0;fault<=5;fault++) {
        arm_raw(9);assert(batch.plan.frames==5);
        for(int i=1;i<=40;i++) exposure(i);
        assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==5 && batch.frames[0].id==36);
        settle(batch,fault);
    }
    arm_raw(10);assert(batch.plan.frames==10);
    for(int i=1;i<=16;i++) exposure(i);
    assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==10 && batch.frames[0].id==7);
    frozen=batch;
    assert(poll_keys(0)==FX_PRE_WAIT_RELEASE && !batch.count);
    settle(frozen,0); /* ordinary release during native output must not erase the batch */
    arm_raw(3);assert(batch.plan.requested==55 && batch.plan.frames==29);
    for(int i=1;i<=45;i++) exposure(i);
    assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==29 && batch.frames[0].id==17);
    settle(batch,0);
    arm_raw(7); /* 0.5 s: a time cutoff in addition to the six-frame budget */
    exposure(1);exposure(2);now+=410000;
    assert(poll_keys(FX_PRE_S1)==FX_PRE_ARMED && batch.count==1 && batch.frames[0].id==2);
    assert(pilot_precapture_raw_frame_v1(id,batch.ticket,3,now+1,now+1));
    assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==1 && batch.frames[0].id==2);
    pilot_precapture_cancel_v1();assert(snapshot().cancelled && !snapshot().writing);
    arm_raw(0);exposure(1);profile.speed=1;
    assert(poll_keys(FX_PRE_S1)==FX_PRE_REJECTED && !snapshot().count);profile.speed=0;
    arm_raw(0);exposure(1);profile.electronic=0;
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !snapshot().count);profile.electronic=1;
    pool.verified=0;assert(poll_keys(0)==FX_PRE_REJECTED);pool.verified=1;
    pool.pool_units=24;arm_raw(0);assert(batch.plan.frames==9);exposure(1);
    pool.pool_units=26;assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !snapshot().writing);
    pool.pool_units=24;options[1].value=10;change(options+1,NULL);
    assert(poll_keys(0)==FX_PRE_REJECTED); /* cannot promise ten */
    arm_raw(0);exposure(1);now+=500000;
    assert(poll_keys(FX_PRE_S2)==FX_PRE_REJECTED && !snapshot().count);
    arm_raw(0);exposure(1);assert(!pilot_precapture_raw_frame_v1(id,batch.ticket,1,now+1,now+1));
    assert(!snapshot().armed);
    arm_raw(0);exposure(1);assert(poll_keys(FX_PRE_S2)==FX_PRE_QUEUED);
    const FxRawReceipt pair[]={{1,2,FX_RAW_ARW},{1,2,FX_RAW_JPEG}};
    now+=500001;
    assert(!pilot_precapture_raw_finish_v1(id,batch.ticket,pair,2,now) && snapshot().failed && !snapshot().saved);
    assert(pilot_precapture_detach_v1(id) && !snapshot().provider && options[1].choice_count==4);
    assert(!pilot_precapture_raw_frame_v1(id,batch.ticket,2,now,now));
    puts("OK: Hi+ RAW+JPEG 11 fps FIFO, native exposure handoff and paired receipts");
}
