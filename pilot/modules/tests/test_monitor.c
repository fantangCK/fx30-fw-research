#include <assert.h>
#include <stdio.h>
#include "../monitor/pilot_monitor.c"
static char message[96],logged[128];
static PilotStatus mock_log(const char *text)
{
    snprintf(logged,sizeof logged,"%s",text);
    return PILOT_STATUS_OK;
}
#ifndef TEST_NO_PANEL
static unsigned presented,cleared;
static int reject,reject_clear,visible;
static uint16_t last[PILOT_OPD_PIXELS];
static uint64_t mock_create(void) { return 17; }
static int mock_destroy(uint64_t layer)
{
    assert(layer==17);
    cleared++;
    if(reject_clear) return 0;
    visible=0;
    return 1;
}
static int mock_blit(uint64_t layer,const uint16_t *pixels,unsigned width,unsigned height)
{
    assert(layer==17 && pixels);
    assert(!pthread_mutex_trylock(&opd_lock));
    pthread_mutex_unlock(&opd_lock);
    assert(width==336 && height==180 && pixels[0]==0x678d);
    presented++;
    if(reject) return 0;
    memcpy(last,pixels,sizeof last);
    visible=1;
    return 1;
}
static FxCanvasMonitor mock_canvas={FX_CANVAS_ABI,mock_create,mock_blit,mock_destroy,NULL};
const FxCanvasMonitor *pilot_fx30_canvas_monitor_v1(void) { return &mock_canvas; }
#endif
PilotStatus pilot_ui_text_show_v1(const char *text,uint32_t ms)
{
    assert(ms==2000);
    snprintf(message,sizeof message,"%s",text);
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

static uint8_t sample[44*30*8+128];
static unsigned reads,fail_at,rebase,bad_fw,unstable;
static PilotStatus mock_read(uint64_t addr,void *dst,size_t len)
{
    assert(len<=4096);
    if(++reads==fail_at) return PILOT_STATUS_UNSUPPORTED;
    if(addr==0x7b3544 || addr==0x7b101a) {
        assert(len==16);
        const uint8_t a[]={3,40,18,208,78,242,80,18,192,235,192,0,192,242,30,18};
        const uint8_t b[]={240,181,3,175,45,233,0,15,137,176,215,248,8,192,66,240};
        memcpy(dst,addr==0x7b3544?a:b,len);
        if(bad_fw) memset(dst,0,len);
    } else if(addr==0x11ee1a8) {
        uint64_t desc[]={0x81c2fb500ULL,0x100025800ULL};
        assert(len==16); if(rebase && reads>=rebase) desc[0]+=256;
        memcpy(dst,desc,len);
    } else {
        uint64_t off=addr-0x81c2fb500ULL;
        assert(off<=sizeof sample-len);memcpy(dst,sample+off,len);
        if(unstable && reads==7) ((uint8_t *)dst)[0]^=1;
    }
    return PILOT_STATUS_OK;
}
static void test_menu_panel(void)
{
    pilot_monitor_bind_opd_v1(0);
    reads=0;
    for(size_t i=0;i<44*30*8;i+=2) sample[i]=112;
    set(OPD_SCOPE,OPD_LUMA);
    assert(reads==10 && !strcmp(options[OPD_SOURCE].action_text,"44x30 Avg 112"));
#ifdef TEST_NO_PANEL
    assert(strstr(message,"Canvas unavailable") && strstr(logged,"Canvas unavailable"));
#else
    assert(presented==1 && visible && strstr(message,"Luma") && strstr(logged,"accepted"));
    static uint16_t expected[PILOT_OPD_PIXELS];
    assert(pilot_monitor_copy_snapshot_v1(expected,sizeof expected) && !memcmp(last,expected,sizeof last));
    set(OPD_SCOPE,OPD_PARADE);
    assert(presented==2 && reads==10 && memcmp(last,expected,sizeof last));
    memcpy(expected,last,sizeof last);
    set(OPD_CURVE,METER_SLOG3);
    assert(presented==3 && reads==10 && memcmp(last,expected,sizeof last) && strstr(message,"S-Log3"));
    memcpy(expected,last,sizeof last);
    memset(sample,0,sizeof sample);
    set(OPD_SOURCE,0);
    assert(presented==4 && reads==20 && memcmp(last,expected,sizeof last) && strstr(message,"Avg 0"));
    unsigned before=cleared;
    reject=1; set(OPD_SCOPE,OPD_WAVE);
    assert(presented==5 && !visible && cleared==before+1 && strstr(message,"rejected") && strstr(logged,"rejected"));
    reject=0; set(OPD_SCOPE,OPD_WAVE);
    assert(presented==6 && visible && reads==20);
    set(OPD_SCOPE,OPD_OFF);
    assert(!visible && cleared==before+2 && reads==20 && strstr(message,"Off") && strstr(logged,"Off"));
    set(OPD_SOURCE,0);
    assert(!visible && presented==6 && reads==30);
    set(OPD_SCOPE,OPD_HIST);
    assert(visible && presented==7 && reads==30);
    fail_at=35; set(OPD_SOURCE,0);
    assert(!visible && !pilot_monitor_opd_source_v1() && !options[OPD_SCOPE].value);
    assert(reads==35 && strstr(message,"read failed") && strstr(logged,"read failed"));
    fail_at=0; set(OPD_SCOPE,OPD_LUMA);
    assert(visible && presented==8 && reads==45);
    reject_clear=1; set(OPD_SCOPE,OPD_OFF);
    assert(visible && strstr(message,"clear failed") && strstr(logged,"clear failed"));
    reject_clear=0; set(OPD_SCOPE,OPD_OFF);
    assert(!visible && reads==45);
    mock_canvas.abi++;
    set(OPD_SCOPE,OPD_WAVE);
    assert(!visible && strstr(message,"version mismatch"));
    mock_canvas.abi=FX_CANVAS_ABI;
    set(OPD_SCOPE,OPD_WAVE);
    assert(visible);
    set(OPD_CURVE,-1);
    assert(!visible && !options[OPD_SCOPE].value && !options[OPD_CURVE].value);
    set(OPD_SCOPE,OPD_LUMA);
    assert(visible);
#endif
    pilot_monitor_bind_opd_v1(0);
#ifndef TEST_NO_PANEL
    assert(!visible);
#endif
    memset(sample,0,sizeof sample);
    reads=0;
}
static void test_camera(PilotApi *api)
{
    static const PilotCpMemApi cp={.struct_size=sizeof cp,.read=mock_read};
    static const PilotLogApi log={.print=mock_log};
    api->log=&log;
    api->feature_flags=PILOT_FEATURE_CP_MEMORY;api->cp_mem=&cp;
    assert(pilot_module_init(api)==PILOT_STATUS_OK && !reads);
    test_menu_panel();
    set(OPD_SCOPE,OPD_OFF); assert(!reads);
    bad_fw=1; set(OPD_SCOPE,OPD_LUMA);
    assert(reads==1 && !options[OPD_SCOPE].value && !strcmp(message,"Check CP firmware"));
    reads=bad_fw=0; unstable=1; set(OPD_SCOPE,OPD_LUMA);
    assert(reads==7 && !options[OPD_SCOPE].value && !strcmp(message,"OPD busy; retry"));
    reads=unstable=0; set(OPD_SCOPE,OPD_LUMA);
    assert(reads && pilot_monitor_opd_source_v1() && options[OPD_SCOPE].value==OPD_LUMA);
    assert(strstr(options[OPD_SOURCE].action_text,"44x30"));
    bad_fw=1; reads=0; pilot_monitor_bind_opd_v1(0); set(OPD_SOURCE,0); assert(!pilot_monitor_opd_source_v1() && reads==1);
    reads=bad_fw=0; rebase=3; pilot_monitor_bind_opd_v1(0); set(OPD_SOURCE,0); assert(!pilot_monitor_opd_source_v1() && reads==3);
    reads=rebase=0; pilot_monitor_bind_opd_v1(0); set(OPD_SOURCE,0); assert(pilot_monitor_opd_source_v1());
    sample[10560+95]=sample[10560+127]=0x80;
    sample[0]=0xfe;sample[1]=0xff;sample[3]=1;
    reads=0;set(OPD_SOURCE,0); assert(pilot_monitor_opd_source_v1());
    assert(strstr(options[OPD_SOURCE].action_text,"44x30"));
    unsigned total=reads;assert(total>=7 && total<16);
    set(OPD_SCOPE,OPD_LUMA);assert(options[OPD_SCOPE].value==OPD_LUMA);
    static uint16_t image[PILOT_OPD_PIXELS];
    assert(pilot_monitor_copy_snapshot_v1(image,sizeof image) && image[0]);
    assert(!pilot_monitor_copy_snapshot_v1(image,sizeof image-1));
    reads=0;rebase=total;pilot_monitor_bind_opd_v1(0);set(OPD_SOURCE,0);assert(!pilot_monitor_opd_source_v1());
    assert(!pilot_monitor_copy_snapshot_v1(image,sizeof image));
    reads=rebase=0;fail_at=5;set(OPD_SOURCE,0);assert(!pilot_monitor_opd_source_v1() && reads==5);
    reads=fail_at=0;unstable=1;pilot_monitor_bind_opd_v1(0);set(OPD_SOURCE,0);assert(!pilot_monitor_opd_source_v1() && reads==7);
    unstable=0;sample[1]=0x20;pilot_monitor_bind_opd_v1(0);set(OPD_SOURCE,0);assert(pilot_monitor_opd_source_v1());
    assert(pilot_monitor_bind_opd_v1(1));reads=0;set(OPD_SOURCE,0);assert(!reads);
    pilot_monitor_bind_opd_v1(0);
}
int main(int argc,char **argv)
{
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api};
    assert(pilot_module_init(NULL)==PILOT_STATUS_INVALID_ARGUMENT);
    assert(pilot_module_init(&api)==PILOT_STATUS_OK);
    assert(COUNT==3 && !strcmp(options[0].label,"OPD Scope") &&
           !strcmp(options[1].label,"OPD Curve") && !strcmp(options[2].label,"OPD Source"));
    test_opd();
    test_camera(&api);
    for(int i=1;i<argc;i++) {
        FILE *fp=fopen(argv[i],"rb"); assert(fp && fread(sample,1,sizeof sample,fp)==sizeof sample);fclose(fp);
        set(OPD_SOURCE,0); assert(pilot_monitor_opd_source_v1());
        puts(options[OPD_SOURCE].action_text);
        static uint16_t pixels[PILOT_OPD_PIXELS];
        for(int mode=1;mode<=4;mode++) {
            set(OPD_SCOPE,mode); assert(pilot_monitor_copy_snapshot_v1(pixels,sizeof pixels));
        }
    }
    puts("OK: standalone OPD monitor, provider gating and panel lifecycle");
    return 0;
}
