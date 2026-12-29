#include "../checks/pilot_checks.c"
#include <assert.h>
#include <sys/stat.h>
#include <stdio.h>
static char report[160];
static PilotStatus capture(const char *msg) {
    snprintf(report,sizeof report,"%s",msg);
    return PILOT_STATUS_OK;
}
#include "../raw/adc14_state.h"
static int probe_reads,probe_case;
static unsigned char test_cp_status[16];
static unsigned char test_hook_window[FX30_CP_UIPC_HOOK_WINDOW_LEN];
static unsigned char test_handler[FX30_CP_UIPC_HANDLER_LEN];
static PilotStatus test_read(uint64_t addr,void *out,size_t n) {
    ++probe_reads;
    if (probe_case==3) return PILOT_STATUS_IO;
    if (addr==ADC_ADDR) {
        assert(n==64); memcpy(out,stock_line,n);
        if (probe_case==4 && probe_reads==2) ((unsigned char *)out)[0]^=1;
    } else if (addr==FX30_CP_UIPC_STAT_VA) {
        assert(n==16); memcpy(out,test_cp_status,n);
    } else if (addr==FX30_CP_UIPC_HOOK_WINDOW_VA) {
        assert(n==sizeof test_hook_window); memcpy(out,test_hook_window,n);
    } else if (addr==FX30_CP_UIPC_HANDLER_VA) {
        assert(n==sizeof test_handler); memcpy(out,test_handler,n);
    } else {
        int i=addr==SEL_ADDR[1]; assert(n==4 && addr==SEL_ADDR[i]);
        memcpy(out,((probe_case==1 || (probe_case==2 && i))?SEL_A000:SEL_STOCK)+4*i,n);
    }
    return PILOT_STATUS_OK;
}
static void test_adc_probe(void) {
    static const PilotCpMemApi mem={.struct_size=sizeof mem,.read=test_read};
    static const PilotApi api={.feature_flags=PILOT_FEATURE_CP_MEMORY,.cp_mem=&mem};
    uint32_t sample[16]; memcpy(sample,stock_line,sizeof sample);
    assert(!strcmp(adc_state(sample),"Stock table"));
    assert(adc_snapshot(NULL)==-1);
    const int expected[]={3,4,-2,-1,-1};
    for (probe_case=0;probe_case<5;probe_case++) {
        probe_reads=0; assert(adc_snapshot(&api)==expected[probe_case]);
        assert(probe_reads<=6);
    }
    probe_case=0;probe_reads=0;diag_api=&api;PilotUiOption o={0};
    atomic_store(&probe_result,ADC_BUSY);
    adc_status(&o,NULL);assert(!strcmp(o.action_text,"Check again") && !probe_reads);
    atomic_store(&probe_result,4);
    adc_status(&o,NULL);assert(!strcmp(o.action_text,"A000") && !probe_reads);
    adc_status(&o,NULL);
    assert(!strcmp(o.action_text,"Stock") && probe_reads==6);
    assert(atomic_load(&probe_result)==ADC_IDLE);diag_api=NULL;
}

/* OSAL fixture for the shared UIPC transmit path.  osal_snd_msg receives the
 * message synchronously and emulates the CP handler status receipt. */
