#define _GNU_SOURCE
#include <assert.h>
#include "../precapture/pilot_precapture.c"
static int mode,calls;
static int save(const void *data,size_t bytes,uint64_t stamp)
{
    assert(bytes==1 && *(const unsigned char *)data==(unsigned char)stamp);
    ++calls;
    assert(!pilot_precapture_trigger_v1(stamp));
    if(mode==2) pilot_precapture_cancel_v1();
    return mode!=1;
}
static void enable(void) { options[0].value=1; change(options,NULL); }
static void push(uint64_t t) { unsigned char x=t; assert(pilot_precapture_push_v1(&x,1,t)); }
static pthread_mutex_t gate=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv=PTHREAD_COND_INITIALIZER;
static int entered,proceed;
static pthread_t caller;
static int slow_save(const void *data,size_t bytes,uint64_t t)
{
    assert(!pthread_equal(caller,pthread_self()));
    pthread_mutex_lock(&gate);
    ++entered;
    pthread_cond_signal(&cv);
    while(!proceed) pthread_cond_wait(&cv,&gate);
    pthread_mutex_unlock(&gate);
    return save(data,bytes,t);
}
static FxPreStatus status(void)
{
    FxPreStatus st;
    assert(pilot_precapture_status_v1(&st));
    return st;
}
static void async_test(void)
{
    caller=pthread_self();
    assert(!pilot_precapture_attach_v1() && !status().sink);
    assert(pilot_precapture_bind_v1(slow_save));
    assert(status().sink && !status().provider);
    uint64_t id=pilot_precapture_attach_v1();
    assert(id && status().provider && !pilot_precapture_attach_v1());
    enable();
    assert(!pilot_precapture_half_v1(0));
    assert(pilot_precapture_event_v1(id,FX_PRE_HALF,0));
    assert(!pilot_precapture_event_v1(id,FX_PRE_FULL,1) && !status().armed);
    unsigned char x=2;
    assert(pilot_precapture_event_v1(id,FX_PRE_HALF,2));
    assert(pilot_precapture_frame_v1(id,&x,1,2));
    assert(pilot_precapture_event_v1(id,FX_PRE_RELEASE,3));
    assert(!status().bytes && !pilot_precapture_event_v1(id,FX_PRE_FULL,4));
    for(mode=0;mode<4;mode++) {
        entered=proceed=calls=0;
        assert(pilot_precapture_event_v1(id,FX_PRE_HALF,2));
        for(unsigned char i=3;i<=4;i++)
            assert(pilot_precapture_frame_v1(id,&i,1,i));
        assert(!pilot_precapture_push_v1(NULL,0,5));
        assert(pilot_precapture_event_v1(id,FX_PRE_FULL,5));
        pthread_mutex_lock(&gate);
        while(!entered) pthread_cond_wait(&cv,&gate);
        pthread_mutex_unlock(&gate);
        assert(status().writing && status().count==2);
        assert(!pilot_precapture_event_v1(id,FX_PRE_FULL,6));
        assert(!pilot_precapture_event_v1(id,FX_PRE_HALF,6));
        assert(!pilot_precapture_detach_v1(id) && !pilot_precapture_bind_v1(NULL));
        assert(pilot_precapture_event_v1(id,FX_PRE_RELEASE,7));
        if(mode==3) assert(pilot_precapture_event_v1(id,FX_PRE_ABORT,8));
        pthread_mutex_lock(&gate);
        proceed=1;
        pthread_cond_signal(&cv);
        pthread_mutex_unlock(&gate);
        while(status().writing) usleep(1000);
        FxPreStatus st=status();
        assert(!st.count && !st.bytes && !st.armed);
        assert(st.saved==(mode==0?2u:mode==1?0u:1u));
        assert(st.failed==(mode==1) && st.cancelled==(mode>=2));
        assert(calls==(mode?1:2));
    }
    assert(pilot_precapture_detach_v1(id) && !status().sink);
    assert(pilot_precapture_bind_v1(save));
    uint64_t next=pilot_precapture_attach_v1();
    assert(next && next!=id); enable();
    assert(pilot_precapture_event_v1(next,FX_PRE_HALF,10));
    assert(!pilot_precapture_event_v1(id,FX_PRE_RELEASE,11));
    assert(!pilot_precapture_frame_v1(id,NULL,0,11) && status().armed);
    assert(pilot_precapture_event_v1(next,FX_PRE_TICK,30000010)==0 && !status().armed);
    assert(pilot_precapture_detach_v1(next));
}
static void levels_test(void)
{
    char dir[]="/tmp/fx30-levels-XXXXXX";
    assert(mkdtemp(dir));
    int fd=open(dir,O_DIRECTORY|O_RDONLY);
    assert(fd>=0 && pilot_precapture_bind_dir_v1(fd));
    uint64_t id=pilot_precapture_attach_levels_v1(), ticket=0;
    assert(id); enable();
    unsigned idle=FX_PRE_REQUIRED, half=idle|FX_PRE_S1, full=idle|FX_PRE_S2;
    assert(!pilot_precapture_event_v1(id,FX_PRE_HALF,0));
    assert(pilot_precapture_sample_v1(id,half,1,&ticket)==FX_PRE_WAIT_RELEASE && !ticket);
    assert(pilot_precapture_sample_v1(id,idle,2,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,3,&ticket)==FX_PRE_ARMED && ticket);
    uint64_t old=ticket;
    assert(pilot_precapture_sample_v1(id,half,5,&ticket)==FX_PRE_ARMED && ticket==old);
    FxPrePart parts[]={{"abc",3},{"def",3}};
    assert(!pilot_precapture_frame_v1(id,"x",1,5));
    assert(pilot_precapture_parts_v1(id,ticket,parts,2,4,6));
    assert(!pilot_precapture_sample_v1(id,half & ~FX_PRE_STORAGE_OK,7,&ticket));
    assert(!ticket && !status().bytes && !status().armed);
    assert(pilot_precapture_sample_v1(id,half,8,&ticket)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_sample_v1(id,idle,9,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,10,&ticket)==FX_PRE_ARMED && ticket!=old);
    assert(!pilot_precapture_parts_v1(id,old,NULL,0,11,12) && status().armed);
    assert(pilot_precapture_parts_v1(id,ticket,parts,2,11,13));
    assert(!pilot_precapture_parts_v1(id,ticket,parts,2,11,14));
    /* A frame sharing the S2 timestamp is not provably pre-trigger. Keep
     * the earlier frame, not the ambiguous one. */
    assert(pilot_precapture_parts_v1(id,ticket,parts,2,15,15));
    assert(pilot_precapture_sample_v1(id,full,15,&ticket)==FX_PRE_QUEUED && !ticket);
    while(status().writing) usleep(1000);
    assert(status().saved==1 && !status().failed);
    assert(pilot_precapture_sample_v1(id,full|FX_PRE_S1,16,&ticket)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_sample_v1(id,half,17,&ticket)==FX_PRE_WAIT_RELEASE);
    const char *name="pre-00000000000000000011.bin";
    int f=openat(fd,name,O_RDONLY);
    char buf[7];
    assert(f>=0 && read(f,buf,sizeof buf)==6 && !memcmp(buf,"abcdef",6));
    assert(!close(f) && !unlinkat(fd,name,0));
    assert(pilot_precapture_sample_v1(id,idle,18,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,19,&ticket)==FX_PRE_ARMED);
    parts[1].bytes=SIZE_MAX;
    assert(!pilot_precapture_parts_v1(id,ticket,parts,2,20,20));
    assert(status().failed && !status().armed && !status().bytes);
    assert(pilot_precapture_sample_v1(id,idle,21,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,22,&ticket)==FX_PRE_ARMED);
    assert(!pilot_precapture_sample_v1(id,half,21,&ticket) && !status().armed);
    assert(pilot_precapture_sample_v1(id,idle,23,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,24,&ticket)==FX_PRE_ARMED);
    assert(!pilot_precapture_sample_v1(id,half,30000024,&ticket));
    assert(pilot_precapture_sample_v1(id,half,30000025,&ticket)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_sample_v1(id,idle,30000026,&ticket)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,30000027,&ticket)==FX_PRE_ARMED);
    parts[1].bytes=3;
    assert(pilot_precapture_parts_v1(id,ticket,parts,2,30000028,30000028));
    assert(pilot_precapture_sample_v1(id,full,30000028,&ticket)==FX_PRE_REJECTED);
    assert(!status().writing && !status().armed && !status().count && !status().bytes);
    assert(pilot_precapture_detach_v1(id) && !close(fd) && !rmdir(dir));
}
static void levels_interlock_test(void)
{
    caller=pthread_self();
    mode=entered=proceed=calls=0;
    assert(pilot_precapture_bind_v1(slow_save));
    uint64_t id=pilot_precapture_attach_levels_v1(), t=0;
    assert(id); enable();
    unsigned idle=FX_PRE_REQUIRED, half=idle|FX_PRE_S1, full=half|FX_PRE_S2;
    unsigned char a=3,b=4;
    FxPrePart part={&a,1};
    assert(pilot_precapture_sample_v1(id,idle,1,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,2,&t)==FX_PRE_ARMED);
    assert(!pilot_precapture_parts_v1(id,t,&part,1,1,2)); /* pre-press */
    assert(pilot_precapture_parts_v1(id,t,&part,1,3,3));
    part.data=&b;
    assert(pilot_precapture_parts_v1(id,t,&part,1,4,4));
    a=b=0; /* borrowed input may be reused immediately */
    assert(pilot_precapture_sample_v1(id,full,5,&t)==FX_PRE_QUEUED);
    pthread_mutex_lock(&gate);
    while(!entered) pthread_cond_wait(&cv,&gate);
    pthread_mutex_unlock(&gate);
    assert(pilot_precapture_sample_v1(id,idle,6,&t)==FX_PRE_WAIT_RELEASE);
    assert(!status().cancelled);
    assert(!pilot_precapture_sample_v1(id,idle & ~FX_PRE_SAFE,7,&t));
    assert(status().cancelled && status().writing && !pilot_precapture_detach_v1(id));
    pthread_mutex_lock(&gate);
    proceed=1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&gate);
    while(status().writing) usleep(1000);
    assert(calls==1 && status().saved==1 && !status().bytes && status().cancelled);
    assert(pilot_precapture_sample_v1(id,half,8,&t)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_sample_v1(id,idle,9,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,10,&t)==FX_PRE_ARMED);
    assert(!pilot_precapture_parts_v1(id,t,&part,1,11,2000012)); /* outside window */
    assert(!status().armed && !status().count);
    assert(pilot_precapture_sample_v1(id,idle,2000012,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,2000013,&t)==FX_PRE_ARMED);
    assert(!pilot_precapture_parts_v1(id,t,&part,1,2000014,2000013)); /* future */
    assert(!status().armed);
    assert(pilot_precapture_sample_v1(id,idle,2000015,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,2000016,&t)==FX_PRE_ARMED);
    assert(!pilot_precapture_sample_v1(id,full|64,2000020,&t)); /* unknown flags */
    assert(!pilot_precapture_sample_v1(id,idle,2000017,&t)); /* stale idle */
    assert(pilot_precapture_sample_v1(id,half,2000021,&t)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_event_v1(id,FX_PRE_ABORT,2000030));
    assert(!pilot_precapture_sample_v1(id,idle,2000029,&t)); /* delayed idle after abort */
    assert(pilot_precapture_sample_v1(id,half,2000031,&t)==FX_PRE_WAIT_RELEASE);
    /* A lost release/level poll must not freeze the stale batch or reuse idle. */
    assert(pilot_precapture_sample_v1(id,idle,2000032,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,2500033,&t)==FX_PRE_WAIT_RELEASE);
    assert(pilot_precapture_sample_v1(id,idle,2500034,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,2500035,&t)==FX_PRE_ARMED);
    assert(pilot_precapture_parts_v1(id,t,&part,1,3000035,3000035));
    assert(!pilot_precapture_sample_v1(id,full,3000036,&t));
    assert(!status().writing && !status().armed && !status().count);
    assert(pilot_precapture_sample_v1(id,idle,3000037,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,half,3000038,&t)==FX_PRE_ARMED);
    assert(!pilot_precapture_parts_v1(id,t,&part,1,3500039,3500039));
    assert(!status().armed);
    assert(pilot_precapture_detach_v1(id));
}
int main(void)
{
    alarm(10);
    /* A loaded camera with no usable AP read must still veto photo capture. */
    camera.abi_version=PILOT_ABI_VERSION;
    assert(!rec_agrees(0) && !rec_agrees(1));
    change(options+2,NULL);
    assert(!strcmp(options[2].action_text,"Photo state unknown"));
    camera=(PilotApi){0};
    levels_test(); levels_interlock_test(); async_test(); mode=calls=0;
    enable(); assert(!enabled && !pilot_precapture_half_v1(0));
    assert(pilot_precapture_bind_v1(save)); enable();
    options[1].value=0; change(options+1,NULL);
    assert(pilot_precapture_half_v1(0));
    assert(!pilot_precapture_frame_v1(0,NULL,0,0) && status().armed);
    for(unsigned i=0;i<40;i++) push(i);
    assert(count==32 && used==32 && queue[head].time==8);
    assert(pilot_precapture_tick_v1(1000038)==2 && used==2);
    assert(pilot_precapture_trigger_v1(1000038)==2 && calls==2 && !used);
    for(mode=1;mode<=2;mode++) {
        assert(pilot_precapture_half_v1(0)); push(1); push(2);
        assert(pilot_precapture_trigger_v1(3)==-1 && !used && !count && !armed);
    }
    assert(calls==4 && pilot_precapture_half_v1(0)); push(3);
    assert(!pilot_precapture_tick_v1(2) && !armed);
    assert(pilot_precapture_half_v1(1)); push(4);
    assert(!pilot_precapture_tick_v1(30000001) && !armed);
    assert(pilot_precapture_half_v1(0)); push(5);
    assert(!pilot_precapture_push_v1("",LIMIT+1,6) && !used && !armed);
    assert(pilot_precapture_bind_v1(NULL) && !enabled);
    char dir[]="/tmp/fx30-photo-XXXXXX";
    assert(mkdtemp(dir));
    int fd=open(dir,O_DIRECTORY|O_RDONLY);
    assert(!pilot_precapture_bind_dir_v1(AT_FDCWD));
    int bad=open("/dev/null",O_RDONLY);
    assert(bad>=0 && !pilot_precapture_bind_dir_v1(bad));
    assert(!close(bad));
    assert(pilot_precapture_bind_dir_v1(fd)); enable();
    assert(!close(fd)); /* module owns an independent reference */
    assert(pilot_precapture_half_v1(0)); push(9);
    assert(pilot_precapture_trigger_v1(10)==1);
    assert(pilot_precapture_half_v1(0)); push(9);
    assert(pilot_precapture_trigger_v1(10)==-1);
    const char *name="pre-00000000000000000009.bin";
    fd=open(dir,O_DIRECTORY|O_RDONLY);
    int f=openat(fd,name,O_RDONLY);
    unsigned char value=0;
    assert(read(f,&value,1)==1 && value==9 && !close(f));
    assert(pilot_precapture_bind_v1(NULL));
    assert(!unlinkat(fd,name,0) && !close(fd) && !rmdir(dir));
    puts("OK: photo S1/S2 levels, tickets, interlocks, delayed parts, byte readback, async provider, stale session, release/abort, directory ownership, half/full, time window, ring, timeout, writer failure, cancel");
}
