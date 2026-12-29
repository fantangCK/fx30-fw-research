/* End-to-end: actual Monitor, Canvas and MenuUI bridge, mocked CP + libObj. */
#define _GNU_SOURCE
#define TEST_NO_PANEL
#define main monitor_fixture_main
#include "test_monitor.c"
#undef main
#define main canvas_fixture_main
#define pilot_module_init test_canvas_init
#define pilot_module_model_fx30 test_canvas_model
#include "test_menu_opd.c"
#undef pilot_module_model_fx30
#undef pilot_module_init
#undef main

static void wait_for_refresh(uint64_t old_layer)
{
    for(unsigned n=0;n<100;n++) {
        struct timespec delay={0,10000000};
        nanosleep(&delay,NULL);
        pthread_mutex_lock(&opd_delivery);
        int ready=opd_layer && opd_layer!=old_layer && live.frames && snapshot.valid;
        pthread_mutex_unlock(&opd_delivery);
        if(ready) return;
    }
    assert(0 && "no fresh sample after rebind");
}
int main(void)
{
    static const PilotCpMemApi cp={.struct_size=sizeof cp,.read=mock_read};
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api,
                  .feature_flags=PILOT_FEATURE_CP_MEMORY,.cp_mem=&cp};
    assert(test_canvas_init(&api)==PILOT_STATUS_OK);
    assert(pilot_module_init(&api)==PILOT_STATUS_OK);
    g_lv_ui_available=1;
    for(unsigned i=0;i<44*30*4;i++) {
        unsigned v=(i*11+103)%4096;
        sample[i*2]=v; sample[i*2+1]=v>>8;
    }
    int lcd,other;
    set(OPD_SOURCE,0);
    for(int curve=0;curve<2;curve++) {
        set(OPD_CURVE,curve);
        for(int mode=1;mode<=4;mode++) {
            set(OPD_SCOPE,mode);
            pthread_mutex_lock(&opd_delivery);
            /* Freeze recurring reads while comparing the fixed snapshot. */
            opd_live_stop();
            assert(opd_layer && !canvas->tick(opd_layer));
            PilotMeterScope scope;
            static uint16_t expected[PILOT_OPD_PIXELS];
            assert(pilot_meter_scope(sample,44*30*8,44,30,curve,&scope));
            opd_panel(&scope,mode,expected);
            assert(!memcmp(expected,opd_pixels,sizeof expected)); /* includes alpha */
            memset(opd_pixels,0,sizeof opd_pixels);
            assert(pilot_canvas_attach_v2(&lcd,0)==PILOT_STATUS_OK);
            const struct fx_opd_rect *r=&slots[0].current.rect[0];
            assert(r->x==22 && r->y==284 && r->w==170 && r->h==94);
            assert(visible && shown>6 && canvas->tick(opd_layer));
            pthread_mutex_unlock(&opd_delivery);
        }
    }
    assert(reads==10 && binds==1);
    set(OPD_SCOPE,OPD_LUMA);
    uint64_t old=opd_layer;
    pilot_canvas_attach_v2(&other,0);
    assert(!visible && canvas->tick(old)==FX_CANVAS_RENEW);
    wait_for_refresh(old);
    assert(!canvas->tick(old) && reads==20);
    fx_canvas_frame(get_ws());
    assert(visible && binds==2);
    set(OPD_SCOPE,OPD_OFF);
    fx_canvas_frame(get_ws());
    assert(!visible && !opd_layer && !pilot_canvas_is_active_v1());
    puts("OK: Monitor -> Canvas, 4 modes x 2 curves, LCD geometry, renewal and Off");
    return 0;
}
