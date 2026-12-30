#define _GNU_SOURCE
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include "precapture.h"
#include "pilot_ui.h"
#include "movie_input.h"
#include "still_ap.h"
#include "still_raw.h"
#include "main_jpeg.h"
#include <pthread.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
PILOT_DECLARE_MODULE_MODEL();

enum { LIMIT=64*1024*1024, SLOTS=32 };
typedef struct { void *data; size_t bytes; uint64_t time,exposure; } Photo;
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
enum { LEVEL_ENCODED=1, LEVEL_RAW=2 };
static int levels,released;
static struct {
    FxStillPlan plan;
    FxStillPool pool;
    FxPhotoLedger baseline;
    uint64_t last_id,last_us;
    int native,awaiting_origin;
    FxRawIdentity last_native,identity[SLOTS]; /* indexed exactly like queue */
    unsigned char pending[SLOTS]; /* retained main exposure, read not yet complete */
    uint64_t edge_us; /* frozen, waiting for read completion before submission */
    unsigned limit,keys;
    FxRawIo io;
    void *user;
    uint64_t owner; /* nonzero until independent idle proof */
    int busy,draining;
    unsigned retired;
    FxRawExposure drops[SLOTS];
} raw;
static int has_sink(void) { return writer || levels==LEVEL_RAW; }
static unsigned jpeg_width,jpeg_height;
enum { LEVEL_FRESH_US=500000 };
static uint64_t press,clock_us,level_us;
static PilotApi camera;
static uintptr_t appfw_base;
/* Standalone host consumers do not initialize a Pilot module. On camera,
 * the AP may veto an independent producer, never supply missing safety bits. */
static int rec_agrees(int active)
{
    if(!camera.abi_version) return 1;
    return fx_movie_input_read(&camera,appfw_base,NULL)==
           (active?FX_MOVIE_RECORDING:FX_MOVIE_STANDBY);
}

static int photo_gate(unsigned flags,int poll)
{
    FxPhotoAp state;
    if(!camera.abi_version) return 1;
    if(!rec_agrees(0) || !fx_photo_ap_read(&camera,appfw_base,&state) ||
       (levels==LEVEL_RAW && !fx_photo_hi_plus(&camera,appfw_base))) return 0;
    /* The FX30 can report CAP before is_s2_on. Only a provider-confirmed
     * edge with matching contacts may freeze early. Never grant on CAP.
     * While pending, a release or a missing contact invalidates the edge. */
    if(poll && raw.io && raw.native && ((armed && count && (flags&FX_PRE_S2) && !state.full) ||
                                        raw.awaiting_origin)) {
        unsigned tact;
        if(!(flags&FX_PRE_S2) || state.mode!=2 || state.allowed!=1 || state.origin!=0 ||
           !fx_photo_tact_read(&camera,appfw_base,&tact) || tact!=flags) return 0;
        raw.awaiting_origin=!state.full;
        return 1;
    }
    return fx_photo_allows(&state,flags);
}

