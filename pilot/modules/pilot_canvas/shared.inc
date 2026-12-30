/* FX30 backend for Pilot shared layers. Synchronous copy; no Sony graphics
 * operation on a producer thread. See shared.h for the upstream MIT ABI. */
#include "shared.h"
#include <stdlib.h>
static pthread_mutex_t paint_lock=PTHREAD_MUTEX_INITIALIZER;
static void wake_lcd(void)
{
    void *ws=fx_opd_api.system();
    if(ws) fx_opd_api.notify(ws);
}
static CanvasSlot *shared_slot(uint64_t h)
{
    for(unsigned i=0;i<2;i++) if(h && slots[i].layer==h && !slots[i].monitor) return slots+i;
    return NULL;
}
/* Last queued frame reached our Sprite, not a physical display receipt.
 * Never inspect the native widget from the querying (menu) thread. */
CANVAS_PUBLIC int pilot_fx30_canvas_drawn_v1(uint64_t h)
{
    pthread_mutex_lock(&fx_opd_lock);
    CanvasSlot *s=shared_slot(h);
    int drawn=s && s->next.count && !s->restore && s->presented==h && s->drawn_seq==s->next.seq;
    pthread_mutex_unlock(&fx_opd_lock);
    return drawn;
}
/* Optional FX30 extension. Ordinary layers and metering keep their existing
 * detach rules; a new owner never inherits a previous layer's policy. */
CANVAS_PUBLIC int pilot_fx30_canvas_static_v1(uint64_t h,int retain)
{
    pthread_mutex_lock(&fx_opd_lock);
    CanvasSlot *s=shared_slot(h);
    if(s) {
        s->retain=!!retain;
        if(!retain) s->restore=0;
    }
    pthread_mutex_unlock(&fx_opd_lock);
    return s!=NULL;
}
static PilotStatus shared_create(uint64_t *out)
{
    if(!out) return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&fx_opd_lock);
    /* Leave the first native slot free for Monitor whenever possible. */
    *out=reserve_slot(slots[1].layer ? slots : slots+1,0);
    pthread_mutex_unlock(&fx_opd_lock);
    return *out ? PILOT_STATUS_OK : PILOT_STATUS_CONFLICT;
}
/* Direct solid colors for reference charts. Keep all eight bits and avoid
 * expanding a few rectangles into a full bitmap on the menu thread. */
