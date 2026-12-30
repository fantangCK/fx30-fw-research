#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "pilot_ui.h"
#include "monitor_layer.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
__asm__(".symver dladdr,dladdr@GLIBC_2.17");
#endif
#define CANVAS_PUBLIC __attribute__((visibility("default")))
PILOT_DECLARE_MODULE_MODEL();
static const PilotLogApi *canvas_log;
static void canvas_trace(const char *s)
{
    if(canvas_log && canvas_log->print) canvas_log->print(s);
}

/* FX30 6.01 only. Keep one process-lifetime native Sprite per slot, not a pointer to
 * Monitor's frame. libObj Sprite::Sprite initializes through byte 219;
 * Widget::initSprite allocates 44 bytes per rect and reparents the element.
 * Never edit a Sony sprite, the native histogram or private object fields. */
enum { FX_OPD_COLS=162, FX_OPD_CAP=8+3*FX_OPD_COLS };
#include "rects.h"
struct fx_opd_frame {
    struct fx_opd_rect rect[FX_OPD_CAP];
    unsigned count;
    uint64_t seq;
};
typedef struct {
    struct fx_opd_frame next,current;
    uint64_t layer,receipt,last_pass_ms;
    int requested,detached,renew,monitor,unbound,retain,restore;
    uint64_t presented,drawn_seq;
    uint16_t *pixels,width,height;
    _Alignas(16) unsigned char sprite[512];
    uintptr_t host;
    unsigned attaches,submits;
} CanvasSlot;
static CanvasSlot slots[2];
static pthread_mutex_t fx_opd_lock=PTHREAD_MUTEX_INITIALIZER;
static struct {
    void (*ctor)(void *);
    void (*init)(void *,void *,uint16_t);
    void (*count)(void *,uint16_t);
    void (*pos)(void *,uint16_t,const float *);
    void (*size)(void *,uint16_t,float,float);
    void (*color)(void *,uint16_t,const uint8_t *);
    void (*visible)(void *,_Bool);
    void *(*system)(void);
    void (*notify)(void *);
    void (*update)(void *);
    int ready;
} fx_opd_api;

static void *fx_opd_symbol(const char *name)
{
    void *p=dlsym(RTLD_DEFAULT,name);
#ifdef __aarch64__
    Dl_info info;
    if(!p || !dladdr(p,&info) || !info.dli_fname) return NULL;
    const char *base=strrchr(info.dli_fname,'/');
    if(strcmp(base ? base+1 : info.dli_fname,"libObj.so")) return NULL;
#endif
    return p;
}
static void canvas_consume(void);
CANVAS_PUBLIC int pilot_canvas_is_active_v1(void);
typedef int (*CanvasHost)(int (*)(void),void (*)(void),void (*)(void *));
static CanvasHost canvas_host;
static uint64_t generation;
static int scope_x=22,scope_y=284,scope_scale=100;
CANVAS_PUBLIC PilotStatus pilot_canvas_get_geometry_v1(int *x,int *y,int *w,int *h) {
    if(!x || !y || !w || !h) return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&fx_opd_lock);
    *x=scope_x; *y=scope_y; *w=170*scope_scale/100; *h=94*scope_scale/100;
    pthread_mutex_unlock(&fx_opd_lock);
    return PILOT_STATUS_OK;
}
/* Normalized host layout; no raw touch codes. Changes apply on the next fresh sample. */
CANVAS_PUBLIC int pilot_fx30_scope_layout_v1(uint64_t handle,int x,int y,int scale) {
    if(!handle || scale<50 || scale>200 || x<0 || y<0 || x>640-170*scale/100 || y>480-94*scale/100) return 0;
    pthread_mutex_lock(&fx_opd_lock);
    int ok=slots[0].monitor && slots[0].layer==handle && !slots[0].detached && !slots[0].renew;
    if(ok) { scope_x=x; scope_y=y; scope_scale=scale; }
    pthread_mutex_unlock(&fx_opd_lock);
    return ok;
}

