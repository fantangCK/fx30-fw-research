#define _GNU_SOURCE
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include "precapture.h"
#include "pilot_ui.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
PILOT_DECLARE_MODULE_MODEL();

enum { LIMIT=64*1024*1024, SLOTS=32 };
typedef struct { void *data; size_t bytes; uint64_t time; } Photo;
static Photo queue[SLOTS];
static unsigned head,count;
static size_t used;
static uint64_t start,last,window=2000000;
static int enabled,armed,writing,cancelled,failed;
static FxPhotoWriter writer;
static unsigned saved;
static uint64_t session,generation;
/* Level sessions require a safe released sample before each rising S1.
 * The press serial (not the session alone) fences delayed encoder output. */
static int levels,released;
static uint64_t press,clock_us;
static pthread_t worker;
static pthread_cond_t wake=PTHREAD_COND_INITIALIZER;
static int stopping;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static const char *const durations[]={"1 s","2 s","3 s","5 s"};
static void change(PilotUiOption *,void *);
static PilotUiOption options[]={
    {.label="Pre-Capture",.kind=PILOT_UI_OPT_BOOL,.on_change=change},
    {.label="Pre-Capture Duration",.kind=PILOT_UI_OPT_ENUM,.choices=durations,.choice_count=4,.value=1,.on_change=change},
    {.label="Pre-Capture Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=change}
};
static void pop(void)
{
    used-=queue[head].bytes;
    free(queue[head].data);
    queue[head]=(Photo){0};
    head=(head+1)%SLOTS;
    --count;
}
static void cancel(void)
{
    armed=released=0;
    if(writing) cancelled=1;
    else while(count) pop();
}
static void change(PilotUiOption *o,void *unused)
{
    (void)unused;
    static const unsigned seconds[]={1,2,3,5};
    static char text[40];
    pthread_mutex_lock(&lock);
    if(o==options) {
        enabled=o->value==1 && writer && !writing && !stopping;
        o->value=enabled;
        if(!enabled) cancel();
    } else if(o==options+1) {
        if(o->value<0 || o->value>=4) o->value=1;
        window=seconds[o->value]*1000000u;
        cancel();
    }
    snprintf(text,sizeof text,"%s %u",!writer?"No source/writer":writing?"Saving":failed?"Failed":cancelled?"Cancelled":
             armed?"Armed":!session?"Manual sink only":enabled?"Ready":"Off",armed || writing?count:saved);
    options[2].action_text=text;
    int missing=!writer;
    pthread_mutex_unlock(&lock);
    if(missing) (void)pilot_ui_show_text("No still source / writer",2000);
}
/* Exclusive filenames: never truncate an existing capture. On I/O failure
 * discard only this attempt. No retries of a partially saved batch. */
static int directory=-1;
static int save_photo(const void *data,size_t bytes,uint64_t stamp)
{
    char name[48];
    const unsigned char *p=data;
    const char *ext=bytes>=4 && p[0]==255 && p[1]==216 && p[bytes-2]==255 && p[bytes-1]==217 ? "jpg":"bin";
    snprintf(name,sizeof name,"pre-%020llu.%s",(unsigned long long)stamp,ext);
    int fd=openat(directory,name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0600);
    if(fd<0) return 0;
    while(bytes) {
        ssize_t n=write(fd,p,bytes);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) break;
        bytes-=(size_t)n;
        p+=n;
    }
    int ok=!bytes && !fsync(fd);
    if(close(fd)) ok=0;
    if(!ok) unlinkat(directory,name,0);
    return ok && !fsync(directory);
}
/* Bind/unbind on UI thread. A busy writer retains ownership until it returns. */
static int bind_sink(FxPhotoWriter fn,int dirfd)
{
    pthread_mutex_lock(&lock);
    int ok=!writing && !session;
    if(ok) {
        cancel();
        if(directory>=0) close(directory);
        directory=dirfd;
        writer=fn;
        enabled=failed=cancelled=options[0].value=0;
        saved=0;
    }
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_bind_v1(FxPhotoWriter fn) { return bind_sink(fn,-1); }
int pilot_precapture_bind_dir_v1(int dirfd)
{
    if(dirfd<0) return 0; /* never resolve AT_FDCWD */
    int fd=openat(dirfd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(fd<0) return 0;
    if(!bind_sink(save_photo,fd)) {
        close(fd);
        return 0;
    }
    return 1;
}
void pilot_precapture_cancel_v1(void)
{
    pthread_mutex_lock(&lock);
    cancel();
    pthread_mutex_unlock(&lock);
}
static int expire(uint64_t now);
static int half_locked(uint64_t now)
{
    if(!enabled || !writer || writing || stopping) return 0;
    if(armed) return expire(now);
    start=last=now; armed=1; failed=cancelled=0; saved=0;
    return 1;
}
int pilot_precapture_half_v1(uint64_t now)
{
    pthread_mutex_lock(&lock);
    int ok=!session && half_locked(now);
    pthread_mutex_unlock(&lock);
    return ok;
}
static int expire(uint64_t now)
{
    if(!armed) return 0;
    if(now<last || now-start>=30000000) { cancel(); return 0; }
    last=now;
    while(count && now-queue[head].time>window) pop();
    return 1;
}
unsigned pilot_precapture_tick_v1(uint64_t now)
{
    pthread_mutex_lock(&lock);
    unsigned n=!session && expire(now)?count:0;
    pthread_mutex_unlock(&lock);
    return n;
}
static int append_locked(const FxPrePart *parts,size_t n,uint64_t captured)
{
    size_t bytes=0;
    if(!parts || !n || n>32) goto fail;
    for(size_t i=0;i<n;i++) {
        if(!parts[i].data || !parts[i].bytes || parts[i].bytes>LIMIT-bytes) goto fail;
        bytes+=parts[i].bytes;
    }
    if(count && queue[(head+count-1)%SLOTS].time>=captured) return 0;
    while(count==SLOTS || used>LIMIT-bytes) pop();
    unsigned char *copy=malloc(bytes);
    if(!copy) goto fail;
    size_t offset=0;
    for(size_t i=0;i<n;i++) {
        memcpy(copy+offset,parts[i].data,parts[i].bytes);
        offset+=parts[i].bytes;
    }
    queue[(head+count)%SLOTS]=(Photo){copy,bytes,captured};
    ++count;
    used+=bytes;
    return 1;
fail:
    failed=1;
    cancel();
    return 0;
}
static int push_frame(uint64_t id,const void *frame,size_t bytes,uint64_t now)
{
    FxPrePart part={frame,bytes};
    pthread_mutex_lock(&lock);
    int ok=id==session && !levels && !stopping && expire(now) && append_locked(&part,1,now);
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_frame_v1(uint64_t id,const void *frame,size_t bytes,uint64_t now)
{
    return id && push_frame(id,frame,bytes,now);
}
int pilot_precapture_push_v1(const void *frame,size_t bytes,uint64_t now)
{
    return push_frame(0,frame,bytes,now);
}
/* Freeze before releasing the event lock. Only the consumer pops while
 * writing, even across cancellation and reentrant sink calls. */
static int freeze_locked(uint64_t now)
{
    if(!expire(now)) return 0;
    armed=0;
    writing=count!=0;
    return writing;
}
static int drain_locked(void)
{
    while(count && !cancelled) {
        Photo f=queue[head];
        pthread_mutex_unlock(&lock);
        int ok=writer(f.data,f.bytes,f.time);
        pthread_mutex_lock(&lock);
        if(ok!=1) { failed=1; break; }
        ++saved;
        pop();
    }
    writing=0;
    cancel();
    return failed || cancelled ? -1 : (int)saved;
}
int pilot_precapture_trigger_v1(uint64_t now)
{
    pthread_mutex_lock(&lock);
    int result=!session && freeze_locked(now)?drain_locked():0;
    pthread_mutex_unlock(&lock);
    return result;
}
static void *consume(void *unused)
{
    (void)unused;
    pthread_mutex_lock(&lock);
    while(!stopping) {
        if(writing) drain_locked();
        else pthread_cond_wait(&wake,&lock);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}
static uint64_t attach(int use_levels)
{
    pthread_mutex_lock(&lock);
    uint64_t id=0;
    if(writer && !session && !enabled && !writing && generation!=UINT64_MAX &&
       !pthread_create(&worker,NULL,consume,NULL)) {
        levels=use_levels;
        clock_us=press=released=0;
        id=session=++generation;
    }
    pthread_mutex_unlock(&lock);
    return id;
}
uint64_t pilot_precapture_attach_v1(void) { return attach(0); }
uint64_t pilot_precapture_attach_levels_v1(void) { return attach(1); }
int pilot_precapture_detach_v1(uint64_t id)
{
    pthread_mutex_lock(&lock);
    if(!id || id!=session || writing || stopping) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    stopping=1;
    enabled=options[0].value=0;
    cancel();
    pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    int ok=!pthread_join(worker,NULL);
    pthread_mutex_lock(&lock);
    if(ok) {
        if(directory>=0) close(directory);
        directory=-1;
        writer=NULL;
        session=0;
        levels=0;
        stopping=0;
    } else failed=1; /* retain ownership on uncertain shutdown */
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_event_v1(uint64_t id,FxPreEvent event,uint64_t now)
{
    pthread_mutex_lock(&lock);
    int ok=0;
    if(id && id==session && !stopping && (!levels || event==FX_PRE_ABORT)) {
        switch(event) {
        case FX_PRE_HALF: ok=half_locked(now); break;
        case FX_PRE_FULL:
            ok=freeze_locked(now);
            if(ok) pthread_cond_signal(&wake);
            break;
        case FX_PRE_RELEASE: if(armed) cancel(); ok=1; break;
        case FX_PRE_TICK: ok=expire(now); break;
        case FX_PRE_ABORT: cancel(); ok=1; break;
        default: break;
        }
    }
    pthread_mutex_unlock(&lock);
    return ok;
}
static int advance_locked(uint64_t now)
{
    if(now<clock_us) {
        cancel();
        return 0;
    }
    clock_us=now;
    return 1;
}
FxPreResult pilot_precapture_sample_v1(uint64_t id,unsigned flags,uint64_t now,uint64_t *ticket)
{
    FxPreResult result=FX_PRE_REJECTED;
    if(ticket) *ticket=0;
    pthread_mutex_lock(&lock);
    if(!levels || id!=session || stopping || !enabled) goto done;
    /* Even a failed interlock sample fences older idle reports. */
    if(!advance_locked(now)) goto done;
    unsigned keys=flags & (FX_PRE_S1|FX_PRE_S2);
    if(!ticket || (flags & ~(FX_PRE_S1|FX_PRE_S2))!=FX_PRE_REQUIRED) {
        cancel(); /* including the remainder of a frozen batch */
        goto done;
    }
    if(writing) {
        result=FX_PRE_WAIT_RELEASE;
    } else if(!keys) {
        if(armed) cancel();
        released=1;
        result=FX_PRE_IDLE;
    } else if(keys & FX_PRE_S2) {
        released=0;
        if(!armed) result=FX_PRE_WAIT_RELEASE;
        else if(freeze_locked(now)) {
            pthread_cond_signal(&wake);
            result=FX_PRE_QUEUED;
        }
    } else if(!armed && !released) {
        result=FX_PRE_WAIT_RELEASE;
    } else {
        if(!armed) {
            released=0;
            if(press==UINT64_MAX) goto done;
            ++press;
        }
        if(half_locked(now)) {
            *ticket=press;
            result=FX_PRE_ARMED;
        }
    }
done:
    pthread_mutex_unlock(&lock);
    return result;
}
int pilot_precapture_parts_v1(uint64_t id,uint64_t ticket,const FxPrePart *parts,
                              size_t n,uint64_t captured,uint64_t delivered)
{
    pthread_mutex_lock(&lock);
    int ok=0;
    if(levels && id==session && !stopping && armed && ticket==press &&
       advance_locked(delivered) && expire(delivered)) {
        if(captured>delivered) cancel();
        else if(captured>=start && delivered-captured<=window)
            ok=append_locked(parts,n,captured);
    }
    pthread_mutex_unlock(&lock);
    return ok;
}
int pilot_precapture_status_v1(FxPreStatus *out)
{
    if(!out) return 0;
    pthread_mutex_lock(&lock);
    *out=(FxPreStatus){writer!=NULL,session!=0,enabled,armed,writing,failed,cancelled,count,saved,used};
    pthread_mutex_unlock(&lock);
    return 1;
}
FX_PUBLIC PilotStatus pilot_module_init(const PilotApi *api)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api) return PILOT_STATUS_INVALID_ARGUMENT;
    return pilot_ui_register_options("pilot_precapture.so",options,3);
}
