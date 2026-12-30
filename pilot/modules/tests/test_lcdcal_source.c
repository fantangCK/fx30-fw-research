// SPDX-License-Identifier: GPL-3.0-only
/* CP source simulator. Optional argv[1] supplies actual code/table bytes. */
#ifdef PILOT_LCDCAL_LIVE_LAB
#define _GNU_SOURCE
static long long fake_time;
static void advance(int);
#define LIVE_NOW() fake_time
#define LIVE_SLEEP(ms) advance(ms)
#endif
#include <assert.h>
#include <stdio.h>
#include "../lcdcal/pilot_lcdcal.c"

static FILE *image;
static unsigned reads,fail,alter;
static uint32_t route[]={1,3,3,3,3}, desc[]={48,48,1,1}, pending;
static uint32_t extra;
static uint8_t raw[0x198], flags[16]={1,1};
static PilotStatus sample(uint64_t addr,void *out,size_t n)
{
    assert(!(addr%4) && !(n%4) && n<=PILOT_CP_MEM_TRANSFER_MAX);
    if(++reads==fail) return PILOT_STATUS_IO;
    memset(out,0,n);
    if(addr<0x1180000) {
        if(image) {
            assert(!fseek(image,(long)addr-0x108000,SEEK_SET) && fread(out,1,n,image)==n);
        } else {
            unsigned i=0;
            while(i<sizeof lcd_signatures/sizeof *lcd_signatures && lcd_signatures[i].va!=addr) ++i;
            assert(i<sizeof lcd_signatures/sizeof *lcd_signatures && n==sizeof lcd_signatures[i].words);
            memcpy(out,lcd_signatures[i].words,n);
        }
    } else if(addr==0x15862d0) { assert(n==sizeof route); memcpy(out,route,n); }
    else if(addr==0x1d69b78) { assert(n==sizeof desc); memcpy(out,desc,n); }
    else if(addr==0x1d9a344) { assert(n==8); *(uint8_t *)out=100; }
    else if(addr==0x1d9a3e0) { assert(n==4); memcpy(out,&pending,n); }
    else if(addr==0x1d69ee8+0x53e4) ((uint8_t *)out)[2]=1;
    else if(addr==0x1d69ee8+0x82ac) { assert(n==sizeof flags); memcpy(out,flags,n); }
    else if(addr==0x1d69ee8+0x54d4) { assert(n==sizeof raw); memcpy(out,raw,n); }
    else if(addr==0x1d9a708) { assert(n==4); memcpy(out,&extra,n); }
    else assert(addr==0x16160b4 || addr==0x1616254);
    if(reads==alter) ((uint8_t *)out)[0]^=1;
    return PILOT_STATUS_OK;
}
/* Read-only API fixture for a stable AP and transitions during the sample. */
#define BASE ((uintptr_t)0x10000000)
static unsigned hdmi,rec,passes,drop;
#ifdef PILOT_LCDCAL_LIVE_LAB
static uint32_t bad_field,top_id,top_copy,corrupt_ap,view_mode=2;
#endif
static PilotStatus ap_read(uintptr_t addr,void *out,size_t n)
{
    uint32_t off=addr-BASE;
    const uint32_t leaves[]={0x293dae8,0x293db10,0x2944114,0x294413c};
    const uint32_t cells[]={0x8322c18,0x8322c28,0x8364da4,0x8364db4};
    const uint32_t last[]={0x911b6000,0x911ba000,0x91219000,0x9121d000};
    for(int i=0;i<4;i++) {
        if(off==leaves[i]) {
            uint32_t words[]={i<2?0xf002c700:0x9002c6e0,0x91150000,
                              i<2?0x91440800:0x91451000,last[i],0xd65f03c0};
            assert(n==sizeof words); memcpy(out,words,n); return PILOT_STATUS_OK;
        }
        if(off==cells[i]) {
            uint32_t value=(i>=2)^rec;
            assert(n==4); memcpy(out,&value,n); return PILOT_STATUS_OK;
        }
    }
    const uint32_t descs[]={0x4a4e870,0x4a5d4d8,0x4a63130},ids[]={0x2e4,0xd22,0x1056};
    const uint32_t outputs[]={0x82310e0,0x8347764,0x8369880};
    for(int i=0;i<3;i++) {
        if(off==descs[i]) {
            uint64_t words[]={ids[i],0,0,outputs[i]-0x8220540,4};
            assert(n==sizeof words); memcpy(out,words,n); return PILOT_STATUS_OK;
        }
        if(off==outputs[i]) {
            uint32_t value=i==0?(hdmi || ++passes==drop):i==1;
            assert(n==4); memcpy(out,&value,n); return PILOT_STATUS_OK;
        }
    }
#ifdef PILOT_LCDCAL_LIVE_LAB
    if(off==0x4a628e8) {
        uint64_t words[]={0x10000101bull,1,0,0x148f70,4};
        assert(n==sizeof words); memcpy(out,words,n); return PILOT_STATUS_OK;
    }
    if(off==0x83694b0) {
        uint32_t pair[]={top_id,top_copy};
        assert(n==sizeof pair); memcpy(out,pair,n); return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<sizeof live_code/sizeof *live_code;i++) if(off==live_code[i].va) {
        assert(n==sizeof live_code[i].words); memcpy(out,live_code[i].words,n);
        if(corrupt_ap) *(uint8_t *)out^=1;
        return PILOT_STATUS_OK;
    }
    for(unsigned i=0;i<sizeof live_fields/sizeof *live_fields;i++) {
        if(off==live_fields[i].desc && off) {
            uint64_t words[]={live_fields[i].id|((uint64_t)live_fields[i].kind<<32),0,0,live_fields[i].cell-0x8220540,live_fields[i].size};
            assert(n==sizeof words); memcpy(out,words,n); return PILOT_STATUS_OK;
        }
        if(off==live_fields[i].cell) {
            uint32_t value=view_mode==4?live_fields[i].photo:live_fields[i].value;
            if(off==0x822ad98) value=view_mode;
            assert(n==live_fields[i].size); memcpy(out,&value,n);
            if(off==bad_field) *(uint8_t *)out^=1;
            return PILOT_STATUS_OK;
        }
    }
#endif
    assert(0); return PILOT_STATUS_RANGE;
}
static void simulate_menu(void)
{
    observer=(PilotApi){.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof observer,
                        .feature_flags=PILOT_FEATURE_APPFW_MEMORY,.memory_read=ap_read};
    cp_reader=sample;
    Profile p={.state=PRESENT,.edit={[RED]=6}};
    reads=0; check_source(&p,BASE);
    assert(!strcmp(scope[1].action_text,"Simulated only") && !strcmp(scope[2].action_text,"512 -> 573"));
    assert(!strcmp(scope[3].action_text,"640 -> 640") && !strcmp(scope[4].action_text,"1 / 156"));
    p.edit[RED]=0; check_source(&p,BASE); assert(!strcmp(scope[4].action_text,"0 / 156"));
    reads=0; hdmi=1; check_source(&p,BASE); assert(!reads && !strcmp(scope[2].action_text,"--"));
    hdmi=0; rec=1; check_source(&p,BASE); assert(!reads && !strcmp(scope[4].action_text,"--"));
    rec=0; passes=0; drop=2; check_source(&p,BASE);
    assert(reads && !strcmp(scope[1].action_text,"Source rejected") && !strcmp(scope[3].action_text,"--"));
    puts("OK: LCD dry run 512 -> 573, neutral 0/156; HDMI, REC and late output change vetoed");
}
#ifdef PILOT_LCDCAL_LIVE_LAB
#include "lcdcal_live_fixture.inc"
#endif
int main(int argc,char **argv)
{
    if(argc==2) { image=fopen(argv[1],"rb"); assert(image); }
    Calibration base={.matrix={512,0,0,0,512,0,0,0,512}}, actual;
    memcpy(raw,base.matrix,18);
    for(int c=0;c<3;c++) {
        for(int i=0;i<=48;i++) base.curve[c][i]=1280*i/48;
        memcpy(raw+0x56+c*0x70,base.curve[c],98);
    }
    assert(lcd_read_source(sample,&actual) && !memcmp(&base,&actual,sizeof base));
    unsigned n=reads;
    for(unsigned i=1;i<=n;i++) {
        reads=0; fail=i; assert(!lcd_read_source(sample,&actual));
    }
    fail=0; reads=0; alter=1; assert(!lcd_read_source(sample,&actual));
    reads=0; alter=n; assert(!lcd_read_source(sample,&actual));
    reads=0; alter=n-1; assert(!lcd_read_source(sample,&actual)); /* valid but changed matrix */
    alter=0; pending=1; assert(!lcd_read_source(sample,&actual));
    pending=0; route[0]=0; assert(!lcd_read_source(sample,&actual));
    route[0]=1; desc[3]=0; assert(!lcd_read_source(sample,&actual));
    desc[3]=1; flags[13]=1; assert(!lcd_read_source(sample,&actual));
    flags[13]=0; raw[0x56+2*0x70+96]=1; assert(!lcd_read_source(sample,&actual));
    assert(!memcmp(&base,&actual,sizeof base));
    raw[0x56+2*0x70+96]=0; simulate_menu();
#ifdef PILOT_LCDCAL_LIVE_LAB
    test_live(base);
#endif
    if(image) fclose(image);
    puts("OK: LCD CP source, aligned reads, signature, double snapshot, route and curve vetoes");
}