static int fx_opd_resolve(void)
{
    if(fx_opd_api.ready) return 1;
#define FX_OPD_SYM(field,name) do { \
    fx_opd_api.field=fx_opd_symbol(name); \
    if(!fx_opd_api.field) return 0; \
} while(0)
    FX_OPD_SYM(ctor,"_ZN2ux6gfxeng6SpriteC1Ev");
    FX_OPD_SYM(init,"_ZN2ux6wgtsys6Widget10initSpriteERNS_6gfxeng6SpriteEt");
    FX_OPD_SYM(count,"_ZN2ux6gfxeng6Sprite13setCurRectNumEt");
    FX_OPD_SYM(pos,"_ZN2ux6gfxeng6Sprite10setRectPosEtRKNS_4core7Vector2E");
    FX_OPD_SYM(size,"_ZN2ux6gfxeng6Sprite11setRectSizeEtff");
    FX_OPD_SYM(color,"_ZN2ux6gfxeng6Sprite12setRectColorEtRKN6stella6CColorE");
    FX_OPD_SYM(visible,"_ZN2ux6gfxeng7Element10setVisibleEb");
    FX_OPD_SYM(system,"_ZN2ux6wgtsys12WidgetSystem15sys_getInstanceEv");
    FX_OPD_SYM(notify,"_ZN2ux6wgtsys12WidgetSystem10notifyDrawEv");
    FX_OPD_SYM(update,"_ZN2ux6wgtsys12WidgetSystem11updateFrameEv");
#undef FX_OPD_SYM
    return fx_opd_api.ready=1;
}

/* Two input columns per LCD column. Only the fully opaque traces have
 * channel nibble F; ignore translucent fills. Combine identical RGB spans. */
static void fx_opd_convert(const uint16_t *pixels,struct fx_opd_frame *f)
{
    enum { X=26,Y=288 };
    f->count=0;
    f->rect[f->count++]=(struct fx_opd_rect){X-4,Y-4,170,94,{12,17,26,196}};
    for(unsigned i=0;i<=4;i++)
        f->rect[f->count++]=(struct fx_opd_rect){X,Y+i*83/4,162,1,{121,139,154,160}};
    for(unsigned x=0;x<FX_OPD_COLS;x++) {
        unsigned top[3]={84,84,84},bottom[3]={0};
        for(unsigned y=0;y<168;y++) for(unsigned dx=0;dx<2;dx++) {
            uint16_t p=pixels[(y+6)*336+6+x*2+dx];
            if((p&15)!=15) continue;
            for(unsigned c=0;c<3;c++) if(((p>>(12-4*c))&15)==15) {
                if(top[c]>y/2) top[c]=y/2;
                bottom[c]=y/2;
            }
        }
        for(unsigned c=0;c<3;c++) if(top[c]<84) {
            struct fx_opd_rect r={X+x,Y+top[c],1,bottom[c]-top[c]+2,{55,65,90,255}};
            r.rgba[c]=255;
            for(unsigned j=c+1;j<3;j++) if(top[c]==top[j] && bottom[c]==bottom[j]) {
                r.rgba[j]=255;
                top[j]=84;
            }
            f->rect[f->count++]=r;
        }
    }
}

/* All producers share the same slot pool and the same validated renderer. */
static int presenter_ready(void)
{
    return canvas_host && fx_opd_resolve() &&
        canvas_host(pilot_canvas_is_active_v1,canvas_consume,fx_opd_api.update);
}
static uint64_t reserve_slot(CanvasSlot *s,int monitor)
{
    if(s->layer || !presenter_ready()) return 0;
    if(!++generation) ++generation;
    s->monitor=monitor;
    s->presented=s->drawn_seq=s->receipt=s->last_pass_ms=0;
    s->detached=s->renew=s->retain=s->restore=0;
    return s->layer=generation;
}
#include "shared.inc"
#include "drawing.inc"
#include "labels.inc"
static uint64_t canvas_create(void)
{
    pthread_mutex_lock(&fx_opd_lock);
    uint64_t result=reserve_slot(slots,1);
    pthread_mutex_unlock(&fx_opd_lock);
    return result;
}

/* Producer lock protects layer ownership, the queued frame and feedback.
 * Never retain client pixels or make a synchronous draw call here. */
