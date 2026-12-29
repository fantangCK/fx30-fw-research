/* FX30 6.01 only. Keep one process-lifetime native Sprite, not a pointer to
 * Monitor's frame. libObj Sprite::Sprite initializes through byte 219;
 * Widget::initSprite allocates 44 bytes per rect and reparents the element.
 * Never edit a Sony sprite, the native histogram or private object fields. */
enum { FX_OPD_COLS=162, FX_OPD_CAP=8+3*FX_OPD_COLS };
struct fx_opd_rect { uint16_t x,y,w,h; uint8_t rgba[4]; };
struct fx_opd_frame {
    struct fx_opd_rect rect[FX_OPD_CAP];
    unsigned count;
    uint64_t seq;
};
static struct fx_opd_frame fx_opd_next,fx_opd_current;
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
static void fx_opd_frame(void *ws);
static uint64_t fx_opd_tick;
static int fx_opd_requested;
/* The monitor may sample only when the LCD has consumed a frame. */
__attribute__((visibility("default")))
uint64_t pilot_fx30_opd_tick_v1(void)
{
    return __atomic_load_n(&fx_opd_tick,__ATOMIC_ACQUIRE);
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
#ifdef __aarch64__
    /* FX30 6.01 stock appFw.so JUMP_SLOT, not another model's Canvas GOT.
     * Install once on explicit use, with the SDK's exact preimage guard.
     * A foreign slot is never replaced; the LCD presenter still works. */
    uintptr_t slot=g_appfw_base+0x47d0eb8u,cur=0;
    int hooked=g_appfw_base && g_api && g_api->memory_read && g_api->memory_patch &&
        g_api->memory_read(slot,&cur,sizeof cur)==PILOT_STATUS_OK &&
        cur==(uintptr_t)fx_opd_api.update &&
        patch_got_ptr(slot,cur,(uintptr_t)fx_opd_frame)==PILOT_STATUS_OK;
    ui_log(hooked ? "FX30_OPD_FRAME update=1" : "FX30_OPD_FRAME presenter only");
#else
    (void)fx_opd_frame;
#endif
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

__attribute__((visibility("default")))
int pilot_fx30_opd_panel_v1(const uint16_t *pixels,unsigned width,unsigned height)
{
    if(pixels ? (!g_lv_ui_available || width!=336 || height!=180 ||
                 (uintptr_t)pixels%_Alignof(uint16_t)) : (width || height)) return 0;
    pthread_mutex_lock(&fx_opd_lock);
    if(pixels && !fx_opd_resolve()) {
        pthread_mutex_unlock(&fx_opd_lock);
        ui_log("FX30_OPD_ERR stage=libObj_symbols");
        return 0;
    }
    if(pixels) fx_opd_convert(pixels,&fx_opd_next);
    else fx_opd_next.count=0;
    ++fx_opd_next.seq;
    int notify=fx_opd_api.ready;
    __atomic_store_n(&fx_opd_requested,notify,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&fx_opd_lock);
    /* Asynchronous invalidation only. Never call drawFramebuffer or use a
     * cached presenter from the sampler thread. */
    if(notify) {
        void *ws=fx_opd_api.system();
        if(ws) fx_opd_api.notify(ws);
    }
    return 1;
}

/* Called under g_lv_render_lock only. Keep one last pass for Off. No
 * native call under the producer lock, no allocation on repeated frames. */
static int fx_opd_pending(void)
{
    pthread_mutex_lock(&fx_opd_lock);
    int active=fx_opd_next.count || fx_opd_current.count;
    pthread_mutex_unlock(&fx_opd_lock);
    return active;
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
static void fx_opd_apply(void *widget)
{
    static _Alignas(16) unsigned char sprite[512];
    static uintptr_t host;
    static unsigned attaches,submits;
    uintptr_t parent=fx_opd_parent(sprite);
    /* Only the validated presenter may attach. The frame callback MUST
     * NOT dereference an old widget, even if its address is unchanged. */
    int rebind=widget && ((uintptr_t)widget!=host || parent!=host+0x100);
    if(!widget && (!host || parent!=host+0x100)) return;
    pthread_mutex_lock(&fx_opd_lock);
    int changed=fx_opd_current.seq!=fx_opd_next.seq;
    if(changed) fx_opd_current=fx_opd_next;
    if(!fx_opd_current.count) __atomic_store_n(&fx_opd_requested,0,__ATOMIC_RELEASE);
    pthread_mutex_unlock(&fx_opd_lock);
    const struct fx_opd_frame *f=&fx_opd_current;
    if(!f->count) {
        if(host && parent==host+0x100) {
            fx_opd_api.count(sprite,0);
            fx_opd_api.visible(sprite,0);
        }
        ui_log("FX30_OPD_LCD clear");
        return;
    }
    if(rebind) {
        if(!host) fx_opd_api.ctor(sprite);
        fx_opd_api.init(widget,sprite,FX_OPD_CAP);
        host=(uintptr_t)widget;
        if(fx_opd_parent(sprite)!=host+0x100) {
            ui_log("FX30_OPD_ERR stage=parent");
            return;
        }
        ++attaches;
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
        ++submits;
        if(submits<=3 || !(submits%240) || (rebind && attaches<=12)) {
            char msg[128];
            snprintf(msg,sizeof msg,"FX30_OPD_LCD submit seq=%llu rects=%u binds=%u via=%s",
                     (unsigned long long)f->seq,f->count,attaches,widget ? "LCD" : "frame");
            ui_log(msg);
        }
    }
    fx_opd_api.count(sprite,f->count);
    fx_opd_api.visible(sprite,1);
    __atomic_add_fetch(&fx_opd_tick,1,__ATOMIC_RELEASE);
}
static void fx_opd_frame(void *ws)
{
    if(__atomic_load_n(&fx_opd_requested,__ATOMIC_ACQUIRE) &&
       !pthread_mutex_trylock(&g_lv_render_lock)) {
        fx_opd_apply(NULL);
        pthread_mutex_unlock(&g_lv_render_lock);
    }
    fx_opd_api.update(ws);
}
