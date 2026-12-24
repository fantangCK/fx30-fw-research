#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "../modules/adc14.h"
#include "../modules/menu/diagnostics/sensor-shadow.h"
struct dma { int unused; };
static unsigned char ram[0x440];
static int fail;
#ifdef RAMFX_WATCH_V8
static unsigned drive_id=0xa100, drive_index=26;
#endif
#ifdef RAMFX_SELECT_V7
static unsigned char sites_data[4][128];
static unsigned sites_addr[]={0x4571c0,0x4572c0,0x4aaa40,0xa8a0c0};
static unsigned bad_addr;
#endif
#ifdef RAMFX_PARAMS_V5
static int fault, pair_reads;
#endif
#ifdef RAMFX_TRACE_V3
static unsigned char code[128];
static unsigned ref;
static int ref_fail;
#endif
static atomic_int sessions;
static int read_matrix(void *ctx, unsigned a, unsigned char *out, unsigned n)
{
    (void)ctx;
#ifdef RAMFX_SELECT_V7
    if (a==bad_addr) return 0;
    for (unsigned i=0;i<4;i++) if (a==sites_addr[i]) {
        assert(n==128);memcpy(out,sites_data[i],n);return 1;
    }
    if (a==0x155d3c0 || a==0x155d680 || a==0x15ce4c0) {
        assert(n==64);memset(out,0,n);
        if (a==0x155d3c0) out[0]=3;
        if (a==0x155d680) out[39]=0xa1;
        if (a==0x15ce4c0) out[50]=1;
        return 1;
    }
#endif
#ifdef RAMFX_PARAMS_V5
    if (a==0x13bd9c0) {
        assert(n==128);
        unsigned hdr[]={0x13bd9fc,0,0xd12078,31,0xd10d68,0,0x20d93a4};
        memcpy(out+52,hdr,sizeof hdr);
        if (fault==1 || (fault==2 && pair_reads)) out[76]^=1;
        return 1;
    }
    if (a==0xd10dc0) {
        assert(n==64);
        unsigned ids[]={0xa000,0xa100}; memcpy(out+12,ids,8);
        return 1;
    }
    if (a==0x20db600) {
        assert(n==768); ++pair_reads; memset(out,0,n);
        out[4+0x12]=14; out[356+0x12]=12;
        out[4+0x25]=0xa0; out[356+0x25]=fault==3?0:0xa1;
        return fault!=4;
    }
#endif
#ifdef RAMFX_TRACE_V4
    if (a==0x13bd0c0 || a==0x13bd340 || a==0x13bd880) {
        assert(n==64);
        unsigned word=a==0x13bd0c0?0x13bd364:a==0x13bd340?0xd10c4c:0xa100;
        memset(out,0,n);
#ifdef RAMFX_WATCH_V8
        if (a==0x13bd880) { memcpy(out+24,&drive_id,4); out[36]=drive_index; return 1; }
#endif
        memcpy(out+(a==0x13bd340?36:24),&word,4);
        if (a==0x13bd880) out[36]=26;
        return 1;
    }
#endif
#ifdef RAMFX_TRACE_V3
    if (a==0xa89e80) { assert(n==128); memcpy(out,code,n); return 1; }
    if (a==0x12ddd00) { assert(n==64); memcpy(out+40,&ref,4); return !ref_fail; }
#endif
    assert(a>=0x1123dc0 && a<=0x11241c0 && !(a&63) && n==64);
    memcpy(out,ram+a-0x1123dc0,n);
    return !fail;
}
static int run_cp_session(int op, const void *plan, int (*probe)(struct dma *))
{
    assert(!op && !plan);
    ++sessions;
    struct dma d={0};
    return probe(&d);
}
#include "../modules/menu/diagnostics/sensor-trace.h"
#ifdef RAMFX_PARAMS_V5
#include "../modules/menu/diagnostics/sensor-params.h"
#endif
static void wait_done(void)
{
    for(int i=0;i<2000 && ramfx_trace_busy();i++) nanosleep(&(struct timespec){0,10000000},NULL);
    assert(!ramfx_trace_busy());
}
int main(int argc,char **argv)
{
    assert(argc==2);
#ifdef RAMFX_WATCH_V8
    struct trace_result w={.controller=1};
    sample_controller(&w,NULL,read_matrix,5);
    drive_id=0xa000; sample_controller(&w,NULL,read_matrix,5);
    assert(w.invalid==1 && !w.count_a0);
    drive_index=25; sample_controller(&w,NULL,read_matrix,5);
    assert(w.count_a0==1 && !w.back_seen);
    drive_id=0xa100; drive_index=26; w.elapsed=420;
    sample_controller(&w,NULL,read_matrix,5);
    w.elapsed=890; sample_controller(&w,NULL,read_matrix,5);
    assert(w.back_seen && w.back_ms==420 && w.count_a1==3);
#endif
#ifdef RAMFX_PARAMS_V5
    char page[4][32];
    ramfx_param_snapshot(page);
#ifdef RAMFX_PARAMS_V6
    assert(strstr(page[0],"= 14") && strstr(page[1],"= 12") && strstr(page[3],"New 0 Lost 58"));
    char saved[4][32]; memcpy(saved,page,sizeof saved);
    ramfx_param_next(page); assert(strstr(page[0],"-0280000 -0290000 -02C0000"));
    for(int i=0;i<7;i++) ramfx_param_next(page);
    assert(!memcmp(saved,page,sizeof saved) && pair_reads==1);
    memset(param_pair,0,sizeof param_pair);
    for(unsigned i=0;i<sizeof(stock_delta)/sizeof(stock_delta[0]);i++) param_pair[4+stock_delta[i]]=1;
    delta_count=0; param_compare(page); assert(!delta_count && strstr(page[3],"Same mask"));
    for(unsigned i=0;i<352;i++) param_pair[4+i]^=1;
    param_compare(page); assert(delta_count==352);
    for(int i=0;i<40;i++) ramfx_param_next(page);
    assert(strstr(page[0],"+15F0100") && strstr(page[3],">Back"));
#else
    assert(strstr(page[0],"= 14") && strstr(page[1],"= 12") && strstr(page[3],"Diff 2/352"));
#endif
    for (fault=1;fault<=4;fault++) {
        pair_reads=0;
        ramfx_param_snapshot(page);
#ifdef RAMFX_PARAMS_V6
        ramfx_param_next(page); assert(!delta_count && !delta_page);
#endif
        assert(pair_reads==(fault!=1) && !page[1][0] && !strcmp(page[3],"No valid pair"));
    }
    fault=0; sessions=0;
#endif
    FILE *f=fopen(argv[1],"rb"); assert(f);
    assert(!fseek(f,0x1123dc0-0x108000,SEEK_SET));
    assert(fread(ram,1,sizeof ram,f)==sizeof ram);
    struct trace_result r={0};
    ram[42]=5;
    assert(trace_poll(&r,NULL,read_matrix)==0);
    ram[42]=1;
    assert(!trace_poll(&r,NULL,read_matrix) && r.hints==1 && !r.hits);
    for(unsigned col=11;col<=12;col++) {
        assert(!fseek(f,0x1038d1c-0x108000,SEEK_SET));
        for(int i=0;i<154;i++) {
            unsigned char row[20]; unsigned a;
            assert(fread(row,1,20,f)==20); memcpy(&a,row,4);
            if(a>=0x1123dc0 && a<0x1124200) ram[a-0x1123dc0]=row[4+col];
        }
        assert(!trace_poll(&r,NULL,read_matrix) && r.hits==(col==11?1u:3u));
    }
#ifdef RAMFX_TRACE_V3
    assert(!fseek(f,0xa89e80-0x108000,SEEK_SET));
    assert(fread(code,1,128,f)==128);
    assert(sync_guard(NULL,read_matrix)==1);
    code[46]^=1; assert(sync_guard(NULL,read_matrix)==-3); code[46]^=1;
    ref=0xa000; sync_sample(&r,NULL,read_matrix,0,0);
    ref=0xa100; sync_sample(&r,NULL,read_matrix,100,1);
    ref=0xa000; sync_sample(&r,NULL,read_matrix,150,0);
    assert(r.ref_changes==2 && r.ref_ms==100 && r.ref_last==r.ref_first);
    assert(r.near_valid && r.near_ms==100 && r.near_ref==0xa100);
    ref_fail=1; sync_sample(&r,NULL,read_matrix,200,0); ref_fail=0;
    assert(r.ref_errors==1 && r.ref_count==3);
#endif
#ifdef RAMFX_SELECT_V7
    for(unsigned i=0;i<4;i++) {
        assert(!fseek(f,sites_addr[i]-0x108000,SEEK_SET));
        assert(fread(sites_data[i],1,128,f)==128);
    }
    assert(selector_guard(NULL,read_matrix)==1);
    unsigned offsets[]={56,46,50,28};
    for(unsigned i=0;i<4;i++) {
        sites_data[i][offsets[i]]^=1;
        assert(selector_guard(NULL,read_matrix)==-3);
        sites_data[i][offsets[i]]^=1;
        bad_addr=sites_addr[i];assert(selector_guard(NULL,read_matrix)==-2);bad_addr=0;
    }
    struct selector_sample samples[3]={0}; char display[4][32];
    bad_addr=0x155d680; selector_read(samples,NULL,read_matrix); bad_addr=0;
    selector_labels(samples,display);assert(strstr(display[1],"----/1/01"));
#endif
    fclose(f);
#ifdef RAMFX_TRACE_V3
    /* Last loaded column is A100. Supply a deliberately different sync word. */
    char check[4][32];
    ramfx_trace_menu(0,check);
    nanosleep(&(struct timespec){0,200000000},NULL);
    ramfx_trace_menu(1,check); wait_done();
    assert(trace_result.hits==2 && trace_result.near_valid && trace_result.near_ref==0xa000);
#ifdef RAMFX_SELECT_V7
    ramfx_trace_menu(-1,check);
#ifdef RAMFX_WATCH_V8
    assert(strstr(check[2],"UNKNOWN") && !trace_result.back_seen);
#else
    assert(strstr(check[2],"Near A100/1/01") && strstr(check[3],"S:A100 D:A100"));
#endif
    assert(!trace_result.select[2].valid);
#endif
    ramfx_trace_menu(5,check); assert(strstr(check[2],"0000A000"));
#ifdef RAMFX_TRACE_V4
    ramfx_trace_menu(5,check); assert(strstr(check[0],"0000A100 Index 26"));
#ifdef RAMFX_WATCH_V8
    assert(trace_result.mode_hits==2 && trace_result.mode_reads>1);
#else
    assert(trace_result.mode_hits==2 && trace_result.mode_reads==1);
#endif
#endif
    ref_fail=1; ramfx_trace_menu(0,check);
    nanosleep(&(struct timespec){0,500000000},NULL);
    ramfx_trace_menu(1,check); wait_done(); ref_fail=0;
    assert(trace_result.ref_errors==4 && !trace_result.near_valid && trace_result.hits==2);
    sessions=0;
#endif
    ram[42]=5;
    assert(!trace_poll(&r,NULL,read_matrix) && r.first==5 && r.last==5 && r.changes==3);
    char labels[4][32];
    ramfx_trace_menu(0,labels); ramfx_trace_menu(0,labels); ramfx_trace_menu(1,labels);
    wait_done(); assert(sessions==1 && trace_result.status==2);
    fail=1;ramfx_trace_menu(0,labels);wait_done();assert(trace_result.errors==32 && trace_result.status==-2);
    fail=0;ram[40]^=1;ramfx_trace_menu(0,labels);wait_done();assert(trace_result.status==-3);
    ram[40]^=1;ramfx_trace_menu(0,labels);wait_done();ramfx_trace_menu(-1,labels);
    assert(trace_result.status==1 && trace_result.polls<=TRACE_SECONDS*200 && trace_result.polls>0 && !trace_result.hits);
    for(int i=0;i<4;i++)puts(labels[i]);
#ifdef RAMFX_TRACE_V3
    assert(trace_result.ref_count==(trace_result.polls+9)/10);
    ramfx_trace_menu(5,labels);assert(strstr(labels[0],"0000A000"));
    for(int i=0;i<4;i++)puts(labels[i]);
#ifdef RAMFX_TRACE_V4
#ifdef RAMFX_WATCH_V8
    ramfx_trace_menu(5,labels);assert(strstr(labels[0],"0000A100 Index 26"));
#else
    ramfx_trace_menu(5,labels);assert(strstr(labels[0],"No drive sample"));
#endif
#endif
#ifdef RAMFX_SELECT_V7
    assert(trace_result.select[0].valid==7 && !trace_result.select[1].valid && trace_result.select[2].valid==7);
    ramfx_trace_menu(5,labels);assert(strstr(labels[3],">Back"));
#endif
    ramfx_trace_menu(5,labels);assert(strstr(labels[0],"Done"));
#endif
}

