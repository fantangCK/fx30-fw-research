#include <assert.h>
#include "../sigma_ui/pilot_sigma_ui.c"
static int releases,entered,left,selected,draws,paused;
static PilotStatus create(uint64_t *out) { *out=1; return PILOT_STATUS_OK; }
static PilotStatus destroy(uint64_t h) { assert(h==1); releases++; return PILOT_STATUS_OK; }
static PilotStatus draw(uint64_t h,const PilotCanvasLayerFrame *f,PilotCanvasLayerDrawFn fn,void *user) {
    uint16_t p=0; assert(h==1 && f->width==640); fn(&p,1,1,user); assert(p==0x122e); ++draws; return PILOT_STATUS_OK;
}
const PilotSharedCanvas *pilot_shared_canvas_v1(void) {
    static const PilotSharedCanvas api={.create=create,.destroy=destroy,.draw=draw}; return &api;
}
void pilot_grid_view_v1(Rect r,uint64_t g,int hide) { assert(g && r.w==640); paused=hide; }
int pilot_fx30_menu_snapshot_v1(unsigned i,int opt,FxMenuRow *r) {
    if(i>=12 || opt>=2) return 0;
    *r=(FxMenuRow){.label="Test",.options=2,.registered=1}; return 1;
}
static void fill(const SigmaUiDrawCtx *c,int x,int y,int w,int h,uint32_t p) {
    if(!x && !y) c->fb[0]=p;
    assert(w>0 && h>0);
}
static void frame(const SigmaUiDrawCtx *c,int x,int y,int w,int h,int n,uint32_t p) { (void)n; fill(c,x,y,w,h,p); }
static void text(const SigmaUiDrawCtx *c,int x,int y,const char *s,int f,uint32_t p) { (void)c;(void)x;(void)y;(void)f;(void)p;assert(s); }
static void line(const SigmaUiDrawCtx *c,int x,int y,int w,uint32_t p) { fill(c,x,y,w,1,p); }
static int measure(const char *s,int n) { return strlen(s)*n; }
static void render(const SigmaUiDrawCtx *c,const SigmaUiDrawOps *d,void *u) { assert(c && d && !u); }
static void enter(uint32_t uid) { assert(uid==123); ++entered; }
static void leave(void) { ++left; }
static void activate_row(int i) { assert(i==0); ++selected; }
static int snap(SigmaPbView *v,int force,int z) { assert(force && !z); v->count=1; return 1; }
static int event(int key,int delta) {
    return pilot_fx30_sigma_event_v1((InputFocus){.epoch=epoch,.sigma=1},&(SigmaUiEvent){.struct_size=sizeof(SigmaUiEvent),.action=key,.delta=delta});
}
int main(void) {
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION};
    assert(!pilot_module_init(&api));
    SigmaUiDrawOps draw_ops={sizeof draw_ops,fill,frame,line,text,measure};
    SigmaUiPageV2 custom={.struct_size=sizeof custom,.id="demo",.on_render=render};
    assert(sigma_ui_register_page(&custom) && !sigma_ui_register_page(NULL));
    Rect v={0,60,640,360}; static uint32_t fb[640*480];
    assert(!pilot_fx30_sigma_open_v1(v,1,0,0,NULL));
    assert(pilot_fx30_sigma_open_v1(v,1,0,0,&draw_ops) && paused);
    assert(event(SIGMA_UI_ACT_DIAL_NAV,10) && pilot_fx30_sigma_render_v1(1,fb,640*480) && offset==2);
    assert(!event(99,0) && event(SIGMA_UI_ACT_OK,0) && owner==10);
    assert(event(SIGMA_UI_ACT_BACK,0) && focus==10);
    assert(event(SIGMA_UI_ACT_DIAL_NAV,2) && event(SIGMA_UI_ACT_OK,0) && page);
    assert(pilot_fx30_sigma_render_v1(1,fb,640*480) && draws==2);
    assert(event(SIGMA_UI_ACT_MENU,0) && !paused && releases==1 && !sigma_ui_is_open());
    assert(!pilot_fx30_sigma_open_v1(v,1,123,0,&draw_ops));
    assert(pilot_fx30_sigma_open_v1(v,2,123,0,&draw_ops) && !event(SIGMA_UI_ACT_OK,0));
    SigmaPbTool t={sizeof t,"share","Share",enter,leave,snap,activate_row};
    const SigmaPbHost *pb_host=sigma_pb_host();
    assert(pb_host && !pb_host->add(&t) && pb_host->add(&t));
    assert(!pb_host->toggle(&t) && entered==1 && pilot_fx30_sigma_render_v1(2,fb,640*480));
    assert(event(SIGMA_UI_ACT_OK,0) && selected==1);
    pb_host->remove(&t); assert(left==1 && pb_host->toggle(&t));
    sigma_ui_close(); assert(!paused && left==1 && releases==2);
    puts("OK: Sigma pages, focus, scroll, playback registration and teardown");
}
