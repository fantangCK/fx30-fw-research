#define _GNU_SOURCE
#define PILOT_PHOTO_TRACE 1
#include <assert.h>
#include "../precapture/pilot_precapture.c"
#include "../precapture/still_diag.h"
#include "../../tools/photo_tact_probe.c"

/* Only the SDK memory reads are simulated. Optional stock ELF supplies the
 * actual getter code. Never execute it or infer sensor activity from the model. */
#define BASE ((uintptr_t)0x10000000)
static const unsigned cells[]={0x822ad98,0x8229ba0,0x83227dc,0x822aecc,0x822aeb8};
static unsigned values[]={2,1,0,0,0},calls,fail_at,tear_at;
static FILE *stock;
static unsigned recording,slot_busy,still_busy;
static unsigned burst_values[]={1,0,1,5,1,2};
static const unsigned burst_cells[]={0x831ebd8,0x8321714,0x831d9fc,0x831da10,0x831edb4,0x831edc4};
static const unsigned stat_cells[]={0x8229b80,0x8229b90,0x8321eec,0x8321f1c,0x8322414,0x8322424,
                                    0x8321edc,0x8321efc,0x8321f0c,0x832206c,0x83220ac,0x8229b70,0x8229ecc,0x8230d3a,0x8322434,0x83220bc};