static int canvas_submit(uint64_t h,const uint16_t *pixels)
{
    pthread_mutex_lock(&fx_opd_lock);
    if(!slots[0].monitor || !h || h!=slots[0].layer || (pixels && (slots[0].detached || slots[0].renew))) {
        pthread_mutex_unlock(&fx_opd_lock);
        return 0;
    }
    if(pixels) {
        struct fx_opd_frame *f=&slots[0].next;
        fx_opd_convert(pixels,f);
        for(unsigned i=0;i<f->count;i++) {
            struct fx_opd_rect *r=f->rect+i;
            r->x=scope_x+(r->x-22)*scope_scale/100;
            r->y=scope_y+(r->y-284)*scope_scale/100;
            r->w=limit(r->w*scope_scale/100,1,640-r->x);
            r->h=limit(r->h*scope_scale/100,1,480-r->y);
        }
    }
    else {
        slots[0].next.count=0;
        slots[0].layer=0;
        slots[0].detached=slots[0].renew=0;
    }
    ++slots[0].next.seq;
    slots[0].receipt=0;
    __atomic_store_n(&slots[0].requested,1,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&fx_opd_lock);
    wake_lcd();
    return 1;
}
static int canvas_blit(uint64_t h,const uint16_t *pixels,unsigned width,unsigned height)
{
    if(!pixels || width!=336 || height!=180 || (uintptr_t)pixels%_Alignof(uint16_t)) return 0;
    return canvas_submit(h,pixels);
}
static int canvas_destroy(uint64_t h) { return canvas_submit(h,NULL); }
static uint64_t canvas_tick(uint64_t h)
{
    pthread_mutex_lock(&fx_opd_lock);
    uint64_t t=(!slots[0].monitor || !h || h!=slots[0].layer || slots[0].detached) ? 0 : slots[0].renew ? FX_CANVAS_RENEW : slots[0].receipt;
    pthread_mutex_unlock(&fx_opd_lock);
    return t;
}
CANVAS_PUBLIC const FxCanvasMonitor *pilot_fx30_canvas_monitor_v1(void)
{
    static const FxCanvasMonitor api={FX_CANVAS_ABI,canvas_create,canvas_blit,canvas_destroy,canvas_tick};
    return canvas_host ? &api : NULL;
}
CANVAS_PUBLIC int pilot_canvas_is_active_v1(void)
{
    return __atomic_load_n(&scheduled,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&slots[0].requested,__ATOMIC_ACQUIRE) ||
        __atomic_load_n(&slots[1].requested,__ATOMIC_ACQUIRE);
}
/* libObj 6.01 parent getter masks the two tag bits at +24; initSprite
 * attaches to the widget's embedded node at +0x100. Only inspect OUR node.
 * A reused widget address alone does not imply that we are still attached. */
