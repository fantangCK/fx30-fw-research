/* Exercise the Canvas LCD renderer with real Monitor panels and a mock
 * libObj. No camera addresses, CP reader, or native display required. */
#include <assert.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include "../monitor/opd_panel.h"
static int g_lv_ui_available;
static pthread_mutex_t g_lv_render_lock=PTHREAD_MUTEX_INITIALIZER;
#include "../../tools/menu_canvas_host.inc"
#include "../pilot_canvas/pilot_canvas.c"
static int ctor,binds,calls,colors,white,shown,visible,notified,updates;
static void set_parent(void *s,void *w) {
    uintptr_t parent=w ? ((uintptr_t)w+0x100)|3u : 0;
    memcpy((unsigned char *)s+24,&parent,sizeof parent);
}
void set_vis(void *s,_Bool v) __asm__("_ZN2ux6gfxeng7Element10setVisibleEb");
void set_vis(void *s,_Bool v) { assert(s);visible=v; }
void *get_ws(void) __asm__("_ZN2ux6wgtsys12WidgetSystem15sys_getInstanceEv");
void *get_ws(void) { return &notified; }
void notify(void *ws) __asm__("_ZN2ux6wgtsys12WidgetSystem10notifyDrawEv");
void notify(void *ws) { assert(ws==&notified);++notified; }
void update(void *ws) __asm__("_ZN2ux6wgtsys12WidgetSystem11updateFrameEv");
void update(void *ws) { assert(ws==&notified);++updates; }
static void *instance;
void construct(void *s) __asm__("_ZN2ux6gfxeng6SpriteC1Ev");
void construct(void *s) { assert(!ctor++); instance=s; }
void attach(void *w,void *s,uint16_t n) __asm__("_ZN2ux6wgtsys6Widget10initSpriteERNS_6gfxeng6SpriteEt");
void attach(void *w,void *s,uint16_t n) { assert(w && s==instance && n==FX_OPD_CAP); ++binds;set_parent(s,w); }
void count(void *s,uint16_t n) __asm__("_ZN2ux6gfxeng6Sprite13setCurRectNumEt");
void count(void *s,uint16_t n) { assert(s==instance && n<=FX_OPD_CAP); shown=n; }
void pos(void *s,uint16_t i,const float *p) __asm__("_ZN2ux6gfxeng6Sprite10setRectPosEtRKNS_4core7Vector2E");
void pos(void *s,uint16_t i,const float *p) { assert(s==instance && i<FX_OPD_CAP && p[0]>=0 && p[0]<640 && p[1]>=0 && p[1]<480); ++calls; }
void size_rect(void *s,uint16_t i,float w,float h) __asm__("_ZN2ux6gfxeng6Sprite11setRectSizeEtff");
void size_rect(void *s,uint16_t i,float w,float h) { assert(s==instance && i<FX_OPD_CAP && w>0 && h>0); }
void color(void *s,uint16_t i,const uint8_t *p) __asm__("_ZN2ux6gfxeng6Sprite12setRectColorEtRKN6stella6CColorE");
void color(void *s,uint16_t i,const uint8_t *p) {
    assert(s==instance && i<FX_OPD_CAP && p[3]>0);
    if(p[3]==255) {
        int mask=(p[0]==255)+2*(p[1]==255)+4*(p[2]==255);
        colors|=mask;
        if(mask==7) ++white;
    }
}
int main(void) {
    static uint16_t panel[PILOT_OPD_PIXELS];
    int a,b;
    PilotMeterScope scope={.cols=44,.rows=30};
    for(unsigned c=0;c<4;c++) for(unsigned x=0;x<44;x++) {
        scope.profile[c][x]=(x*3+40*c)%256;
        if(c<3 && x<32) scope.hist[c][x]=1+c*20+x;
    }
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api};
    assert(pilot_module_init(&api)==PILOT_STATUS_OK);
    const FxCanvasMonitor *c=pilot_fx30_canvas_monitor_v1();
    assert(c && c->abi==FX_CANVAS_ABI && !c->create());
    g_lv_ui_available=1;
    uint64_t h=c->create();
    assert(h && !c->create());
    assert(!c->blit(h,NULL,1,0) && !c->blit(h,panel,335,180));
    assert(!pilot_canvas_is_active_v1());
    for(unsigned m=OPD_LUMA;m<=OPD_HIST;m++) {
        opd_panel(&scope,m,panel);
        assert(c->blit(h,panel,336,180));
        memset(panel,0,sizeof panel);
        assert(pilot_canvas_is_active_v1());
        assert(!c->tick(h));
        pilot_canvas_attach_v2(&a,1);
        assert(!c->tick(h));
        colors=white=calls=0;
        pilot_canvas_attach_v2(&a,0);
        assert(colors==7 && (m==OPD_LUMA ? white>100 : white<100));
        assert(shown>100 && calls==shown && binds==1);
        visible=shown=0;
        pilot_canvas_attach_v2(&a,0);
        assert(visible && calls==shown && binds==1);
    }
    assert(notified==4 && c->tick(h));
    pilot_canvas_attach_v2(&b,0);
    assert(binds==2 && ctor==1 && !visible && c->tick(h)==FX_CANVAS_RENEW);
    assert(c->destroy(h));
    uint64_t stale=h; h=c->create();
    assert(h && h!=stale && !c->destroy(stale) && !c->tick(stale));
    assert(!c->blit(stale,panel,336,180));
    opd_panel(&scope,OPD_LUMA,panel);
    assert(c->blit(h,panel,336,180));
    pilot_canvas_attach_v2(&b,0);
    assert(shown>100 && visible && c->tick(h));
    set_parent(instance,NULL);
    fx_canvas_frame(get_ws());
    assert(updates==1 && binds==2 && !c->tick(h));
    pilot_canvas_attach_v2(&b,0);
    assert(binds==3 && !visible && c->tick(h)==FX_CANVAS_RENEW);
    assert(c->destroy(h)); h=c->create();
    assert(c->blit(h,panel,336,180));
    fx_canvas_frame(get_ws());
    assert(updates==2 && shown==168 && visible && c->tick(h));
    slots[0].last_pass_ms=UINT64_MAX; /* discontinuity: require a validated presenter */
    fx_canvas_frame(get_ws());
    assert(!visible && !c->tick(h) && !c->blit(h,panel,336,180));
    pilot_canvas_attach_v2(&b,0);
    assert(!visible && c->tick(h)==FX_CANVAS_RENEW);
    assert(c->destroy(h)); h=c->create();
    assert(c->blit(h,panel,336,180));
    fx_canvas_frame(get_ws());
    assert(visible && c->destroy(h) && pilot_canvas_is_active_v1());
    pilot_canvas_attach_v2(&b,0);
    assert(!shown && !visible && !pilot_canvas_is_active_v1());
    assert(!c->destroy(h) && !pilot_canvas_is_active_v1());
    h=c->create();
    assert(!pilot_fx30_scope_layout_v1(stale,0,0,200));
    assert(!pilot_fx30_scope_layout_v1(h,301,0,200));
    assert(pilot_fx30_scope_layout_v1(h,300,292,200) && c->blit(h,panel,336,180));
    fx_canvas_frame(get_ws());
    assert(slots[0].current.rect[0].x==300 && slots[0].current.rect[0].w==340);
    assert(c->destroy(h));
    puts("FX30 Canvas LCD presenter OK");
    return 0;
}