static unsigned stats[]={0,0,298,298,0,0,24,0,298,0,0,0,0,0,0,0};
static unsigned tact_values[]={0,0};
static const unsigned tact_cells[]={0x8362ae4,0x8362b20};
static const unsigned rec_cells[]={0x8322c18,0x8322c28,0x8364da4,0x8364db4};
static const unsigned rec_leaves[]={0x293dae8,0x293db10,0x2944114,0x294413c};
static PilotStatus read_ap(uintptr_t address,void *out,size_t size)
{
    uintptr_t off=address-BASE;
    if(++calls==fail_at) return PILOT_STATUS_IO;
    if(size==20) {
        if(stock) {
            assert(!fseek(stock,(long)off,SEEK_SET) && fread(out,1,size,stock)==size);
        } else {
            const FxPhotoField *groups[]={photo_fields,burst_fields,tact_fields,stat_fields};
            const unsigned lengths[]={5,6,2,sizeof stat_fields/sizeof *stat_fields};
            const FxPhotoField *found=NULL;
            for(unsigned k=0;k<4;k++) for(unsigned j=0;j<lengths[k];j++)
                if(groups[k][j].leaf==off) found=&groups[k][j];
            if(found) memcpy(out,found->code,size);
            else {
                size_t i;
                for(i=0;i<4 && rec_leaves[i]!=off;i++);
                assert(i<4);
                const uint32_t last[]={0x911b6000,0x911ba000,0x91219000,0x9121d000};
                uint32_t words[]={i<2?0xf002c700:0x9002c6e0,0x91150000,
                                  i<2?0x91440800:0x91451000,last[i],0xd65f03c0};
                memcpy(out,words,size);
            }
        }
        if(calls==tear_at) ((unsigned char *)out)[0]^=1;
        return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<5;i++) if(off==cells[i]) {
        assert(size==(i==3?1:4));
        unsigned v=values[i]^(calls==tear_at);
        memcpy(out,&v,size); return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<sizeof stat_cells/sizeof *stat_cells;i++) if(off==stat_cells[i]) {
        unsigned v=stats[i]^(calls==tear_at);
        assert(size==(i==13?1:4));memcpy(out,&v,size);return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<2;i++) if(off==tact_cells[i]) {
        unsigned v=tact_values[i]^(calls==tear_at);
        assert(size==4);memcpy(out,&v,size);return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<6;i++) if(off==burst_cells[i]) {
        unsigned v=burst_values[i]^(calls==tear_at);
        assert(size==4);memcpy(out,&v,size);return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<4;i++) if(off==rec_cells[i]) {
        unsigned v=(i==0 && still_busy?2:i<2?recording:(i==2 && slot_busy?0:!recording))^(calls==tear_at);
        assert(size==4);memcpy(out,&v,size);return PILOT_STATUS_OK;
    }
    return PILOT_STATUS_RANGE;
}
static int cp_reads,cp_bad;
static unsigned simulated_cont=17;
static PilotStatus read_cycle_cp(uint64_t addr,void *out,size_t n)
{
    const uint32_t seq[]={33,3,0,simulated_cont,0,simulated_cont};
    ++cp_reads;
    if(cp_bad==cp_reads) return PILOT_STATUS_IO;
    if(addr==0x1547838 && n==sizeof seq) memcpy(out,seq,n);
    else if(addr==0x155ab64 && n==4) memcpy(out,&(uint32_t){123},4);
    else {
        const char *path=getenv("PILOT_PHOTO_STOCK_CP");
        assert(path && n==16);
        FILE *f=fopen(path,"rb");assert(f);
        assert(!fseek(f,(long)(addr-0x108000),SEEK_SET) && fread(out,1,n,f)==n);
        fclose(f);
    }
    if(cp_bad==-cp_reads) ((unsigned char *)out)[0]^=1;
    return PILOT_STATUS_OK;
}
static void cycle_test(void)
{
    PilotCpMemApi cp={.struct_size=sizeof cp,.read=read_cycle_cp};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,
                  .feature_flags=PILOT_FEATURE_APPFW_MEMORY|PILOT_FEATURE_CP_MEMORY,.memory_read=read_ap,.cp_mem=&cp};
    char row[192];
    assert(cycle_point(&api,BASE,0,row,sizeof row,0)>0 && !strcmp(row,"33 3 17 17 123 0 0 0 0"));
    int reads=cp_reads;
    for(int i=1;i<=reads;i++) {
        cp_reads=0;cp_bad=i;assert(cycle_point(&api,BASE,0,row,sizeof row,0)<0);
        cp_reads=0;cp_bad=-i;assert(!cycle_point(&api,BASE,0,row,sizeof row,0));
    }
    cp_reads=cp_bad=0;
    assert(!cycle_point(&api,BASE,FX_PRE_S1,row,sizeof row,0));
    recording=1;assert(cycle_point(&api,BASE,0,row,sizeof row,0)<0);recording=0;
    assert(cycle_point(&api,BASE,0,row,2,0)<0);
    api.cp_mem=NULL;assert(!cycle_verified(&api));
    api.cp_mem=&cp;
    if(getenv("PILOT_PHOTO_STOCK_CP")) {
        cp_reads=cp_bad=0;assert(cycle_verified(&api));
        int sites=cp_reads;assert(sites>=3);
        for(int i=1;i<=sites;i++) {
            cp_reads=0;cp_bad=-i;assert(!cycle_verified(&api));
        }
    }
}
static void ap_test(void)
{
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,
                  .feature_flags=PILOT_FEATURE_APPFW_MEMORY,.memory_read=read_ap};
    FxPhotoAp s;
    assert(!fx_photo_ap_read(&api,BASE+1,&s));
    assert(fx_photo_ap_read(&api,BASE,&s) && calls==15 && s.mode==2 && s.allowed==1);
    assert(fx_photo_allows(&s,0) && !fx_photo_allows(&s,FX_PRE_S2));
    values[2]=values[3]=1;
    assert(fx_photo_ap_read(&api,BASE,&s) && s.user_af && s.full && fx_photo_allows(&s,FX_PRE_S2));
    assert(!fx_photo_allows(&s,FX_PRE_S1));
    values[4]=5;
    assert(fx_photo_ap_read(&api,BASE,&s) && !fx_photo_allows(&s,FX_PRE_S2));
    values[2]=values[3]=values[4]=0; values[0]=3;
    assert(fx_photo_ap_read(&api,BASE,&s) && !fx_photo_allows(&s,0));
    values[0]=2; values[1]=0;
    assert(fx_photo_ap_read(&api,BASE,&s) && !fx_photo_allows(&s,FX_PRE_S1));
    values[1]=1; values[3]=2; assert(!fx_photo_ap_read(&api,BASE,&s)); values[3]=0;
    for(unsigned i=1;i<=15;i++) {
        calls=0;fail_at=i; assert(!fx_photo_ap_read(&api,BASE,&s));fail_at=0;
        calls=0;tear_at=i; assert(!fx_photo_ap_read(&api,BASE,&s));tear_at=0;
    }
    assert(s.mode==UINT32_MAX && s.full==UINT32_MAX);
    calls=0;assert(fx_photo_hi_plus(&api,BASE) && calls==18);
    for(unsigned i=1;i<=18;i++) {
        calls=0;fail_at=i;assert(!fx_photo_hi_plus(&api,BASE));fail_at=0;
        calls=0;tear_at=i;assert(!fx_photo_hi_plus(&api,BASE));tear_at=0;
    }
    for(unsigned i=0;i<6;i++) {
        burst_values[i]^=1;assert(!fx_photo_hi_plus(&api,BASE));burst_values[i]^=1;
    }
    FxPhotoLedger ledger;
    calls=0;assert(fx_photo_quiet(&api,BASE,&ledger) && calls==42);
    assert(ledger.capacity==24 && ledger.alloc==298 && ledger.cp==0 && ledger.mp==298);
    for(unsigned i=1;i<=42;i++) {
        calls=0;fail_at=i;assert(!fx_photo_quiet(&api,BASE,&ledger));fail_at=0;
        calls=0;tear_at=i;assert(!fx_photo_quiet(&api,BASE,&ledger));tear_at=0;
    }
    stats[7]=UINT32_MAX;stats[8]=299; /* sum wraps to 298: veto */
    assert(!fx_photo_quiet(&api,BASE,&ledger));
    stats[7]=2;stats[8]=296;
    assert(fx_photo_quiet(&api,BASE,&ledger));
    stats[7]=0;stats[8]=298;
    stats[6]=0;assert(!fx_photo_quiet(&api,BASE,&ledger));
    stats[6]=262144;assert(!fx_photo_quiet(&api,BASE,&ledger));stats[6]=24;
    char row[256];
    calls=0;
    assert(tact_point(&api,BASE,row,sizeof row)>0 && !strcmp(row,"0 0 0 0 0 1 0 0 298 298 0 0"));
    unsigned reads=calls;
    assert(tact_point(&api,BASE,row,3)<0);
    /* 12 REC reads, 6 key reads, 15 AP reads, 18 stats reads, 6 key reads, 12 REC reads. */
    assert(reads==69);
    for(unsigned i=1;i<=reads;i++) {
        calls=0;fail_at=i;assert(tact_point(&api,BASE,row,sizeof row)<0);fail_at=0;
    }
    const struct { unsigned at; const char *why; } gaps[]={
        {15,"GAP_KEYS"},{27,"GAP_PHOTO"},{42,"GAP_STATS"},{55,"GAP_KEYS"}
    };
    for(unsigned j=0;j<sizeof gaps/sizeof *gaps;j++) {
        calls=0;tear_at=gaps[j].at;
        assert(tact_point(&api,BASE,row,sizeof row)==0 && !strcmp(row,gaps[j].why));
        assert(calls==reads); /* a discarded sample must still have an ending STBY check */
        tear_at=0;
        assert(tact_point(&api,BASE,row,sizeof row)>0);
    }
    calls=0;tear_at=24; /* mode changes during sample, never continue */
    assert(tact_point(&api,BASE,row,sizeof row)<0 && !strcmp(row,"MODE"));
    calls=0;tear_at=69; /* recording consensus after sample fails */
    assert(tact_point(&api,BASE,row,sizeof row)<0 && !strcmp(row,"REC_UNKNOWN_AFTER"));
    calls=0;tear_at=13; /* wrong LOCK getter is not a temporal gap */
    assert(tact_point(&api,BASE,row,sizeof row)<0 && !strcmp(row,"KEYS_READ"));
    tear_at=0;
    tact_values[0]=tact_values[1]=1;
    assert(tact_point(&api,BASE,row,sizeof row)>0 && !strncmp(row,"1 1 0 0 ",8));
    recording=1;assert(tact_point(&api,BASE,row,sizeof row)<0 && !strcmp(row,"REC_BEFORE"));recording=0;
    stats[0]=2;assert(tact_point(&api,BASE,row,sizeof row)<0 && !strcmp(row,"STATS_INVALID"));stats[0]=0;
    values[0]=3;assert(tact_point(&api,BASE,row,sizeof row)<0);values[0]=2;
    unsigned keys;
    for(unsigned i=0;i<4;i++) {
        tact_values[0]=i&1;tact_values[1]=i>>1;
        assert(fx_photo_tact_read(&api,BASE,&keys) && keys==i*FX_PRE_S1);
    }
    tact_values[0]=2;
    assert(!fx_photo_tact_read(&api,BASE,&keys) && keys==UINT32_MAX);
    tact_values[0]=tact_values[1]=0;
    for(unsigned i=1;i<=6;i++) {
        calls=0;fail_at=i;assert(!fx_photo_tact_read(&api,BASE,&keys));fail_at=0;
        calls=0;tear_at=i;assert(!fx_photo_tact_read(&api,BASE,&keys));tear_at=0;
        assert(keys==UINT32_MAX);
    }
}
static uint64_t arm(uint64_t id,uint64_t now)
{
    uint64_t t;
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED,now,&t)==FX_PRE_IDLE);
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED|FX_PRE_S1,now+1,&t)==FX_PRE_ARMED && t);
    return t;
}
static int unexpected_save(const void *p,size_t n,uint64_t ts)
{
    (void)p; (void)n; (void)ts; assert(0); return 0;
}
static void interlock_test(void)
{
    camera=(PilotApi){.struct_size=sizeof camera,.abi_version=PILOT_ABI_VERSION,
                      .feature_flags=PILOT_FEATURE_APPFW_MEMORY,.memory_read=read_ap};
    appfw_base=BASE;
    change(options+2,NULL);assert(!strcmp(options[2].action_text,"Hi+ RAW+JPEG / No source"));
    burst_values[0]=0;
    change(options+2,NULL);assert(!strcmp(options[2].action_text,"No still source / writer"));
    burst_values[0]=1;
    values[0]=3;change(options+2,NULL);assert(!strcmp(options[2].action_text,"Not still mode"));
    values[0]=2;recording=1;change(options+2,NULL);assert(!strcmp(options[2].action_text,"Recording"));
    recording=0;
    assert(pilot_precapture_bind_v1(unexpected_save));
    uint64_t id=pilot_precapture_attach_levels_v1();assert(id);
    options[0].value=1;change(options,NULL);assert(enabled);
    uint64_t t;
    values[2]=1; /* AF alone is never a half press. */
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED,1,&t)==FX_PRE_IDLE && !t && !armed);
    for(int i=0;i<5;i++) {
        uint64_t now=10+i*10;
        t=arm(id,now);
        FxPrePart part={"a",1};
        assert(pilot_precapture_parts_v1(id,t,&part,1,now+2,now+2));
        values[3]=1;
        switch(i) {
        case 0: values[0]=3; break;
        case 1: values[4]=5; break;
        case 2: recording=1; break;
        case 3: values[3]=0; break;
        case 4: values[1]=0; break;
        }
        assert(!pilot_precapture_sample_v1(id,FX_PRE_REQUIRED|FX_PRE_S2,now+3,&t));
        assert(!armed && !count && !writing && !saved);
        values[0]=2;values[1]=1;values[3]=values[4]=recording=0;
    }
    assert(pilot_precapture_detach_v1(id));
    values[2]=0;
    FxRawBatch b;
    FxStillProfile profile={2,1,1,0,1,5,1};
    FxStillPool pool={40,2,6,1};
    id=pilot_precapture_attach_raw_v1();assert(id);
    options[0].value=1;change(options,NULL);
    for(unsigned i=0;i<5;i++) {
        uint64_t now=10*i;
        assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED,now,&b)==FX_PRE_IDLE);
        assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S1,now+1,&b)==FX_PRE_ARMED);
        assert(pilot_precapture_raw_frame_v1(id,b.ticket,1,now+2,now+2));
        values[3]=i!=0; /* AP S2 veto must still apply to native batches. */
        burst_values[0]=i!=1;
        recording=i==2;
        burst_values[4]=i!=3; /* provider alone cannot certify electronic shutter */
        FxPreResult r=pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S2,now+3,&b);
        if(i==4) {
            assert(r==FX_PRE_QUEUED && b.count==1);
            const FxRawReceipt pair[]={{1,12,FX_RAW_ARW},{1,12,FX_RAW_JPEG}};
            assert(pilot_precapture_raw_finish_v1(id,b.ticket,pair,2,now+4) && saved==1);
        } else assert(r==FX_PRE_REJECTED && !b.count && !armed && !writing);
        values[3]=recording=0;burst_values[0]=burst_values[4]=1;
    }
    assert(pilot_precapture_detach_v1(id));
}
/* CP state sampled independently from the AP shutter model. */
static uint32_t cp_s1,cp_s2,cp_mask,cp_seq,cp_busy,cp_fault,cp_count;
static unsigned cancel_read,change_read,bad_gate,s1_flip;
static PilotStatus read_stage(uint64_t a,void *dst,size_t n)
{
    const uint32_t m=0x152fe30;
    if(++cp_count==cp_fault) return PILOT_STATUS_IO;
    if(cp_count==cancel_read) pilot_precapture_cancel_v1(); /* no module lock held */
    if(cp_count==change_read) stats[13]=1;
    uint32_t data[64]={0};assert(n<=sizeof data);
    if(a==m+0x10 && n==8) {data[0]=cp_s1;data[1]=1;}
    else if((a==m+0x40 && n==144) || (a==m+0xd0 && n==132)) {
        unsigned first=a==m+0x40?0:12;
        for(unsigned i=0;i<n/12;i++) data[i*3]=((first+i==1) && cp_s1)^(s1_flip==first+i+1);
    }
    else if(a==m+0x15c && n==212) {
        data[0]=0x40b451;data[1]=cp_s2;data[2]=1;
        for(unsigned i=0;i<13;i++) data[4+4*i]=(cp_mask>>i)&1;
    } else if(a==m+0x26c && n==48) {
        data[0]=m+0x158;data[1]=m+0x288;data[8]=cp_s1;
        if(bad_gate) data[bad_gate]^=1;
    } else if(a==0x154c110 && n==4) data[0]=cp_seq;
    else if(n==48 && (a==0x1550d8c || a==0x1550dbc || a==0x1550e4c)) {
        data[1]=data[2]=(uint32_t)a+4;data[5]=data[6]=(uint32_t)a+20;
        data[11]=1;
        if(a==0x1550dbc && cp_busy) data[cp_busy]^=cp_busy==11?256:1;
    } else {
        const char *path=getenv("PILOT_PHOTO_STOCK_CP");
        assert(n==16);
        if(path) {
            FILE *f=fopen(path,"rb");assert(f);
            assert(!fseek(f,(long)(a-0x108000),SEEK_SET) && fread(data,1,n,f)==n);
            fclose(f);
        } else {
            unsigned k=0;
            for(;k<sizeof fx_cp_fields/sizeof *fx_cp_fields;k++) if(a==fx_cp_fields[k].va) break;
            assert(k<sizeof fx_cp_fields/sizeof *fx_cp_fields);
            memcpy(data,fx_cp_fields[k].expected,n);
        }
    }
    memcpy(dst,data,n);return PILOT_STATUS_OK;
}
/* Fixed metadata region only. No buffer addresses from the reads are followed. */
static unsigned dmm_reads,dmm_fail,dmm_change,dmm_bad_root,trace_stage,trace_change;
static PilotStatus read_trace(uint64_t a,void *dst,size_t n)
{
    if(a==0x1594018 || (a>=0x1da2d78 && a<0x1db2d38)) {
        if(++dmm_reads==dmm_fail) return PILOT_STATUS_IO;
        if(a==0x1594018) {
            assert(n==4);memcpy(dst,&(uint32_t){0x1da2d78+dmm_bad_root},4);
        } else {
            assert(n<=4096 && n%64==0 && a+n<=0x1db2d38);
            memset(dst,0,n);
            if(a==0x1da2d78 || a+n==0x1db2d38) {
                uint32_t hdr[]={0x50505,42,0x07020100,0x10004};
                if(dmm_change && dmm_reads>18) hdr[1]++;
                memcpy((char *)dst+(a==0x1da2d78?0:n-64),hdr,16);
                hdr[0]=0x1234;memcpy((char *)dst+64,hdr,16); /* unrelated */
                hdr[0]=0x50504;hdr[3]=0;memcpy((char *)dst+128,hdr,16); /* stale */
            }
        }
        return PILOT_STATUS_OK;
    }
    if(n==48 && (a==0x1550d8c || a==0x1550dbc || a==0x1550e4c)) {
        uint32_t v[12]={0};v[11]=1;
        if(a==0x1550dbc) { v[3]=2;v[7]=1;v[11]=trace_stage; if(trace_change && ++trace_change>2) v[3]++; }
        memcpy(dst,v,n);return PILOT_STATUS_OK;
    }
    return read_cycle_cp(a,dst,n);
}
static void trace_test(void)
{
    PilotCpMemApi cp={.struct_size=sizeof cp,.read=read_trace};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,
                  .feature_flags=PILOT_FEATURE_APPFW_MEMORY|PILOT_FEATURE_CP_MEMORY,.memory_read=read_ap,.cp_mem=&cp};
    cp_bad=cp_reads=0;
    char row[256];trace_stage=1;
    assert(cycle_point(&api,BASE,0,row,sizeof row,1)>0);
    assert(strstr(row," 0/0/0 2/1/0 0/0/0")); /* linked, zero occupancy */
    trace_stage=257;assert(cycle_point(&api,BASE,0,row,sizeof row,1)>0 && strstr(row," 2/1/1 "));
    trace_change=1;assert(!cycle_point(&api,BASE,0,row,sizeof row,1));trace_change=0;
    trace_stage=2;assert(cycle_point(&api,BASE,0,row,sizeof row,1)<0);trace_stage=1;
    assert(cycle_point(&api,BASE,0,row,5,1)<0);
    assert(!cycle_point(&api,BASE,FX_PRE_S1,row,sizeof row,1));
    cp_reads=0;cp_bad=2;assert(cycle_point(&api,BASE,0,row,sizeof row,1)<0);cp_bad=0;
    DmmSnapshot snap;
    assert(dmm_snapshot(&cp,&snap) && snap.count==2 && snap.unit[0].index==0 && snap.unit[1].index==1022);
    unsigned reads=dmm_reads;
    for(dmm_fail=1;dmm_fail<=reads;dmm_fail++) {
        dmm_reads=0;assert(!dmm_snapshot(&cp,&snap) && dmm_reads==dmm_fail);
    }
    dmm_reads=dmm_fail=0;dmm_bad_root=4;assert(!dmm_snapshot(&cp,&snap) && dmm_reads==1);
    dmm_reads=dmm_bad_root=0;dmm_change=1;assert(!dmm_snapshot(&cp,&snap));dmm_change=0;
}
static char trace_output[65536],summary[769];
static PilotStatus append_log(const PilotFileApi *file,const char *name,const void *data,size_t len)
{
    assert(file && !strcmp(name,"burst.log") && len<sizeof trace_output);
    assert(!tact_values[0] && !tact_values[1] && !stats[9] && !stats[10] && !stats[14] && !stats[15]);
    memcpy(trace_output,data,len);trace_output[len]=0;
    return PILOT_STATUS_OK;
}
static PilotStatus summary_log(const char *text)
{
    assert(strlen(text)<sizeof summary);strcpy(summary,text);return PILOT_STATUS_OK;
}
static void card_trace_test(void)
{
    PilotCpMemApi cp={.struct_size=sizeof cp,.read=read_trace};
    PilotFileApi file={.struct_size=sizeof file,.append_bytes=append_log};
    PilotLogApi log={.print=summary_log};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,.file=&file,.log=&log,
        .feature_flags=PILOT_FEATURE_APPFW_MEMORY|PILOT_FEATURE_CP_MEMORY|PILOT_FEATURE_LOG|PILOT_FEATURE_MODULE_FILES,
        .memory_read=read_ap,.cp_mem=&cp};
    CardTrace t={0};
    cp_bad=cp_reads=0;trace_stage=1;
