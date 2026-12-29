#define _GNU_SOURCE
#define main old_lcd_test
#include "test_menu_opd.c"
#undef main
#include "../pilot_canvas/shared.h"
static void fill(uint16_t *buf,uint16_t w,uint16_t h,void *user) {
    assert(w==12 && h==10 && !buf[0]);
    buf[0]=*(uint16_t *)user;
}
static void mark(void *p) { ++*(int *)p; }
static void *present(void *arg) {
    (void)arg;
    while(!__atomic_load_n(&scheduled,__ATOMIC_ACQUIRE)) sched_yield();
    fx_canvas_frame(get_ws());
    return NULL;
}
int main(void) {
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api};
    assert(pilot_module_init(&api)==PILOT_STATUS_OK);
    g_lv_ui_available=1;
    const PilotSharedCanvas *c=pilot_shared_canvas();
    PilotSharedCanvasExtFn ext=dlsym(RTLD_DEFAULT,"pilot_shared_canvas_ext_v1");
    assert(c && ext && ext()->struct_size==sizeof(PilotSharedCanvasExt));
    PilotCanvasLayer a,b,z;
    PilotCanvasLayerFrame f={1,2,12,10,255};
    uint16_t buf[120]={0xf00f};
    for(int i=0;i<100;i++) {
        assert(!c->create(&a) && !c->create(&b) && c->create(&z)!=0);
        assert(a && b && a!=b && c->blit(a,&f,buf,11));
        assert(!c->draw(a,&f,fill,buf));
        buf[119]=0x0f0f;
        assert(!ext()->blit_rect(a,&f,buf,12,11,9,1,1));
        f.x=639; assert(c->blit(a,&f,buf,12)); f.x=1;
        assert(!c->clear(b) && !c->destroy(b) && c->destroy(b));
        assert(!c->destroy(a) && c->blit(a,&f,buf,12));
    }
    assert(!c->create(&a) && !c->blit(a,&f,buf,12));
    memset(buf,0,sizeof buf);
    int lcd=0;
    pilot_canvas_attach_v2(&lcd,0);
    assert(visible && shown==2 && colors==3);
    int other=0;
    pilot_canvas_attach_v2(&other,0);
    assert(!visible && c->blit(a,&f,buf,12)==PILOT_STATUS_NOT_FOUND);
    buf[0]=0xffff;
    assert(!c->create(&b) && !c->blit(b,&f,buf,12));
    pilot_canvas_attach_v2(&other,0);
    assert(visible && ctor==1 && binds==2);
    assert(!c->destroy(b)); fx_canvas_frame(get_ws()); assert(!visible);
    /* Grid opts in. A frame callback must never bind to a stale widget. */
    int (*retain)(uint64_t,int)=dlsym(RTLD_DEFAULT,"pilot_fx30_canvas_static_v1");
    assert(retain && !retain(b,1));
    assert(!c->create(&a) && retain(a,1));
    buf[0]=0xf008; buf[119]=0x0fff;
    assert(!c->blit(a,&f,buf,12));
    pilot_canvas_attach_v2(&other,0);
    CanvasSlot *slot=shared_slot(a);
    assert(slot && visible && shown==2);
    struct fx_opd_frame saved=slot->current;
    int original=binds;
    set_parent(instance,NULL); fx_canvas_frame(get_ws());
    assert(binds==original && pilot_canvas_is_active_v1() && shared_slot(a)==slot);
    pilot_canvas_attach_v2(&lcd,1); assert(binds==original);
    pilot_canvas_attach_v2(&lcd,0);
    assert(visible && shown==2 && binds==original+1 && ctor==1);
    assert(!memcmp(&saved,&slot->current,sizeof saved));
    unsigned submits=slot->submits;
    for(int i=0;i<10;i++) fx_canvas_frame(get_ws());
    assert(slot->submits==submits);
    slot->last_pass_ms=UINT64_MAX;
    fx_canvas_frame(get_ws()); fx_canvas_frame(get_ws());
    assert(!visible && slot->submits==submits && pilot_canvas_is_active_v1());
    pilot_canvas_attach_v2(&lcd,0);
    assert(visible && slot->submits==submits+1 && binds==original+1);
    pilot_canvas_attach_v2(&other,0);
    assert(visible && binds==original+2 && !memcmp(&saved,&slot->current,sizeof saved));
    assert(!c->destroy(a)); pilot_canvas_attach_v2(&other,0);
    assert(!visible && !pilot_canvas_is_active_v1());
    assert(!c->create(&b) && !c->blit(b,&f,buf,12));
    pilot_canvas_attach_v2(&other,0); pilot_canvas_attach_v2(&lcd,0);
    assert(!shared_slot(b)); /* no persistence inherited by another producer */
    puts("OK: static LCD restore, no stale binds, frame replay or lease leaks");
    PilotStatus (*run)(PilotCanvasUiFn,void *)=dlsym(RTLD_DEFAULT,"pilot_canvas_run_on_ui_v1");
    assert(run && run(mark,&lcd)!=PILOT_STATUS_OK && !lcd);
    fx_canvas_frame(get_ws()); assert(!lcd);
    pthread_t thread;
    assert(!pthread_create(&thread,NULL,present,NULL));
    assert(run(mark,&lcd)==PILOT_STATUS_OK && lcd==1);
    assert(!pthread_join(thread,NULL));
    PilotCanvas *d=pilot_canvas_create(100,80,PILOT_CANVAS_BACKEND_RECT);
    assert(d && !pilot_canvas_probe());
    pilot_canvas_begin_batch_v1(d);
    pilot_canvas_clear(d,0);
    pilot_canvas_fill_rect(d,-8,2,10,10,0xffff0000,0);
    pilot_canvas_line(d,0,1,10,11,0xff00ff00,1,0);
    int16_t points[]={0,25,100};
    PilotChartDesc chart={.ys=points,.count=3,.y_max=100,.line_color=0xffeeeeee,.line_thickness=1};
    assert(!pilot_chart_draw(d,&chart));
    pilot_canvas_draw_osd_text_v1(d,10,8,2,0xffffffff,0,"FX30");
    pilot_canvas_end_batch_v1(d);
    assert(!pilot_canvas_commit(d));
    pilot_canvas_destroy(d);
    assert(pilot_canvas_commit(d)==PILOT_STATUS_NOT_FOUND);
    assert(!pilot_canvas_overlay_set_rgba4444(buf,12,10,0,0,24,20,255));
    assert(!pilot_canvas_overlay_clear());
    assert(!pilot_canvas_text_set("focal",0,0,120,18,"35mm",0));
    assert(!pilot_canvas_text_set("focus",120,0,120,18,"1.2m",1));
    labels[1].until=1; expire_labels();
    assert(*labels[0].tag && !*labels[1].tag && !pilot_canvas_text_clear("focal"));
    assert(!label_canvas && !pilot_canvas_text_clear_all());
    puts("OK: shared layer ABI, capacity, 100 cycles, dirty rect, lifetime and timeout");
}
