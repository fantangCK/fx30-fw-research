#include <assert.h>
#include <stdio.h>
#include "../monitor/pilot_monitor.c"
static const char *message;
PilotStatus pilot_ui_text_show_v1(const char *text,uint32_t ms)
{
    assert(ms==2000);
    message=text;
    return PILOT_STATUS_OK;
}
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *opts,size_t count)
{
    assert(!strcmp(name,"pilot_monitor.so") && opts==options && count==COUNT);
    return PILOT_STATUS_OK;
}
static void set(int i,int v) { options[i].value=v; options[i].on_change(options+i,NULL); }
static void test_opd(void)
{
    static uint8_t grid[44*32*8];
    static uint16_t buf[PILOT_OPD_PIXELS+2];
    uint16_t *panel=buf+1;
    size_t bytes=PILOT_OPD_PIXELS*sizeof *panel;
    PilotMonitorOpdFrameV1 f={grid,sizeof grid,44,32,UINT32_MAX};
#define SUBMIT() pilot_monitor_submit_opd_v1(&f,panel,bytes)
    memset(buf,0xa5,sizeof buf);
    set(OPD_SCOPE,1); set(OPD_SOURCE,0);
    assert(!options[OPD_SCOPE].value && !strcmp(options[OPD_SOURCE].action_text,"No OPD source"));
    assert(!SUBMIT() && !pilot_monitor_opd_source_v1());
    assert(pilot_monitor_bind_opd_v1(1));
    set(OPD_CURVE,1); assert(!options[OPD_CURVE].value && !strcmp(message,"Waiting for OPD"));
    assert(!pilot_monitor_submit_opd_v1(&f,panel,bytes-1));
    assert(!pilot_monitor_submit_opd_v1(&f,buf,SIZE_MAX));
    PilotMonitorOpdFrameV1 overlap=f; overlap.grid=(uint8_t *)panel;
    memset(panel,0,sizeof grid);
    assert(!pilot_monitor_submit_opd_v1(&overlap,panel,bytes));
    grid[sizeof grid-1]=16;
    assert(!SUBMIT() && !pilot_monitor_opd_source_v1());
    grid[sizeof grid-1]=0;
    assert(!SUBMIT() && pilot_monitor_opd_source_v1() && !panel[0]);
    set(OPD_SOURCE,0); assert(!strcmp(options[OPD_SOURCE].action_text,"OPD received"));
    set(OPD_SCOPE,1); assert(!SUBMIT());
    f.sequence=0; assert(!SUBMIT());
    f.sequence=1;
    pthread_mutex_lock(&opd_lock); assert(!SUBMIT()); pthread_mutex_unlock(&opd_lock);
    assert(SUBMIT() && panel[0]);
    assert(buf[0]==0xa5a5 && buf[PILOT_OPD_PIXELS+1]==0xa5a5);
    static uint16_t first[PILOT_OPD_PIXELS]; memcpy(first,panel,bytes);
    set(OPD_CURVE,1); f.sequence++;
    assert(SUBMIT() && memcmp(first,panel,bytes));
    f.sequence--; assert(!SUBMIT());
    f.sequence=3; f.cols=48; f.rows=26; f.bytes=48*26*8;
    assert(!SUBMIT());
    f.cols=44; f.rows=32; f.bytes=sizeof grid;
    assert(SUBMIT());
    for(int mode=2;mode<=4;mode++) {
        set(OPD_SCOPE,mode); f.sequence++; assert(SUBMIT());
    }
    set(OPD_SCOPE,5); f.sequence++; assert(!SUBMIT());
    assert(!pilot_monitor_bind_opd_v1(0) && !pilot_monitor_opd_source_v1());
    assert(!options[OPD_CURVE].value && !SUBMIT());
#undef SUBMIT
}

int main(void)
{
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api};
    assert(pilot_module_init(NULL)==PILOT_STATUS_INVALID_ARGUMENT);
    assert(pilot_module_init(&api)==PILOT_STATUS_OK);
    assert(COUNT==3 && !strcmp(options[0].label,"OPD Scope") &&
           !strcmp(options[1].label,"OPD Curve") && !strcmp(options[2].label,"OPD Source"));
    test_opd();
    puts("OK: standalone OPD monitor, provider gating and panel lifecycle");
}