#define SAMPLE(us) card_sample(&t,&api,BASE,(us))
    SAMPLE(1000000);assert(!t.begin && !cp_reads);
    tact_values[0]=1;simulated_cont=0;SAMPLE(1100000);
    tact_values[1]=1; /* CAP before is_s2_on */
    for(unsigned i=1;i<=13;i++) {
        simulated_cont=i;stats[2]+=2;stats[9]=1;
        SAMPLE(1100000+i*92000);assert(!*trace_output && !*summary);
    }
    tact_values[0]=tact_values[1]=0;for(unsigned i=2400000;i<3600000;i+=100000) SAMPLE(i);
    assert(!*trace_output && !*summary);
    stats[9]=0;stats[8]=stats[3]=stats[2];stats[14]=2;stats[15]=1;
    simulated_cont=99; /* stale/other counter after release must not replace the full-press sample */
    for(unsigned i=3600000;i<4400000;i+=100000) SAMPLE(i);
    assert(!*trace_output && !*summary);
    stats[14]=stats[15]=0;
    for(unsigned i=4400000;i<=5100000;i+=100000) SAMPLE(i);
    assert(strstr(trace_output,"P 2500000 2 1") && strstr(summary,"lastFull=33/13/13"));
    assert(strstr(trace_output,"HALF") && strstr(trace_output,"FULL") && strstr(trace_output,"RELEASE"));
    assert(strstr(trace_output," 48 33 3 13 13 ") && strstr(trace_output," 0/0/0 2/1/0 0/0/0 "));
    assert(strstr(summary,"full=1") && strstr(summary,"Bfull=13 ") && strstr(summary,"ContCnt=99 ExpCnt=99") && strstr(summary,"detail=0"));
    *trace_output=*summary=0;cp_bad=1;cp_reads=0;
    tact_values[1]=1;SAMPLE(5120000);
    tact_values[1]=0;for(unsigned i=5200000;i<=6100000;i+=100000) SAMPLE(i);
    assert(strstr(trace_output,"FULL") && strstr(trace_output,"CP_UNVERIFIED") && strstr(summary,"full=1"));
    *trace_output=*summary=0;cp_bad=0;cp_reads=0;burst_values[1]=1;
    tact_values[0]=1;SAMPLE(6200000);
    tact_values[0]=0;for(unsigned i=6300000;i<=7300000;i+=100000) SAMPLE(i);
    assert(!cp_reads && strstr(summary,"full=0") && !strstr(trace_output,"FULL"));
    *trace_output=*summary=0;burst_values[1]=0;trace_change=1;simulated_cont=17;
    tact_values[1]=1;SAMPLE(7400000);trace_change=0;tact_values[1]=0;
    for(unsigned i=7500000;i<=8300000;i+=100000) SAMPLE(i);
    assert(strstr(trace_output,"Q 0 32 33 17 17") && strstr(trace_output,"GAP_B 0 GAP_CYCLE"));
    assert(strstr(summary,"Bfull=0 ") && strstr(summary,"Qfull=1 "));
    /* Long media disagreement: preserve all six CAP edges and a verified
     * idle tail without treating even one unsynced sample as a CP permit. */
    *trace_output=*summary=0;cp_reads=0;slot_busy=1;
    for(unsigned i=0;i<600;i++) {
        tact_values[1]=(i%100)<32;
        stats[2]=298+(i/5)*2;stats[3]=stats[2]-2;stats[9]=1;
        SAMPLE(9000000+i*50000);
    }
    assert(!cp_reads && !*trace_output && !*summary && t.used<12000);
    slot_busy=stats[9]=0;stats[3]=stats[8]=stats[2];
    for(unsigned i=0;i<=6;i++) SAMPLE(39000000+i*100000);
    assert(strstr(trace_output,"v=4") && strstr(trace_output,"REC 0 AP_BEFORE MEDIA 8 0 0 0 1 0 0 0 1"));
    assert(strstr(trace_output,"UNSYNC 0 298 296 0 0 1 0 0 0"));
    assert(strstr(trace_output,"DRAIN 30600000 30000000 24 536 0 536"));
    assert(strstr(summary,"full=6 ") && strstr(summary,"Bfull=0 ") && strstr(summary,"dropped=0 "));
    stats[2]=stats[3]=stats[8]=298;
    *trace_output=*summary=0;
    tact_values[0]=1;SAMPLE(41000000);
    still_busy=tact_values[1]=1;SAMPLE(41100000);SAMPLE(41200000);
    assert(strstr(t.data,"X 100000 33 17 17") && !strstr(t.data,"X 200000"));
    assert(!t.full_points && !t.partial_full && !t.quiet);
    still_busy=tact_values[0]=tact_values[1]=0;
