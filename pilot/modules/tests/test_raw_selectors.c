#include "../raw/adc14.c"
#include "../raw/adc14_state.h"
#include <assert.h>
#include <stdio.h>
static unsigned char selectors[8];
static unsigned char hook_window[FX30_CP_UIPC_HOOK_WINDOW_LEN];
static unsigned char handler[FX30_CP_UIPC_HANDLER_LEN];
static unsigned writes,fail,foreign;
static void uipc_ready(void) {
    memset(hook_window,0,sizeof hook_window);
    memcpy(hook_window+FX30_CP_UIPC_HOOK_OFF,fx30_cp_uipc_hook_patched,4);
    memcpy(handler,fx30_cp_uipc_handler,sizeof handler);
}
static void uipc_stock(void) {
    memset(hook_window,0,sizeof hook_window);
    memcpy(hook_window+FX30_CP_UIPC_HOOK_OFF,fx30_cp_uipc_hook_stock,4);
    memset(handler,0,sizeof handler);
}
static PilotStatus get(uint64_t addr,void *out,size_t size) {
    if (addr==ADC_ADDR) { assert(size==64); memcpy(out,stock_line,size); }
    else if (addr==FX30_CP_UIPC_HOOK_WINDOW_VA) { assert(size==sizeof hook_window); memcpy(out,hook_window,size); }
    else if (addr==FX30_CP_UIPC_HANDLER_VA) { assert(size==sizeof handler); memcpy(out,handler,size); }
    else { assert(size==4 && (addr==SEL_ADDR[0] || addr==SEL_ADDR[1])); memcpy(out,selectors+4*(addr==SEL_ADDR[1]),4); }
    return PILOT_STATUS_OK;
}
static PilotStatus patch(uint64_t addr,const void *old,const void *next,size_t size) {
    unsigned char *p=selectors+4*(addr==SEL_ADDR[1]);
    assert(size==4 && !memcmp(p,old,4)); memcpy(p,next,4);
    if (++writes==fail) { if (foreign) p[0]=0; return PILOT_STATUS_SYSTEM; }
    return PILOT_STATUS_OK;
}
static void abi_init_test(void) {
    PilotCpMemApi shortmem={.struct_size=offsetof(PilotCpMemApi,write_async),.read=get,.patch=patch};
    PilotCpMemApi tiny={.struct_size=offsetof(PilotCpMemApi,patch),.read=get};
    PilotApi api={0};
    api.abi_version=PILOT_ABI_VERSION;
    api.struct_size=sizeof api;
    api.feature_flags=PILOT_FEATURE_CP_MEMORY;
    api.cp_mem=&shortmem;
    assert(raw_adc_init(&api)==PILOT_STATUS_OK);
    api.cp_mem=&tiny;
    assert(raw_adc_init(&api)==PILOT_STATUS_UNSUPPORTED);
}

int main(void) {
    abi_init_test();
    const PilotCpMemApi mock={.struct_size=offsetof(PilotCpMemApi,write_async),.read=get,.patch=patch}; cp=&mock;
    const char *stage; int site,status;
    uint32_t line[16]; memcpy(line,stock_line,sizeof line); assert(!strcmp(adc_state(line),"Stock table"));
    uipc_stock();
    memcpy(selectors,SEL_STOCK,8); assert(raw_adc_live()==3);
    assert(raw_adc_change_report(4,&stage,&site,&status)==-9 && writes==0);
    assert(!strcmp(stage,"uipc-stock") && site==-1 && status==0);
    memcpy(selectors,SEL_A000,8);
    assert(pilot_adc14_change(4)==1 && writes==0); /* already in target: no bridge write needed */
    memcpy(selectors,SEL_STOCK,8);
    uipc_ready(); assert(raw_adc_live()==3);
    assert(pilot_adc14_change(4)==1 && raw_adc_live()==4 && writes==2);
    assert(pilot_adc14_change(4)==1 && writes==2);
    assert(pilot_adc14_change(3)==1 && raw_adc_live()==3 && writes==4);
    fail=6; assert(raw_adc_change_report(4,&stage,&site,&status)==-7 && raw_adc_live()==3 && writes==8);
    assert(!strcmp(stage,"patch") && site==1 && status==PILOT_STATUS_SYSTEM);
    fail=10; foreign=1; assert(pilot_adc14_change(4)==-8 && !selectors[4]);
    assert(pilot_adc14_change(3)==-2 && writes==10);
    memcpy(selectors+4,SEL_STOCK+4,4); assert(raw_adc_live()==-2 && writes==10);
    puts("OK: paired selectors, idempotence, landed errors, rollback and foreign refusal");
}