static unsigned char test_uipc_msg[128];
static size_t test_uipc_alloc_size;
static struct heat_sample heat_msg;
static struct box_msg box_msg;
static int heat_busy,heat_fail,box_busy,box_fail;
static unsigned heat_half=132,cab_ad=700;
static uint16_t box_raw=0x01f4;
static uint32_t box_tag=2;
int osal_snd_sync_msg(uint32_t route,void *p)
{
    if (route==0x8092026f) {
        assert(p==&box_msg && box_busy && box_msg.magic[0]==1 && box_msg.magic[1]==1);
        assert(box_msg.payload[10]==28 && box_msg.tag==0);
        if (box_fail) return -1;
        memset(&box_msg,0,sizeof box_msg);
        box_msg.magic[0]=8; box_msg.magic[1]=1;
        box_msg.tag=box_tag;
        box_msg.payload[0]=box_raw&0xff; box_msg.payload[1]=box_raw>>8;
        return 0;
    }
    assert(route==0x809208d0 && p==&heat_msg && heat_busy && heat_msg.cmd==0x920111);
    assert(heat_msg.fields[1]==65535);
    if (heat_msg.id==1) { heat_msg.fields[0]=cab_ad; heat_msg.fields[1]=65535; }
    else if (heat_msg.id==2) { heat_msg.fields[0]=514; heat_msg.fields[1]=heat_half; }
    else { assert(heat_msg.id==9); heat_msg.fields[1]=78; }
    return heat_fail;
}
static void test_box_temperature(void)
{
    uint16_t raw=0; uint32_t tag=0;
    assert(box_temp_get(&raw,&tag)==0 && raw==0x01f4 && tag==2 && !box_busy);
    box_raw=0x03ff; assert(box_temp_get(&raw,NULL)==0 && raw==0x03ff);
    box_raw=0x8001; assert(box_temp_get(&raw,&tag)==0 && raw==0x8001);
    box_raw=0x01f4;
    box_fail=1; assert(box_temp_get(&raw,&tag)==-3 && !box_busy); box_fail=0;
    PilotUiOption o={.label="UPM Box Temperature"};
    box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"CAB ~24.5 C") && !heat_busy);
    cab_ad=940; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"CAB ~-13.3 C"));
    cab_ad=941; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"BOX raw 500"));
    cab_ad=0xffff;
    box_raw=0x3ff; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"Not initialized"));
    box_raw=0x8001; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"Invalid reading"));
    box_raw=500; box_tag=1; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"Invalid reading")); box_tag=2;
    box_fail=1; box_temperature_at(&o,"/dev/null");
    assert(!strcmp(o.action_text,"Box read error") && !box_busy); box_fail=0;
}
static void test_upm_temperature(void)
{
    struct temp_report r={0};
    upm_temperatures(&r,-1);
    assert(!heat_busy && r.count==2 && r.mc==46000 && !strcmp(r.tag,"CMOS"));
    heat_half=133;r=(struct temp_report){0};upm_temperatures(&r,0);
    assert(r.mc==46500 && r.selected==0);
    r=(struct temp_report){0};upm_temperatures(&r,1);
    assert(r.mc==19000 && !strcmp(r.tag,"BATT"));
    assert(r.max_mc==46500 && !strcmp(r.max_tag,"CMOS"));
    heat_half=65535;r=(struct temp_report){0};upm_temperatures(&r,1);
    assert(r.count==1 && r.mc==19000 && r.selected==0);
    heat_half=41;r=(struct temp_report){0};upm_temperatures(&r,-1);
    assert(r.count==1 && r.mc==19000);
    heat_fail=1;r=(struct temp_report){0};upm_temperatures(&r,-1);
    assert(!r.count && !heat_busy && r.io);
    heat_fail=0;heat_half=132;
    PilotUiOption a={.label="Sensor Temperature"},b={.label="Battery Temperature"},p={.label="Sampled Peak"};
    named_temp(&a,NULL); named_temp(&b,NULL); temperature(&p,NULL);
    assert(!strcmp(a.action_text,"CMOS 46.0 C") && !strcmp(b.action_text,"BATT 19.0 C"));
    assert(!strcmp(p.action_text,"CMOS 46.5 C"));
    heat_fail=1; named_temp(&a,NULL); assert(!strcmp(a.action_text,"Unavailable")); heat_fail=0;
}
int osal_valloc_msg_wait(uint32_t route, void **out_msg, uint32_t size, int32_t timeout)
{
    if (route==0x809208d0) {
        assert(!heat_busy && size==16 && timeout==1);
        heat_busy=1;*out_msg=&heat_msg;return 0;
    }
    if (route==0x8092026f) {
        assert(!box_busy && size==sizeof box_msg && timeout==1);
        box_busy=1;*out_msg=&box_msg;return 0;
    }
    assert(route==FX30_CP_UIPC_ROUTE && size<=sizeof test_uipc_msg && timeout==FX30_CP_UIPC_TIMEOUT);
    test_uipc_alloc_size=size;
    *out_msg=test_uipc_msg;
    return 0;
}
void osal_set_msg_src(void *msg, uint32_t src)
{
    assert(msg==test_uipc_msg && src==FX30_CP_UIPC_ROUTE);
}
static void test_uipc_reply(uint32_t res)
{
    uint32_t seq=fx30_get_le32(test_uipc_msg+4);
    memset(test_cp_status,0,sizeof test_cp_status);
    fx30_put_le32(test_cp_status,FX30_CP_UIPC_MAGIC);
    fx30_put_le32(test_cp_status+4,seq);
    fx30_put_le32(test_cp_status+8,res);
}
int osal_snd_msg(uint32_t route, void *msg)
{
    assert(route==FX30_CP_UIPC_ROUTE && msg==test_uipc_msg);
    assert(test_uipc_msg[0]==FX30_CP_UIPC_CMD && test_uipc_msg[1]==FX30_CP_UIPC_VER_V4);
    assert(test_uipc_msg[2]==0 && test_uipc_msg[3]==0);
    if (test_uipc_alloc_size==20) {
        uint32_t seq=fx30_get_le32(test_uipc_msg+4);
        assert(fx30_get_le32(test_uipc_msg+8)==FX30_CP_UIPC_SELF_END);
        assert(test_uipc_msg[12]==0 && test_uipc_msg[13]==0);
        assert(test_uipc_msg[14]==0 && test_uipc_msg[15]==0);
        assert(fx30_get_le32(test_uipc_msg+16)==seq);
        test_uipc_reply(7);
    } else if (test_uipc_alloc_size==24) {
        assert(fx30_get_le32(test_uipc_msg+8)==SEL_ADDR[0]+2);
        assert(test_uipc_msg[12]==2 && test_uipc_msg[13]==0);
        assert(test_uipc_msg[14]==0x20 && test_uipc_msg[15]==0x45);
        assert(fx30_get_le32(test_uipc_msg+16)==SEL_ADDR[1]+2);
        assert(test_uipc_msg[20]==2 && test_uipc_msg[21]==0);
        assert(test_uipc_msg[22]==0x20 && test_uipc_msg[23]==0x46);
        test_uipc_reply(0);
    } else assert(!"unexpected UIPC fixture size");
    return 0;
}
int osal_free_msg(uint32_t route, void *msg)
{
    if (route==0x809208d0) { assert(heat_busy && msg==&heat_msg);heat_busy=0;return 0; }
    if (route==0x8092026f) { assert(box_busy && msg==&box_msg);box_busy=0;return 0; }
    assert(route==FX30_CP_UIPC_ROUTE && msg==test_uipc_msg);
    return 0;
}
static void test_uipc_packets(void)
{
    static const PilotCpMemApi mem={.struct_size=sizeof mem,.read=test_read};
    int ack=0;
    uint32_t res=0,seq=0;
    fx30_osal_probe=0;
    fx30_uipc_seq=0;
    memset(test_cp_status,0,sizeof test_cp_status);
    memset(test_uipc_msg,0xaa,sizeof test_uipc_msg);
    /* A sticky low-sequence framework receipt must not be mistaken for this
     * custom client's ACK before osal_snd_msg has completed. */
    fx30_put_le32(test_cp_status,FX30_CP_UIPC_MAGIC);
    fx30_put_le32(test_cp_status+4,1);
    fx30_put_le32(test_cp_status+8,0);
    test_uipc_alloc_size=0;
    assert(fx30_uipc_probe_v4(&mem,&ack,&res,&seq)==PILOT_STATUS_RANGE);
    assert(ack && res==7 && (seq&0xc0000000u)==0x40000000u && test_uipc_alloc_size==20);
    uint32_t probe_seq=seq;

    static const unsigned char first[2]={0x20,0x45};
    static const unsigned char second[2]={0x20,0x46};
    static const struct fx30_uipc_entry entries[]={
        {SEL_ADDR[0]+2,2,first},
        {SEL_ADDR[1]+2,2,second},
    };
    ack=0; res=0; seq=0;
    assert(fx30_uipc_send_entries(&mem,entries,2,&ack,&res,&seq)==PILOT_STATUS_OK);
    assert(ack && !res && (seq&0xc0000000u)==0x40000000u && seq!=probe_seq && test_uipc_alloc_size==24);

    /* Exercise the diagnostic echo worker synchronously in the A000 fixture:
     * verified runtime bridge, probe already passed, same-byte write accepted,
     * and post-state unchanged. */
    memset(test_hook_window,0,sizeof test_hook_window);
    memcpy(test_hook_window+FX30_CP_UIPC_HOOK_OFF,fx30_cp_uipc_hook_patched,4);
    memcpy(test_handler,fx30_cp_uipc_handler,sizeof test_handler);
    static const PilotApi api={.feature_flags=PILOT_FEATURE_CP_MEMORY,.cp_mem=&mem};
    probe_case=1;
    diag_api=&api;
    atomic_store(&uipc_probe_passed,1);
    atomic_store(&uipc_echo_result,UIPC_JOB_IDLE);
    uipc_echo_worker(NULL);
    assert(atomic_load(&uipc_echo_result)==UIPC_ECHO_OK);
    diag_api=NULL;
    atomic_store(&uipc_probe_passed,0);
}