#undef SAMPLE
}
static void stage_test(void)
{
    static const PilotCpMemApi cp={.struct_size=sizeof cp,.read=read_stage};
    assert(!fx_cp_boundary(&camera,BASE,0));
    camera.feature_flags|=PILOT_FEATURE_CP_MEMORY;camera.cp_mem=&cp;
    assert(fx_cp_boundary(&camera,BASE,0));
    assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));
    cp_s1=1;assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));
    tact_values[0]=1;cp_count=0;assert(fx_cp_boundary(&camera,BASE,FX_PRE_S1));
    unsigned total=cp_count;
    for(cp_fault=1;cp_fault<=total;cp_fault++) {
        cp_count=0;assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));
        assert(cp_count==cp_fault);
    }
    cp_fault=0;
    for(unsigned i=0;i<13;i++) {cp_mask=1u<<i;assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));}
    cp_mask=0;
    for(s1_flip=1;s1_flip<=23;s1_flip++) assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));
    s1_flip=0;cp_s2=1;assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));cp_s2=0;
    const unsigned bad_gate_indices[]={1,3,5,8,9,10,11};
    for(unsigned i=0;i<sizeof bad_gate_indices/sizeof *bad_gate_indices;i++) {
        bad_gate=bad_gate_indices[i];assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));
    }
    bad_gate=0;
    cp_seq=65536;assert(!fx_cp_boundary(&camera,BASE,FX_PRE_S1));cp_seq=0;
    cp_s1=tact_values[0]=0;
    const unsigned bad[]={1,2,3,5,6,7,9,11};
    for(unsigned i=0;i<sizeof bad/sizeof *bad;i++) {
        cp_busy=bad[i];assert(!fx_cp_boundary(&camera,BASE,0));
    }
    cp_busy=0;assert(fx_cp_boundary(&camera,BASE,0));
}

