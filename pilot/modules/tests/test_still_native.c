#define _GNU_SOURCE
#include <assert.h>
#include "../precapture/pilot_precapture.c"

/* Metadata fixtures only. Never produce a file or acknowledge a camera event. */
static uint64_t id,now;
static FxRawBatch batch;
static FxPreResult keys(unsigned flags)
{
    const FxStillProfile profile={2,1,1,0,1,5,1};
    const FxStillPool pool={24,2,4,1};
    return pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|flags,++now,&batch);
}
static void begin(void)
{
    assert(keys(0)==FX_PRE_IDLE && keys(FX_PRE_S1)==FX_PRE_ARMED);
}
static FxRawIdentity identity(unsigned i)
{
    return (FxRawIdentity){17,i,i,900+i};
}
static int frame(FxRawIdentity x)
{
    now+=90000;
    return pilot_precapture_native_frame_v1(id,batch.ticket,&x,now,now);
}
static void complete(unsigned fault)
{
    begin();
    assert(frame(identity(0)) && frame(identity(1)));
    assert(keys(FX_PRE_S2)==FX_PRE_QUEUED && batch.count==2);
    assert(batch.frames[0].id==1 && batch.frames[1].id==2);
    FxRawRecord records[2]={ {identity(1),17,901,17,901,1,4,9,1},
                             {identity(0),17,900,17,900,0,4,8,1} };
    FxRawFile files[4]={{4,8,2,1},{4,9,1,1},{4,9,2,1},{4,8,1,1}};
    FxRawRecord *r=records+1;
    switch(fault) {
    case 1:r->exported.sequence++;break;
    case 2:r->exported.exposure++;break;
    case 3:r->exported.cont++;break;
    case 4:r->exported.capture++;break;
    case 5:r->entry_sequence++;break;
    case 6:r->entry_capture++;break;
    case 7:r->info_sequence++;break;
    case 8:r->info_capture++;break;
    case 9:r->info_cont++;break;
    case 10:r->media++;break;
    case 11:r->unique++;break;
    case 12:files[0].type=1;break;
    case 13:files[0].type=0;break;
    case 14:records[0]=records[1];break;
    case 15:files[0].media++;break;
    case 16:files[0].unique++;break;
    case 17:files[0].unique=files[3].unique=r->unique=9;break;
    case 21:r->record_ok=0;break;
    case 22:files[3].durable=0;break;
    case 23:files[0].durable=2;break;
    case 24:records[0].exported=r->exported;records[0].info_cont=0;
        records[0].entry_capture=records[0].info_capture=900;break;
    case 18: /* Generic completion must not bypass the native join. */
        assert(!pilot_precapture_raw_finish_v1(id,batch.ticket,
            (FxRawReceipt[]){{1,1,1},{1,1,2},{2,2,1},{2,2,2}},4,++now));
        assert(!writing && failed && !saved);return;
    }
    assert(!pilot_precapture_native_finish_v1(id,batch.ticket-1,records,2,files,4,now) && writing);
    assert(pilot_precapture_native_finish_v1(id,batch.ticket,records,fault==19?1:2,
        files,fault==20?3:4,++now)==!fault);
    assert(!writing && saved==(fault?0:2) && !!failed==!!fault);
}
int main(void)
{
    id=pilot_precapture_attach_raw_v1();assert(id);
    options[0].value=1;change(options,NULL);
    options[1].value=9;change(options+1,NULL);
    for(unsigned i=0;i<=24;i++) complete(i);
    for(unsigned i=0;i<5;i++) {
        begin();assert(frame(identity(0)));
        FxRawIdentity next=identity(1);
        if(i==0) next.sequence++;
        if(i==1) next.exposure=0;
        if(i==2) next.cont=0;
        if(i==3) next.capture=900;
        if(i==4) assert(!pilot_precapture_raw_frame_v1(id,batch.ticket,2,now,now));
        else assert(!frame(next));
        assert(!armed && !count);
    }
    begin();uint64_t old=batch.ticket;
    for(unsigned i=0;i<40;i++) { assert(keys(FX_PRE_S1)==FX_PRE_ARMED);assert(frame(identity(i))); }
    assert(keys(FX_PRE_S1)==FX_PRE_ARMED && batch.count==5 && batch.frames[0].id==36);
    assert(keys(0)==FX_PRE_IDLE && !count);
    begin();assert(!pilot_precapture_native_frame_v1(id,old,NULL,now,now) && armed);
    assert(frame(identity(0))); /* same CP numbers, new press */
    assert(keys(0)==FX_PRE_IDLE && pilot_precapture_detach_v1(id));
    puts("OK: native zero-based RAW IDs, entry/export/info and durable media pairs (fixtures)");
}