int main(int argc,char **argv)
{
    test_adc_probe();
    test_uipc_packets();
    assert(pilot_module_init(NULL)==PILOT_STATUS_INVALID_ARGUMENT);
    assert(options[4].on_change==adc_status);
    assert(!strcmp(adc_status_text(34),"A000, want Stock"));
    assert(!strcmp(adc_status_text(43),"Stock, want A000"));
    assert(!strcmp(adc_status_text(-4),"Recovery required"));
    assert(!strcmp(adc_status_text(-5),"Stock: A000 I/O error"));
    assert(!strcmp(adc_status_text(13),"Burst: Stock"));
    assert(!strcmp(adc_status_text(14),"Burst: A000!"));
    assert(options[3].on_change==raw_slot);
    assert(!strcmp(raw_result(0,31),"38D / 393"));
    assert(!strcmp(raw_result(1,31),"387 enabled"));
    assert(!strcmp(raw_result(1,15),"387 incomplete"));
    assert(!strcmp(raw_result(2,31),"Unknown"));
    assert(!panel_table(-1));
    int fd=open("/dev/zero",O_RDONLY);
    assert(fd>=0 && !panel_table(fd)); close(fd);
    if (argc>=2) {
        fd=open(argv[1],O_RDONLY);
        assert(fd>=0 && panel_table(fd)); close(fd);
    }
    assert(options[0].on_change==lcd && options[1].on_change==sdb);
    assert(!strcmp(sdb_report(15,15,"up"),"Log failed"));
    static const PilotLogApi sink={.print=capture};
    pilot_log=&sink;
    assert(!strcmp(sdb_report(15,15,"down"),"Logged"));
    assert(strstr(report,"included=0 wlan0=down") && strstr(report,"flush=1"));
    assert(!strcmp(sdb_report(14,15,"up"),"Missing files") && strstr(report,"library=0"));
    assert(!strcmp(sdb_report(15,7,"up"),"No Fsys API") && strstr(report,"flush=0"));
    assert(!strcmp(wlan_state("/dev/null"),"unknown"));
    int mc=0,zone=0;
    assert(parse_temp("42125\n",&mc) && mc==42125);
    assert(parse_temp("-5230",&mc) && mc==-5230);
    assert(!parse_temp("42125C",&mc) && !parse_temp("",&mc) && !parse_temp("999999",&mc));
    test_upm_temperature();
    test_box_temperature();
    assert(!hottest("/dev/null",&zone,&mc));
    if (argc==3) assert(hottest(argv[2],&zone,&mc) && zone==7 && mc==55123);
    char root[]="/tmp/fx30-temp-XXXXXX",dir[128],file[160];
    assert(mkdtemp(root));
    for(int i=0;i<3;i++) {
        snprintf(dir,sizeof dir,"%s/thermal_zone%d",root,i*20);
        assert(!mkdir(dir,0700));
        snprintf(file,sizeof file,"%s/temp",dir);
        FILE *f=fopen(file,"w"); assert(f);
        fputs(i==0?"bad":i==1?"-2000\n":"52125\n",f); fclose(f);
    }
    assert(hottest(root,&zone,&mc) && zone==40 && mc==52125);
    assert(strstr(report,"zone=40 mc=52125"));
    /* Never substitute hottest, battery, or imager for a named body zone. */
    assert(!body_zone(root,&mc));
    snprintf(file,sizeof file,"%s/thermal_zone40/type",root);
    FILE *type=fopen(file,"w"); assert(type); fputs("body_cpu\n",type); fclose(type);
    assert(!body_zone(root,&mc));
    type=fopen(file,"w"); assert(type); fputs("body\n",type); fclose(type);
    assert(body_zone(root,&mc) && mc==52125);
    PilotUiOption body={0}; box_temperature_at(&body,root);
    assert(!strcmp(body.action_text,"BODY 52.1 C"));
    type=fopen(file,"w"); assert(type); fputs("body\nbattery\n",type); fclose(type);
    assert(!body_zone(root,&mc));
    pthread_mutex_lock(&heat_lock); box_temperature_at(&body,root); pthread_mutex_unlock(&heat_lock);
    assert(!strcmp(body.action_text,"Busy"));
    assert(!unlink(file));
    assert(next_zone(root,0,&zone,&mc) && zone==20 && mc==-2000);
    assert(next_zone(root,21,&zone,&mc) && zone==40 && mc==52125);
    assert(next_zone(root,41,&zone,&mc) && zone==20);
    assert(!next_zone("/dev/null",0,&zone,&mc));
    assert(peak_zone==40 && peak_mc==52125);
    remember_peak(20,-2000); assert(peak_mc==52125);
    remember_peak(1,53000); assert(peak_zone==1 && peak_mc==53000);
    for(int i=0;i<3;i++) {
        snprintf(dir,sizeof dir,"%s/thermal_zone%d",root,i*20);
        snprintf(file,sizeof file,"%s/temp",dir);
        assert(!unlink(file) && !rmdir(dir));
    }
    struct temp_report sample={0};
    snprintf(dir,sizeof dir,"%s/hwmon7",root); assert(!mkdir(dir,0700));
    snprintf(file,sizeof file,"%s/temp12_input",dir);
    FILE *tf=fopen(file,"w"); assert(tf); fputs("53600\n",tf); fclose(tf);
    temp_class(&sample,root,0,-1);
    assert(sample.count==1 && sample.mc==53600 && !strcmp(sample.tag,"H7:T12"));
    char fault[160]; snprintf(fault,sizeof fault,"%s/temp12_fault",dir);
    tf=fopen(fault,"w"); assert(tf); fputs("1\n",tf); fclose(tf);
    sample=(struct temp_report){0}; temp_class(&sample,root,0,-1);
    assert(!sample.count && sample.invalid && !strcmp(temp_reason(&sample),"Invalid reading"));
    assert(!unlink(file) && !unlink(fault) && !rmdir(dir));
    snprintf(dir,sizeof dir,"%s/BAT0",root); assert(!mkdir(dir,0700));
    snprintf(file,sizeof file,"%s/type",dir);
    tf=fopen(file,"w"); assert(tf); fputs("Battery\n",tf); fclose(tf);
    snprintf(fault,sizeof fault,"%s/temp",dir);
    tf=fopen(fault,"w"); assert(tf); fputs("321\n",tf); fclose(tf);
    sample=(struct temp_report){0}; temp_class(&sample,root,1,-1);
    assert(sample.count==1 && sample.mc==32100 && !strcmp(sample.tag,"BAT:BAT0"));
    assert(!unlink(file) && !unlink(fault) && !rmdir(dir));
    sample=(struct temp_report){0}; temp_error(&sample,EACCES);
    assert(!strcmp(temp_reason(&sample),"Access denied"));
    assert(!rmdir(root));
    assert(options[2].on_change==temperature);
    assert(options[5].on_change==uipc_status);
    assert(options[6].on_change==uipc_probe_status);
    assert(options[7].on_change==uipc_echo_status);
    assert(!strcmp(uipc_probe_text(UIPC_PROBE_OK),"Probe OK (7)"));
    assert(!strcmp(uipc_echo_text(UIPC_ECHO_NEED_PROBE),"Run probe first"));
    uint8_t zero_handler[FX30_CP_UIPC_HANDLER_LEN]={0};
    assert(fx30_cp_uipc_classify(fx30_cp_uipc_hook_stock,zero_handler)==FX30_CP_UIPC_STOCK);
    assert(fx30_cp_uipc_classify(fx30_cp_uipc_hook_patched,fx30_cp_uipc_handler)==FX30_CP_UIPC_READY);
    assert(fx30_cp_uipc_classify(fx30_cp_uipc_hook_patched,zero_handler)==FX30_CP_UIPC_HOOK_ONLY);
    assert(fx30_cp_uipc_classify(fx30_cp_uipc_hook_stock,fx30_cp_uipc_handler)==FX30_CP_UIPC_HANDLER_ONLY);
    uint8_t bad_hook[4]={0};
    assert(fx30_cp_uipc_classify(bad_hook,fx30_cp_uipc_handler)==FX30_CP_UIPC_FOREIGN);
    assert(!strcmp(uipc_summary(FX30_CP_UIPC_READY,FX30_CP_UIPC_READY),"Ready"));
    assert(!strcmp(uipc_summary(FX30_CP_UIPC_READY,FX30_CP_UIPC_STOCK),"RAM stock/file ready"));
    assert(!strcmp(uipc_summary(FX30_CP_UIPC_STOCK,FX30_CP_UIPC_STOCK),"Not installed"));
    assert(!strcmp(uipc_summary(FX30_CP_UIPC_STOCK,FX30_CP_UIPC_HOOK_ONLY),"Hook only!"));
    puts("OK: LCD table checks and SDB diagnostic registration");
}