static unsigned io_count[FX_RAW_IDLE+1];
static int observe_io(void *ctx,FxRawOp op,const FxRawBatch *b)
{
    assert(ctx==stats && b->ticket);
    ++io_count[op];
    return 1;
}
static void boundary_test(void)
{
    FxStillProfile profile={2,1,1,0,1,5,1};
    FxStillPool pool={40,2,6,1};
    FxRawBatch b;
    uint64_t id=pilot_precapture_attach_raw_io_v1(observe_io,stats),now=100;
    assert(id);
    options[0].value=1;change(options,NULL);
#define POLL(keys) (cp_s1=tact_values[0]=!!((keys)&FX_PRE_S1), \
    pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|(keys),++now,&b))
    for(unsigned i=2;i<16;i++) {
        assert(POLL(0)==FX_PRE_IDLE);
        stats[i]^=1;
        assert(POLL(FX_PRE_S1)==FX_PRE_REJECTED && !b.ticket && !raw.owner);
        stats[i]^=1;
        assert(POLL(FX_PRE_S1)==FX_PRE_WAIT_RELEASE);
    }
    assert(!io_count[FX_RAW_BEGIN]);
    for(unsigned i=0;i<3;i++) {
        assert(POLL(0)==FX_PRE_IDLE);
        cp_count=0;
        if(!i) cancel_read=2;
        if(i==1) change_read=3;
        if(i==2) cp_fault=4;
        assert(POLL(FX_PRE_S1)==FX_PRE_REJECTED && !raw.owner && !b.ticket);
        if(cp_fault) assert(cp_count==cp_fault);
        assert(!io_count[FX_RAW_BEGIN] && !io_count[FX_RAW_ABORT]);
        cancel_read=change_read=cp_fault=stats[13]=0;
    }
    cp_busy=7;
    assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_REJECTED && !io_count[FX_RAW_BEGIN]);
    cp_busy=0;
    assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
    stats[2]+=2;stats[9]=1; /* live work must not veto its own frames */
    ++now;assert(pilot_precapture_raw_frame_v1(id,b.ticket,1,now,now));
    assert(POLL(FX_PRE_S1)==FX_PRE_ARMED);
    assert(POLL(0)==FX_PRE_REJECTED && io_count[FX_RAW_ABORT]==1);
    stats[9]=0;
    assert(!pilot_precapture_raw_drain_v1(id) && !pilot_precapture_detach_v1(id));
    stats[3]+=2;stats[8]+=2;stats[10]=1;
    assert(!pilot_precapture_raw_drain_v1(id));
    stats[10]=0;stats[6]=28;
    assert(!pilot_precapture_raw_drain_v1(id));
    stats[6]=24;stats[2]=stats[3]=stats[8]=0;
    assert(!pilot_precapture_raw_drain_v1(id)); /* apparent reset, balanced but older */
    stats[2]=stats[3]=stats[8]=300;
    cp_busy=11;assert(!pilot_precapture_raw_drain_v1(id) && !io_count[FX_RAW_IDLE]);cp_busy=0;
    assert(pilot_precapture_raw_drain_v1(id) && io_count[FX_RAW_ABORT]==1);
    assert(POLL(FX_PRE_S1)==FX_PRE_WAIT_RELEASE);
    assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
    ++now;assert(pilot_precapture_raw_frame_v1(id,b.ticket,2,now,now));
    stats[5]=values[3]=1;
    assert(POLL(FX_PRE_S2)==FX_PRE_QUEUED && io_count[FX_RAW_SUBMIT]==1);
    const FxRawReceipt pair[]={{2,45,FX_RAW_ARW},{2,45,FX_RAW_JPEG}};
    assert(pilot_precapture_raw_finish_v1(id,b.ticket,pair,2,++now));
    assert(!pilot_precapture_raw_drain_v1(id));
    stats[5]=values[3]=0;
    for(unsigned i=11;i<=15;i++) {
        stats[i]=1;
        unsigned idle=io_count[FX_RAW_IDLE];
        assert(!pilot_precapture_raw_drain_v1(id) && io_count[FX_RAW_IDLE]==idle);
        stats[i]=0;
    }
    assert(pilot_precapture_raw_drain_v1(id));
    assert(io_count[FX_RAW_SUBMIT]==1 && io_count[FX_RAW_ABORT]==1);
    /* Pre-S2 native retention may own RAW, not have submitted card writes. */
    const unsigned media[]={4,5,9,10,11,12,13,14,15};
    for(unsigned i=0;i<sizeof media/sizeof *media;i++) {
        assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
        stats[2]+=2;
        ++now;assert(pilot_precapture_native_frame_v1(id,b.ticket,&(FxRawIdentity){5,0,0,50},now,now));
        stats[media[i]]=1;
        if(i==0) {
            ++now;assert(!pilot_precapture_native_frame_v1(id,b.ticket,&(FxRawIdentity){5,1,1,51},now,now));
        } else {
            values[3]=i==1;
            assert(POLL(i==1?FX_PRE_S2:FX_PRE_S1)==FX_PRE_REJECTED && !b.count);
            values[3]=0;
        }
        assert(!armed && !writing && io_count[FX_RAW_SUBMIT]==1 && io_count[FX_RAW_ABORT]==i+2);
        cp_s1=tact_values[0]=0;stats[media[i]]=0;stats[3]+=2;stats[8]+=2;
        assert(pilot_precapture_raw_drain_v1(id));
    }
    /* Even if the last read succeeded, registration starting in the wait
     * interval must prevent the first and only submission. */
    const FxRawIdentity late={6,0,0,62};
    assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
    uint64_t ticket=b.ticket;
    assert(pilot_precapture_native_exposed_v1(id,ticket,&late,now,now));
    values[3]=1;
    assert(POLL(FX_PRE_S2)==FX_PRE_WAIT_READ && !b.count);
    assert(pilot_precapture_native_ready_v1(id,ticket,&late,++now));
    stats[12]=1;
    assert(POLL(FX_PRE_S2)==FX_PRE_REJECTED && !writing && raw.owner && io_count[FX_RAW_SUBMIT]==1);
    stats[12]=values[3]=0;
    assert(pilot_precapture_raw_drain_v1(id));
    assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
    assert(pilot_precapture_native_frame_v1(id,b.ticket,&late,now,now));
    tact_values[0]=tact_values[1]=1;
    assert(pilot_precapture_raw_sample_v1(id,&profile,&pool,FX_PRE_REQUIRED|FX_PRE_S1|FX_PRE_S2,
                                          now,&b)==FX_PRE_REJECTED && !raw.awaiting_origin);
    cp_s1=tact_values[0]=tact_values[1]=0;
    assert(pilot_precapture_raw_drain_v1(id));
    /* Body trace: LOCK+CAP arrived while full was still zero, including
     * both subsequent alloc samples (+34144, +66500 us). Never slide S2
     * forward to the later ownership confirmation or take CAP as a grant. */
    for(unsigned fault=0;fault<7;fault++) {
        assert(POLL(0)==FX_PRE_IDLE && POLL(FX_PRE_S1)==FX_PRE_ARMED);
        ticket=b.ticket;
        assert(pilot_precapture_native_frame_v1(id,ticket,&late,now,now));
        tact_values[0]=tact_values[1]=1;
        unsigned full=FX_PRE_S1|FX_PRE_S2;
        unsigned submitted=io_count[FX_RAW_SUBMIT];
        assert(POLL(full)==FX_PRE_WAIT_ORIGIN && !b.ticket && !armed && writing);
        uint64_t edge=now;
        now=edge+34143;assert(POLL(full)==FX_PRE_WAIT_ORIGIN && !b.count);
        now=edge+66499;assert(POLL(full)==FX_PRE_WAIT_ORIGIN);
        assert(!pilot_precapture_native_finish_v1(id,ticket,NULL,0,NULL,0,now));
        assert(!pilot_precapture_native_frame_v1(id,ticket,&late,now,now));
        assert(io_count[FX_RAW_SUBMIT]==submitted);
        values[3]=1;
        if(fault==1) values[4]=1;
        if(fault==2) tact_values[1]=0;
        if(fault==3) now=edge+500000;
        if(fault==4) {values[3]=0;full=0;}
        if(fault==5) recording=1;
        if(fault==6) stats[11]=1;
        if(!fault) {
            assert(POLL(full)==FX_PRE_QUEUED && b.ticket==ticket && b.trigger_us==edge && b.count==1);
            assert(POLL(full)==FX_PRE_WAIT_RELEASE && io_count[FX_RAW_SUBMIT]==submitted+1);
            pilot_precapture_cancel_v1();
        } else assert(POLL(full)==FX_PRE_REJECTED && !writing && io_count[FX_RAW_SUBMIT]==submitted);
        cp_s1=tact_values[0]=tact_values[1]=values[3]=values[4]=stats[11]=recording=0;
        assert(pilot_precapture_raw_drain_v1(id));
    }
    assert(pilot_precapture_detach_v1(id));