CANVAS_PUBLIC PilotStatus pilot_fx30_canvas_rects_v1(uint64_t h,const FxCanvasRect *rects,size_t count)
{
    if(!rects || !count || count>FX_OPD_CAP) return PILOT_STATUS_RANGE;
    for(size_t i=0;i<count;i++) {
        const FxCanvasRect *r=rects+i;
        if(!r->w || !r->h || r->x+r->w>640 || r->y+r->h>480) return PILOT_STATUS_RANGE;
    }
    pthread_mutex_lock(&fx_opd_lock);
    CanvasSlot *s=shared_slot(h);
    if(s) {
        free(s->pixels); s->pixels=NULL;
        memcpy(s->next.rect,rects,count*sizeof *rects);
        s->next.count=count; ++s->next.seq;
        __atomic_store_n(&s->requested,1,__ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&fx_opd_lock);
    if(!s) return PILOT_STATUS_NOT_FOUND;
    wake_lcd();
    return PILOT_STATUS_OK;
}
/* Merge adjacent scan lines with identical solid spans. Refuse a complex
 * image atomically rather than truncating it to the native rect budget. */
static int pack_rects(struct fx_opd_frame *out,const PilotCanvasLayerFrame *f,const uint16_t *pixels)
{
    unsigned prev[640],next[640],pn=0;
    out->count=0;
    for(int y=0;y<f->height;y++) {
        unsigned n=0,j=0;
        for(int x=0;x<f->width;) {
            int left=x;
            uint16_t p=pixels[x++];
            while(x<f->width && pixels[x]==p) ++x;
            unsigned alpha=((p&15)*f->alpha+7)/15;
            if(!alpha) continue;
            struct fx_opd_rect r={f->x+left,f->y+y,x-left,1,
                {(p>>12)*17,((p>>8)&15)*17,((p>>4)&15)*17,alpha}};
            while(j<pn && out->rect[prev[j]].x<r.x) ++j;
            if(j<pn) {
                struct fx_opd_rect *a=&out->rect[prev[j]];
                if(a->x==r.x && a->w==r.w && !memcmp(a->rgba,r.rgba,4)) {
                    ++a->h; next[n++]=prev[j++]; continue;
                }
            }
            if(out->count==FX_OPD_CAP) return 0;
            next[n++]=out->count;
            out->rect[out->count++]=r;
        }
        pixels+=f->width;
        memcpy(prev,next,n*sizeof *next); pn=n;
    }
    return 1;
}
static PilotStatus shared_paint(uint64_t h,const PilotCanvasLayerFrame *f,const uint16_t *src,size_t stride,
                               PilotCanvasLayerDrawFn paint,void *user,int x,int y,int w,int height)
{
    if(!f || !f->width || !f->height || f->x<0 || f->y<0 || f->x>640-f->width || f->y>480-f->height ||
       (!paint && (!src || (uintptr_t)src%2 || stride<f->width || stride>SIZE_MAX/2/f->height)))
        return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&paint_lock);
    pthread_mutex_lock(&fx_opd_lock);
    CanvasSlot *s=shared_slot(h);
    PilotStatus status=PILOT_STATUS_NOT_FOUND;
    int changed=0;
    uint16_t *buf=NULL;
    size_t bytes=(size_t)f->width*f->height*2;
    if(!s) goto done;
    if(!paint && (w<=0 || height<=0 || x>=f->width || y>=f->height || (int64_t)x+w<=0 || (int64_t)y+height<=0)) {
        status=PILOT_STATUS_OK; goto done;
    }
    /* Serialize painters, but never hold the UI lock during client code. */
    uint64_t seq=s->next.seq;
    pthread_mutex_unlock(&fx_opd_lock);
    buf=calloc(1,bytes);
    if(buf && paint) paint(buf,f->width,f->height,user);
    pthread_mutex_lock(&fx_opd_lock);
    if(!buf) { status=PILOT_STATUS_SYSTEM; goto done; }
    if(shared_slot(h)!=s || seq!=s->next.seq) goto done;
    if(!paint) {
        int right=(int64_t)x+w>f->width ? f->width : x+w;
        int bottom=(int64_t)y+height>f->height ? f->height : y+height;
        if(x<0) x=0;
        if(y<0) y=0;
        if(s->pixels && s->width==f->width && s->height==f->height) memcpy(buf,s->pixels,bytes);
        else { x=y=0; right=f->width; bottom=f->height; }
        for(int i=y;i<bottom;i++) memcpy(buf+i*f->width+x,src+i*stride+x,(right-x)*2u);
    }
    struct fx_opd_frame next={.seq=seq+1};
    pthread_mutex_unlock(&fx_opd_lock);
    int fits=pack_rects(&next,f,buf);
    pthread_mutex_lock(&fx_opd_lock);
    if(shared_slot(h)!=s || seq!=s->next.seq) goto done;
    if(!fits) { status=PILOT_STATUS_RANGE; goto done; }
    free(s->pixels); s->pixels=buf; buf=NULL;
    s->width=f->width; s->height=f->height; s->next=next;
    __atomic_store_n(&s->requested,1,__ATOMIC_RELEASE);
    changed=1; status=PILOT_STATUS_OK;
done:
    pthread_mutex_unlock(&fx_opd_lock);
    pthread_mutex_unlock(&paint_lock);
    free(buf);
    if(changed) wake_lcd();
    return status;
}
static PilotStatus shared_draw(uint64_t h,const PilotCanvasLayerFrame *f,PilotCanvasLayerDrawFn fn,void *user)
{ return shared_paint(h,f,NULL,0,fn,user,0,0,640,480); }
static PilotStatus shared_rect(uint64_t h,const PilotCanvasLayerFrame *f,const uint16_t *p,size_t stride,int x,int y,int w,int height)
{ return shared_paint(h,f,p,stride,NULL,NULL,x,y,w,height); }
static PilotStatus shared_blit(uint64_t h,const PilotCanvasLayerFrame *f,const uint16_t *p,size_t stride)
{ return shared_rect(h,f,p,stride,0,0,640,480); }
static PilotStatus shared_hide(uint64_t h,int destroy)
{
    pthread_mutex_lock(&fx_opd_lock);
    CanvasSlot *s=shared_slot(h);
    if(s) {
        free(s->pixels); s->pixels=NULL;
        s->next.count=0; ++s->next.seq;
        s->restore=0; s->last_pass_ms=0;
        if(destroy) s->layer=0;
        __atomic_store_n(&s->requested,1,__ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&fx_opd_lock);
    if(s) wake_lcd();
    return s ? PILOT_STATUS_OK : PILOT_STATUS_NOT_FOUND;
}
static PilotStatus shared_clear(uint64_t h) { return shared_hide(h,0); }
static PilotStatus shared_destroy(uint64_t h) { return shared_hide(h,1); }
CANVAS_PUBLIC const PilotSharedCanvas *pilot_shared_canvas_v1(void)
{
    static const PilotSharedCanvas api={shared_create,shared_draw,shared_blit,shared_clear,shared_destroy};
    return &api;
}
CANVAS_PUBLIC const PilotSharedCanvasExt *pilot_shared_canvas_ext_v1(void)
{
    static const PilotSharedCanvasExt api={sizeof api,shared_rect};
    return &api;
}

/* One synchronous UI job. On timeout remove it before returning: the caller
 * may immediately release user. An already-running callback must finish. */
static pthread_mutex_t task_lock=PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t task_done=PTHREAD_COND_INITIALIZER;
static PilotCanvasUiFn pending;
static void *argument;
static int scheduled,executing;
static _Thread_local int in_presenter;
static void drain_task(void)
{
    pthread_mutex_lock(&task_lock);
    if(pending && !executing) {
        executing=1;
        pthread_mutex_unlock(&task_lock);
        pending(argument);
        pthread_mutex_lock(&task_lock);
        pending=NULL; executing=0;
        pthread_cond_signal(&task_done);
    }
    pthread_mutex_unlock(&task_lock);
}
CANVAS_PUBLIC PilotStatus pilot_canvas_run_on_ui_v1(PilotCanvasUiFn fn,void *user)
{
    if(!fn) return PILOT_STATUS_INVALID_ARGUMENT;
    if(in_presenter) { fn(user); return PILOT_STATUS_OK; }
    pthread_mutex_lock(&fx_opd_lock);
    int ready=presenter_ready();
    pthread_mutex_unlock(&fx_opd_lock);
    if(!ready) return PILOT_STATUS_DISABLED;
    struct timespec deadline;
    if(clock_gettime(CLOCK_REALTIME,&deadline)) return PILOT_STATUS_SYSTEM;
    deadline.tv_nsec+=250000000;
    if(deadline.tv_nsec>=1000000000) { deadline.tv_nsec-=1000000000; ++deadline.tv_sec; }
    pthread_mutex_lock(&task_lock);
    if(__atomic_load_n(&scheduled,__ATOMIC_ACQUIRE)) { pthread_mutex_unlock(&task_lock); return PILOT_STATUS_CONFLICT; }
    pending=fn; argument=user;
    __atomic_store_n(&scheduled,1,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&task_lock);
    wake_lcd();
    pthread_mutex_lock(&task_lock);
    while(pending && !executing && !pthread_cond_timedwait(&task_done,&task_lock,&deadline)) {}
    while(executing) pthread_cond_wait(&task_done,&task_lock);
    int ok=!pending;
    pending=NULL; argument=NULL;
    __atomic_store_n(&scheduled,0,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&task_lock);
    return ok ? PILOT_STATUS_OK : PILOT_STATUS_DISABLED;
}
