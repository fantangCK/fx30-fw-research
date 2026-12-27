#include "../checks/pilot_checks.c"
#include <assert.h>
#include <stdio.h>
static char report[160];
static PilotStatus capture(const char *msg) {
    snprintf(report,sizeof report,"%s",msg);
    return PILOT_STATUS_OK;
}
#include "../raw/adc14_state.h"
static int probe_reads,probe_case;
static PilotStatus test_read(uint64_t addr,void *out,size_t n) {
    ++probe_reads;
    if (probe_case==3) return PILOT_STATUS_IO;
    if (addr==ADC_ADDR) {
        assert(n==64); memcpy(out,stock_line,n);
        if (probe_case==4 && probe_reads==2) ((unsigned char *)out)[0]^=1;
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
int main(int argc,char **argv)
{
    test_adc_probe();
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
    assert(!hottest("/dev/null",&zone,&mc));
    if (argc==3) assert(hottest(argv[2],&zone,&mc) && zone==7 && mc==55123);
    assert(options[2].on_change==temperature);
    assert(options[5].on_change==uipc_status);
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