#undef POLL
}
static unsigned char *read_jpeg(const char *input,size_t *size)
{
    FILE *fp=fopen(input,"rb");assert(fp && !fseek(fp,0,SEEK_END));
    long len=ftell(fp);assert(len>100 && len<LIMIT);rewind(fp);
    *size=(size_t)len;
    unsigned char *data=malloc(*size);assert(data && fread(data,1,*size,fp)==*size);fclose(fp);
    return data;
}
static void jpeg_test(char **inputs,const char *dir,unsigned w,unsigned h)
{
    size_t len;
    unsigned char *data=read_jpeg(inputs[0],&len);
    assert(fx_main_jpeg(data,len,w,h) && !fx_main_jpeg(data,len,w+1,h));
    for(size_t i=0;i<len && i<800;i++) assert(!fx_main_jpeg(data,i,w,h));
    assert(!fx_main_jpeg(data,len-1,w,h));
    int fd=open(dir,O_DIRECTORY|O_RDONLY);assert(fd>=0 && pilot_precapture_bind_dir_v1(fd));
    assert(!pilot_precapture_attach_jpeg_v1(0,h) && !pilot_precapture_attach_jpeg_v1(w,65536));
    uint64_t id=pilot_precapture_attach_jpeg_v1(w,h);assert(id);
    options[0].value=1;change(options,NULL);assert(enabled);
    uint64_t t=arm(id,10);
    FxPrePart p[]={{data,1},{data+1,len-2},{data+len-1,1}};
    assert(pilot_precapture_parts_v1(id,t,p,3,12,12));
    assert(!pilot_precapture_parts_v1(id,t,p,2,13,13) && failed && !count && !armed);
    t=arm(id,20);
    assert(pilot_precapture_parts_v1(id,t,p,3,22,22));
    uint64_t ticket;
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED,23,&ticket)==FX_PRE_IDLE && !count);
    t=arm(id,30);
    for(int i=0;i<3;i++) {
        size_t n;
        unsigned char *src=read_jpeg(inputs[i],&n);
        FxPrePart frame[]={{src,1},{src+1,n-2},{src+n-1,1}};
        assert(pilot_precapture_parts_v1(id,t,frame,3,32+i,32+i));
        free(src); /* the writer cannot rely on the producer's storage */
    }
    assert(pilot_precapture_parts_v1(id,t,p,3,35,35)); /* same clock tick as S2 */
    values[3]=1;
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED|FX_PRE_S2,35,&ticket)==FX_PRE_QUEUED);
    assert(!pilot_precapture_parts_v1(id,t,p,3,34,36));
    FxPreStatus st;
    do { usleep(1000); assert(pilot_precapture_status_v1(&st)); } while(st.writing);
    assert(st.saved==3 && !st.failed && !st.bytes);
    assert(pilot_precapture_detach_v1(id));
    values[3]=0;
    assert(pilot_precapture_bind_dir_v1(fd));id=pilot_precapture_attach_jpeg_v1(w,h);assert(id);
    options[0].value=1;change(options,NULL);t=arm(id,30);
    assert(pilot_precapture_parts_v1(id,t,p,3,32,32));
    values[3]=1;
    assert(pilot_precapture_sample_v1(id,FX_PRE_REQUIRED|FX_PRE_S2,35,&ticket)==FX_PRE_QUEUED);
    do { usleep(1000); assert(pilot_precapture_status_v1(&st)); } while(st.writing);
    assert(!st.saved && st.failed && pilot_precapture_detach_v1(id));close(fd);free(data);
}
int main(int argc,char **argv)
{
    alarm(15);
    const char *path=getenv("PILOT_PHOTO_STOCK_ELF");
    if(path) { stock=fopen(path,"rb");assert(stock); }
    cycle_test();trace_test();if(getenv("PILOT_PHOTO_STOCK_CP")) card_trace_test();
    calls=0;ap_test();interlock_test();stage_test();boundary_test();
    puts("OK: photo AP field widths, getter fingerprints, double reads, shutter and RAW start/drain veto");
    assert(argc==1 || argc==7);
    if(argc==7) jpeg_test(argv+1,argv[4],atoi(argv[5]),atoi(argv[6]));
    if(stock) fclose(stock);
    return 0;
}