static pthread_t worker;
static pthread_cond_t wake=PTHREAD_COND_INITIALIZER;
static int stopping;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
/* Preserve the original four indices even for native sessions. */
static const char *const durations[]={"1 s","2 s","3 s","5 s","0.1 s","0.2 s","0.3 s","0.5 s","0.8 s","5 frames","10 frames","1 frame","3 frames"};
static const unsigned duration_ms[]={1000,2000,3000,5000,100,200,300,500,800,0,0,0,0};
static const unsigned frame_limits[]={[9]=5,[10]=10,[11]=1,[12]=3};
enum { RAW_CHOICES=sizeof durations/sizeof *durations };
_Static_assert(RAW_CHOICES==sizeof duration_ms/sizeof *duration_ms,"duration choices");
_Static_assert(RAW_CHOICES==sizeof frame_limits/sizeof *frame_limits,"frame choices");
_Static_assert(SLOTS==sizeof ((FxRawBatch *)0)->frames/sizeof(FxRawExposure),"RAW batch capacity");
static void change(PilotUiOption *,void *);
static PilotUiOption options[]={
    {.label="Pre-Capture",.kind=PILOT_UI_OPT_BOOL,.on_change=change},
    {.label="Pre-Capture Duration",.kind=PILOT_UI_OPT_ENUM,.choices=durations,.choice_count=4,.value=1,.on_change=change},
    {.label="Pre-Capture Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=change}
};
static void discard_photo(unsigned index)
{
    /* At most one ringful can expire between serialized provider calls.
     * cancel() clears armed/writing before popping: ABORT covers that case. */
    if(raw.io && armed && queue[index].exposure)
        raw.drops[raw.retired++]=(FxRawExposure){queue[index].exposure,queue[index].time};
    used-=queue[index].bytes;
    free(queue[index].data);
    queue[index]=(Photo){0};
    --count;
}
static void pop(void)
{
    discard_photo(head);
    head=(head+1)%SLOTS;
}
static void cancel(void)
{
    armed=released=0;
    raw.edge_us=0;
    raw.awaiting_origin=0;
    if(writing) {
        cancelled=1;
        if(levels!=LEVEL_RAW) return; /* encoded writer borrows the head */
        writing=0; /* native handoff copied IDs only; no retry */
    }
    while(count) pop();
}
static void change(PilotUiOption *o,void *unused)
{
    (void)unused;
    static char text[40];
    FxMovieRec state=FX_MOVIE_UNKNOWN;
    FxPhotoAp ap;
    int observed=0;
    if(o==options+2) {
        state=fx_movie_input_read(&camera,appfw_base,NULL);
        observed=state==FX_MOVIE_STANDBY && fx_photo_ap_read(&camera,appfw_base,&ap);
        if(observed && camera.mlog && camera.mlog->print) {
            char line[96];
            snprintf(line,sizeof line,"PHOTO_AP mode=%u allowed=%u user_af=%u s2=%u origin=%u",
                     ap.mode,ap.allowed,ap.user_af,ap.full,ap.origin);
            camera.mlog->print(camera.mlog,line);
            unsigned keys;
            if(ap.mode==2 && fx_photo_tact_read(&camera,appfw_base,&keys)) {
                snprintf(line,sizeof line,"PHOTO_TACT lock=%u cap=%u",
                         !!(keys&FX_PRE_S1),!!(keys&FX_PRE_S2));
                camera.mlog->print(camera.mlog,line);
            }
        }
    }
    pthread_mutex_lock(&lock);
    if(o==options) {
        enabled=o->value==1 && has_sink() && !writing && !stopping;
        o->value=enabled;
        if(!enabled) cancel();
    } else if(o==options+1) {
        if(o->value<0 || o->value>=(levels==LEVEL_RAW?RAW_CHOICES:4)) o->value=1;
        window=duration_ms[o->value]*1000u;
        raw.limit=frame_limits[o->value];
        cancel();
    }
    if(raw.owner && !armed && !writing) {
        snprintf(text,sizeof text,"RAW drain pending");
    } else if(has_sink()) {
        snprintf(text,sizeof text,"%s %u",raw.awaiting_origin?"Checking S2":raw.edge_us?"Reading":writing?"Saving":failed?"Failed":cancelled?"Cancelled":
                 armed?"Armed":!session?"Manual sink only":enabled?"Ready":"Off",armed || writing?count:saved);
    } else {
        const char *why="No still source / writer";
        if(o==options+2) {
            if(state==FX_MOVIE_RECORDING) why="Recording";
            else if(state!=FX_MOVIE_STANDBY || !observed) why="Photo state unknown";
            else if(ap.mode!=2) why="Not still mode";
            else if(!ap.allowed) why="Capture blocked";
            else if(fx_photo_hi_plus(&camera,appfw_base)) why="Hi+ RAW+JPEG / No source";
        }
        snprintf(text,sizeof text,"%s",why);
    }
    options[2].action_text=text;
    int missing=!has_sink();
    pthread_mutex_unlock(&lock);
    if(missing) (void)pilot_ui_show_text(text,2000);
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
    if(!enabled || !has_sink() || writing || stopping) return 0;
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
    while(count && window && now-queue[head].time>window) pop();
    return 1;
}
unsigned pilot_precapture_tick_v1(uint64_t now)
{
    pthread_mutex_lock(&lock);
    unsigned n=!session && expire(now)?count:0;
    pthread_mutex_unlock(&lock);
    return n;
}
static size_t parts_size(const FxPrePart *parts,size_t n,size_t limit)
{
    size_t bytes=0;
    if(!parts || !n || n>32) return 0;
    for(size_t i=0;i<n;i++) {
        if(!parts[i].data || !parts[i].bytes || parts[i].bytes>limit-bytes) return 0;
        bytes+=parts[i].bytes;
    }
    return bytes;
}
static void *copy_parts(const FxPrePart *parts,size_t n,size_t bytes)
{
    unsigned char *copy=malloc(bytes);
    if(!copy) return NULL;
    size_t offset=0;
    for(size_t i=0;i<n;i++) {
        memcpy(copy+offset,parts[i].data,parts[i].bytes);
        offset+=parts[i].bytes;
    }
    return copy;
}
static int append_locked(const FxPrePart *parts,size_t n,uint64_t captured)
{
    size_t bytes=parts_size(parts,n,LIMIT);
    if(!bytes) goto fail;
    if(count && queue[(head+count-1)%SLOTS].time>=captured) return 0;
    while(count==SLOTS || used>LIMIT-bytes) pop();
    void *copy=copy_parts(parts,n,bytes);
    if(!copy) goto fail;
    if(jpeg_width && !fx_main_jpeg(copy,bytes,jpeg_width,jpeg_height)) {
        free(copy);
        goto fail;
    }
    queue[(head+count)%SLOTS]=(Photo){copy,bytes,captured,0};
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
    /* Level frames are strictly ordered and captured <= delivered <= S2.
     * At most the tail can tie the shutter timestamp. It is not pre-S2. */
    if(levels && count) {
        unsigned tail=(head+count-1)%SLOTS;
        if(queue[tail].time==now) discard_photo(tail);
    }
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
static uint64_t attach(int use_levels,unsigned width,unsigned height)
{
    pthread_mutex_lock(&lock);
    uint64_t id=0;
    if(writer && !session && !enabled && !writing && generation!=UINT64_MAX &&
       !pthread_create(&worker,NULL,consume,NULL)) {
        levels=use_levels;
        jpeg_width=width; jpeg_height=height;
        clock_us=level_us=press=released=0;
        id=session=++generation;
    }
    pthread_mutex_unlock(&lock);
    return id;
}
uint64_t pilot_precapture_attach_v1(void) { return attach(0,0,0); }
uint64_t pilot_precapture_attach_levels_v1(void) { return attach(LEVEL_ENCODED,0,0); }
uint64_t pilot_precapture_attach_jpeg_v1(unsigned width,unsigned height)
{
    if(!width || !height || width>65535 || height>65535) return 0;
    return attach(LEVEL_ENCODED,width,height);
}
int pilot_precapture_detach_v1(uint64_t id)
{
    pthread_mutex_lock(&lock);
    if(!id || id!=session || writing || stopping || raw.busy || raw.owner) {
        pthread_mutex_unlock(&lock);
        return 0;
    }
    stopping=1;
    enabled=options[0].value=0;
    cancel();
    int native=levels==LEVEL_RAW;
    if(!native) pthread_cond_signal(&wake);
    pthread_mutex_unlock(&lock);
    int ok=native || !pthread_join(worker,NULL);
    pthread_mutex_lock(&lock);
    if(ok) {
        if(directory>=0) close(directory);
        directory=-1;
        writer=NULL;
        session=0;
        if(native) {
            options[1].choice_count=4;
            if(options[1].value<0 || options[1].value>=4) options[1].value=1;
            window=duration_ms[options[1].value]*1000u;
            memset(&raw,0,sizeof raw);
        }
        levels=0;
        jpeg_width=jpeg_height=0;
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
        case FX_PRE_ABORT:
            if(levels && now>clock_us) clock_us=now; /* fence delayed pre-abort samples */
            cancel(); ok=1; break;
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
static FxPreResult sample_locked(unsigned flags,uint64_t now,uint64_t *ticket)
{
    FxPreResult result=FX_PRE_REJECTED;
    if(stopping || !enabled) goto done;
    /* Even a failed interlock sample fences older idle reports. */
    if(!advance_locked(now)) goto done;
    /* Arrival of a photo is not a fresh poll of either shutter switch. */
    if(now-level_us>LEVEL_FRESH_US) {
        released=0;
        if(armed || writing) { cancel(); goto done; }
    }
    level_us=now;
    unsigned keys=flags & (FX_PRE_S1|FX_PRE_S2);
    if(!ticket || (flags & ~(FX_PRE_S1|FX_PRE_S2))!=FX_PRE_REQUIRED || !photo_gate(keys,1)) {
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
            if(levels==LEVEL_ENCODED) pthread_cond_signal(&wake);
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
    return result;
}
FxPreResult pilot_precapture_sample_v1(uint64_t id,unsigned flags,uint64_t now,uint64_t *ticket)
{
    if(ticket) *ticket=0;
    pthread_mutex_lock(&lock);
    FxPreResult result=levels==LEVEL_ENCODED && id==session ? sample_locked(flags,now,ticket):FX_PRE_REJECTED;
    pthread_mutex_unlock(&lock);
    return result;
}
int pilot_precapture_parts_v1(uint64_t id,uint64_t ticket,const FxPrePart *parts,
                              size_t n,uint64_t captured,uint64_t delivered)
{
    pthread_mutex_lock(&lock);
    int ok=0;
    if(levels==LEVEL_ENCODED && id==session && !stopping && armed && ticket==press &&
       advance_locked(delivered) && expire(delivered)) {
        if(captured>delivered || delivered-level_us>LEVEL_FRESH_US || !photo_gate(FX_PRE_S1,0)) cancel();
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
    *out=(FxPreStatus){has_sink(),session!=0,enabled,armed,writing,failed,cancelled,count,saved,used};
    pthread_mutex_unlock(&lock);
    return 1;
}
#include "still_raw.inc"

#ifdef PILOT_PHOTO_TRACE
#include "still_card_trace.inc"
#endif

FX_PUBLIC PilotStatus pilot_module_init(const PilotApi *api)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api) return PILOT_STATUS_INVALID_ARGUMENT;
    camera=*api;
    appfw_base=fx_photo_appfw_base();
    PilotStatus rc=pilot_ui_register_options("pilot_precapture.so",options,3);
#ifdef PILOT_PHOTO_TRACE
    if(rc==PILOT_STATUS_OK) card_trace_start();
#endif
    return rc;
}