static uintptr_t fx_opd_parent(const unsigned char *sprite)
{
    uintptr_t parent;
    memcpy(&parent,sprite+24,sizeof parent);
    return parent & ~(uintptr_t)3;
}
static void slot_apply(CanvasSlot *s,void *widget)
{
    unsigned char *sprite=s->sprite;
    uintptr_t parent=fx_opd_parent(sprite);
    /* Only the validated presenter may attach. The frame callback MUST
     * NOT dereference an old widget, even if its address is unchanged. */
    int rebind=widget && (s->unbound || (uintptr_t)widget!=s->host || parent!=s->host+0x100);
    uint64_t ms=boot_ms();
    pthread_mutex_lock(&fx_opd_lock);
    /* Never replay an old metering sample after detach or a long LCD gap.
     * Wait for a validated presenter, then request a fresh producer lease. */
    int gap=s->last_pass_ms && ms && (ms<s->last_pass_ms || ms-s->last_pass_ms>2000);
    int lost=s->host && !s->unbound && (rebind || parent!=s->host+0x100);
    /* Only explicit LCD-space drawings can outlive a host. Keep their packed
     * rectangles and lease, never the old widget or a producer callback.
     * A frame can suspend, but only a validated LCD presenter may resume. */
    int replay=0;
    if(s->retain && s->layer && s->next.count && (gap || lost || s->restore)) {
        if(!widget) {
            int hide=!s->restore && s->host && parent==s->host+0x100;
            s->restore=1;
            pthread_mutex_unlock(&fx_opd_lock);
            if(hide) fx_opd_api.visible(sprite,0);
            return;
        }
        replay=1;
        s->restore=0;
    } else if(s->layer && (gap || (lost && (s->monitor || s->presented==s->layer)))) {
        if(s->monitor) s->detached=1;
        else {
            /* Retire the lease, not the process-lifetime Sprite. A new
             * producer must wait for the next validated LCD presenter. */
            free(s->pixels); s->pixels=NULL; s->layer=0;
            s->next.count=0; ++s->next.seq; s->unbound=1;
        }
    }
    if(!widget && (!s->host || parent!=s->host+0x100 || (s->unbound && s->layer))) {
        pthread_mutex_unlock(&fx_opd_lock);
        return;
    }
    uint64_t recovering=widget && s->detached ? s->layer : 0;
    if(s->layer && ms) s->last_pass_ms=ms;
    if(s->detached || s->renew) {
        s->next.count=0;
        ++s->next.seq;
    }
    int changed=replay || s->current.seq!=s->next.seq;
    if(changed) s->current=s->next;
    if(!s->layer || (!s->monitor && !s->current.count)) __atomic_store_n(&s->requested,0,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&fx_opd_lock);
    const struct fx_opd_frame *f=&s->current;
    if(rebind && (f->count || recovering)) {
        if(!s->host) fx_opd_api.ctor(sprite);
        fx_opd_api.init(widget,sprite,FX_OPD_CAP);
        s->host=(uintptr_t)widget;
        if(fx_opd_parent(sprite)!=s->host+0x100) {
            canvas_trace("FX30_CANVAS_ERR stage=parent");
            return;
        }
        s->unbound=0; ++s->attaches;
    }
    if(!f->count) {
        if(s->host && fx_opd_parent(sprite)==s->host+0x100) {
            fx_opd_api.count(sprite,0);
            fx_opd_api.visible(sprite,0);
            if(recovering) {
                pthread_mutex_lock(&fx_opd_lock);
                if(s->layer==recovering) { s->detached=0; s->renew=1; }
                pthread_mutex_unlock(&fx_opd_lock);
            }
        }
        return;
    }
    if(changed || rebind) {
        fx_opd_api.count(sprite,0);
        for(unsigned i=0;i<f->count;i++) {
            const struct fx_opd_rect *r=&f->rect[i];
            float xy[2]={r->x,r->y};
            fx_opd_api.pos(sprite,i,xy);
            fx_opd_api.size(sprite,i,r->w,r->h);
            fx_opd_api.color(sprite,i,r->rgba);
        }
        ++s->submits;
        if(s->submits<=3 || !(s->submits%240) || (rebind && s->attaches<=12)) {
            char msg[128];
            snprintf(msg,sizeof msg,"FX30_CANVAS_LCD submit seq=%llu rects=%u binds=%u via=%s",
                     (unsigned long long)f->seq,f->count,s->attaches,widget ? "LCD" : "frame");
            canvas_trace(msg);
        }
    }
    fx_opd_api.count(sprite,f->count);
    fx_opd_api.visible(sprite,1);
    pthread_mutex_lock(&fx_opd_lock);
    if(s->layer && f->seq==s->next.seq) {
        s->presented=s->layer;
        s->drawn_seq=f->seq;
    }
    if(s->monitor && s->layer && f->seq==s->next.seq) {
        static uint64_t serial;
        if(++serial==FX_CANVAS_RENEW) serial=1;
        s->receipt=serial;
    }
    pthread_mutex_unlock(&fx_opd_lock);
}
static void apply_all(void *widget)
{
    ++in_presenter;
    expire_labels();
    if(__atomic_load_n(&scheduled,__ATOMIC_ACQUIRE)) drain_task();
    for(unsigned i=0;i<2;i++) if(__atomic_load_n(&slots[i].requested,__ATOMIC_ACQUIRE))
        slot_apply(slots+i,widget);
    --in_presenter;
}
/* Both entry points run under MenuUI's render lock. Only its validated
 * LCD presenter is allowed to attach; frame updates cannot reparent. */
static void canvas_consume(void)
{
    if(pilot_canvas_is_active_v1()) apply_all(NULL);
}
CANVAS_PUBLIC PilotStatus pilot_canvas_attach_v2(void *widget,int is_evf)
{
    if(!widget || is_evf || !pilot_canvas_is_active_v1()) return PILOT_STATUS_DISABLED;
    apply_all(widget);
    return PILOT_STATUS_OK;
}
CANVAS_PUBLIC PilotStatus pilot_module_init(const PilotApi *api)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api)
        return PILOT_STATUS_INVALID_ARGUMENT;
    canvas_host=dlsym(RTLD_DEFAULT,"pilot_fx30_canvas_host_v1");
    if(!canvas_host) return PILOT_STATUS_DISABLED;
    canvas_log=api->log;
#ifdef PILOT_LCDCAL_EMBED
    extern PilotStatus fx_lcdcal_init(const PilotApi *);
    /* A failed preview registration must not disable Monitor or Grid. */
    if(fx_lcdcal_init(api)!=PILOT_STATUS_OK) canvas_trace("FX30_LCDCAL registration failed");
#endif
    return PILOT_STATUS_OK;
}
