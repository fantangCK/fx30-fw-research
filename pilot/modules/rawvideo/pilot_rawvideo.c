// SPDX-License-Identifier: GPL-3.0-only
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pilot_ui.h"
#include "dng12.h"
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

PILOT_DECLARE_MODULE_MODEL();

/* No setters, frame polling, or pointers into camera memory. A provider owns
 * the exclusive capture lease for the entire clip, including the last sync. */
static struct {
    uint64_t id,seq,time_us;
    unsigned count;
    int fd;
    FxRawFormat fmt;
    uint8_t header[DNG_HEADER],buf[48*1024];
} clip={.fd=-1};
static uint64_t generation;
static atomic_flag busy=ATOMIC_FLAG_INIT;
static _Atomic int initialized;
enum { IDLE, OPEN, WRITING, DONE, FAILED };
static _Atomic int state;

static int standard_mode(void)
{
    int (*query)(void)=(int (*)(void))dlsym(RTLD_DEFAULT,"pilot_videomodel_mode");
    return query && query()==0;
}
static void status(PilotUiOption *o,void *unused)
{
    (void)unused;
    static const char *const labels[]={"No source","Awaiting frame","Writing DNG12","Clip closed","Clip failed"};
    o->value=0;
    o->action_text=standard_mode()?labels[atomic_load(&state)]:"Need Standard mode";
    (void)pilot_ui_show_text(o->action_text,1800);
}
static PilotUiOption option={.label="RAW Video (LAB)",.kind=PILOT_UI_OPT_ACTION,
                             .action_text="No source",.on_change=status};
FX_RV_API PilotStatus pilot_module_init(const PilotApi *api)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api)
        return PILOT_STATUS_INVALID_ARGUMENT;
    PilotStatus result=pilot_ui_register_options("pilot_rawvideo.so",&option,1);
    if(result==PILOT_STATUS_OK) initialized=1;
    return result;
}

uint64_t pilot_rawvideo_begin_v1(int parent,uint32_t number,const FxRawFormat *fmt,uint32_t flags)
{
    if(!initialized || atomic_flag_test_and_set(&busy)) return 0;
    uint64_t id=0;
    if(clip.id || parent<0 || !number || number>9999999 || flags!=FX_RV_REQUIRED ||
       !valid_format(fmt) || !standard_mode() || generation==UINT64_MAX) goto done;
    char name[16];
    snprintf(name,sizeof name,"C%07u",number);
    if(mkdirat(parent,name,0700)<0) goto fail;
    int fd=openat(parent,name,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if(fd<0) goto fail;
    if(fsync(parent)<0) { close(fd); goto fail; }
    clip.fd=fd;
    clip.fmt=*fmt;
    make_header(clip.header,&clip.fmt);
    clip.count=0;
    id=clip.id=++generation;
    state=OPEN;
    goto done;
fail:
    state=FAILED;
done:
    atomic_flag_clear(&busy);
    return id;
}
static int write_all(int fd,const uint8_t *src,size_t bytes)
{
    while(bytes) {
        ssize_t n=write(fd,src,bytes);
        if(n<0 && errno==EINTR) continue;
        if(n<=0) return 0;
        src+=n; bytes-=(size_t)n;
    }
    return 1;
}
static int pack_frame(int fd,const uint16_t *pixels)
{
    const FxRawFormat *f=&clip.fmt;
    size_t used=0;
    for(size_t y=0;y<f->height;y++) {
        const uint16_t *row=pixels+y*f->stride;
        for(unsigned x=0;x<f->width;x+=2) {
            unsigned a=row[x], b=row[x+1];
            if((a|b)>4095) return 0; /* reject, never mask an unknown source */
            clip.buf[used++]=(uint8_t)(a>>4);
            clip.buf[used++]=(uint8_t)((a<<4)|(b>>8));
            clip.buf[used++]=(uint8_t)b;
            if(used==sizeof clip.buf) {
                if(!write_all(fd,clip.buf,used)) return 0;
                used=0;
            }
        }
    }
    return write_all(fd,clip.buf,used);
}
static int save_frame(const FxRawFrame *frame)
{
    const FxRawFormat *fmt=&clip.fmt;
    size_t needed=((size_t)(fmt->height-1)*fmt->stride+fmt->width)*sizeof(uint16_t);
    if(!frame || frame->flags!=FX_RV_REQUIRED || !frame->pixels || frame->bytes<needed ||
       (uintptr_t)frame->pixels%_Alignof(uint16_t) || clip.count>=9999999 ||
       (clip.count && (clip.seq==UINT64_MAX || frame->seq!=clip.seq+1 ||
                       frame->time_us<=clip.time_us)) || !standard_mode()) return 0;
    char name[20];
    snprintf(name,sizeof name,"F%07u.DNG",clip.count+1);
    int fd=openat(clip.fd,name,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0) return 0;
    int ok=write_all(fd,clip.header,sizeof clip.header) && pack_frame(fd,frame->pixels) &&
           fsync(fd)==0 && standard_mode();
    if(close(fd)<0) ok=0;
    if(!ok || fsync(clip.fd)<0) {
        /* Only the file created by this call, never a pre-existing frame. */
        unlinkat(clip.fd,name,0);
        (void)fsync(clip.fd);
        return 0;
    }
    clip.seq=frame->seq; clip.time_us=frame->time_us;
    ++clip.count;
    state=WRITING;
    return 1;
}
static int finish(int ok)
{
    if(close(clip.fd)<0 || !clip.count) ok=0;
    clip.fd=-1; clip.id=0;
    state=ok?DONE:FAILED;
    return ok;
}
int pilot_rawvideo_frame_v1(uint64_t id,const FxRawFrame *frame)
{
    if(!id || atomic_flag_test_and_set(&busy)) return 0;
    int ok=0;
    if(id==clip.id) {
        ok=save_frame(frame);
        if(!ok) finish(0);
    }
    atomic_flag_clear(&busy);
    return ok;
}
int pilot_rawvideo_end_v1(uint64_t id)
{
    if(!id || atomic_flag_test_and_set(&busy)) return 0;
    int ok=id==clip.id && finish(standard_mode());
    atomic_flag_clear(&busy);
    return ok;
}
