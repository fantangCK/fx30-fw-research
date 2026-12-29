/* One-shot Pilot SDB diagnostic, not a boot module. No file writes,
 * callbacks or shutter input. Default is AP-only. Explicit check/cycle modes
 * also read fixed FX30 6.01 CP counters; no pointers, MMIO or image data.
 * Output is change-only: time_us, LOCK, CAP, AF, S2, origin, allowed,
 * image_shoot, still_shoot, alloc, free, pending1, pending2. */
#define _GNU_SOURCE
#include <time.h>
#include "../modules/precapture/still_diag.h"
#include "../modules/precapture/still_cp.h"

static uint64_t probe_us(void)
{
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now)) return 0;
    return (uint64_t)now.tv_sec*1000000u+now.tv_nsec/1000u;
}

/* The host first checks the installed CP route with capture_plan(). Also
 * verify the local consumers/producers of both data blocks on each run. */
static int cycle_verified(const PilotApi *api)
{
    static const struct { uint32_t va; unsigned char code[16]; } anchors[]={
        {0x42860e,{0x47,0xf6,0x38,0x0a,0x04,0x46,0xc0,0xf2,0x54,0x1a,0xda,0xf8,0x00,0x00,0x3b,0xf2}},
        {0x42866a,{0xd8,0xf8,0x00,0x00,0x1a,0x68,0x46,0x1e,0x96,0x42,0x01,0xd3,0x56,0x1c,0x1e,0x60}},
        {0x4297ba,{0x47,0xf6,0x44,0x00,0xc0,0xf2,0x54,0x10,0xd0,0xf8,0x00,0x90,0x47,0xf6,0x38,0x00}},
        {0x44d2c0,{0x4a,0xf6,0x64,0x30,0x44,0xf2,0x15,0x01,0x01,0x22,0xc0,0xf2,0x55,0x10,0x03,0x60}}
    };
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api ||
       !(api->feature_flags&PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
       api->cp_mem->struct_size<offsetof(PilotCpMemApi,write) || !api->cp_mem->read) return 0;
    for(size_t i=0;i<sizeof anchors/sizeof *anchors;i++) {
        unsigned char code[16];
        if(api->cp_mem->read(anchors[i].va,code,sizeof code)!=PILOT_STATUS_OK ||
           memcmp(code,anchors[i].code,sizeof code)) return 0;
    }
    return 1;
}
/* The AP row before this function supplies keys. Fence the CP observation
 * with a second key reading. Any change is a gap, not a new exposure. */
static int cycle_point(const PilotApi *api,uintptr_t base,unsigned keys,char *row,size_t n)
{
    uint32_t seq[2][6],tick[2],media[2][4];
    if(fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY || !fx_photo_hi_plus(api,base))
        return tact_label(row,n,"CYCLE_MODE",-1);
    for(unsigned i=0;i<2;i++)
        if(api->cp_mem->read(0x1547838,seq[i],sizeof seq[i])!=PILOT_STATUS_OK ||
           api->cp_mem->read(0x155ab64,&tick[i],sizeof tick[i])!=PILOT_STATUS_OK)
            return tact_label(row,n,"CP_READ",-1);
    uint32_t k[2][2];
    if(!fx_photo_read_pair(api,base,stat_fields+9,4,media[0],media[1]) ||
       !fx_photo_read_pair(api,base,tact_fields,2,k[0],k[1]) ||
       fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY)
        return tact_label(row,n,"CYCLE_GUARD",-1);
    for(unsigned i=0;i<2;i++) {
        if(k[i][0]>1 || k[i][1]>1 || media[i][0]>1 || media[i][1]>1)
            return tact_label(row,n,"CYCLE_INVALID",-1);
        if(k[i][0]*FX_PRE_S1+k[i][1]*FX_PRE_S2!=keys) return tact_label(row,n,"GAP_KEYS",0);
    }
    if(memcmp(seq[0],seq[1],sizeof seq[0]) || tick[0]!=tick[1] || memcmp(media[0],media[1],sizeof media[0]))
        return tact_label(row,n,"GAP_CYCLE",0);
    int len=snprintf(row,n,"%u %u %u %u %u %u %u %u %u",seq[0][0],seq[0][1],seq[0][3],seq[0][5],
                     tick[0],media[0][0],media[0][1],media[0][2],media[0][3]);
    return len>0 && (size_t)len<n?len:-1;
}

FX_PUBLIC int sdb_probe_main(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    int cycle=arg && !strcmp(arg,"cycle"),check=arg && !strcmp(arg,"check");
    int stage=arg && !strcmp(arg,"stage");
    if(!out || cap<256 || (arg && *arg && !cycle && !check && !stage)) return -1;
    *out=0;
    uintptr_t base=fx_photo_appfw_base();
    if(!base || fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY ||
       !fx_photo_hi_plus(api,base)) return -2;
    FxPhotoLedger baseline;
    if(stage) {
        FxPhotoLedger end;
        uint64_t begin=probe_us();
        if(!begin || !fx_photo_quiet(api,base,&baseline) || !fx_cp_boundary(api,base,0) ||
           !fx_photo_quiet(api,base,&end) || memcmp(&baseline,&end,sizeof end) ||
           !fx_photo_hi_plus(api,base) || fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY) return -6;
        uint64_t stop=probe_us();
        if(stop<begin || stop-begin>500000) return -7;
        snprintf(out,cap,"END released=1 candidates=0 read=0 afterread=0 devinit=0 elapsed_us=%u\n",
                 (unsigned)(stop-begin));
        return 0;
    }
    if((cycle || check) && (!fx_photo_quiet(api,base,&baseline) || !cycle_verified(api))) return -5;
    char row[96],previous[96]={0};
    size_t used=0;
    uint64_t start=probe_us(),last=start,max_gap=0;
    if(!start) return -3;
    unsigned points=0,gaps=0,consecutive=0;
    const char *status="END";
    uint64_t pressed=0,next=0;
    for(unsigned i=0;i<(cycle?1500u:500u);i++) {
        uint64_t now=probe_us();
        if(now<last || now-last>500000) {status="CLOCK_GAP";break;}
        if(cycle && !pressed && now-start>=75000000) {status="NO_PRESS";break;}
        if(cycle && pressed && now-pressed>=10000000) break;
        if(!cycle && now-start>=(check?1200000u:10000000u)) break;
        if(now-last>max_gap) max_gap=now-last;
        last=now;
        int rc=tact_point(api,base,row,sizeof row);
        if(rc<0) {status=row;break;}
        if(!i && !rc && (cycle || check)) {status="BASELINE_GAP";break;}
        if(!rc) { ++gaps; ++consecutive; }
        else { ++points; consecutive=0; }
        if(strcmp(row,previous)) {
            if(cap-used<sizeof row+128) {status="LIMIT";break;}
            int len=snprintf(out+used,cap-used,"%u %s\n",(unsigned)(now-start),row);
            if(len<0 || (size_t)len>=cap-used) return -4;
            used+=(size_t)len;
            strcpy(previous,row);
        }
        if(consecutive>=3) {status="REPEATED_GAP";break;}
        if((cycle || check) && rc>0) {
            unsigned keys=(row[0]=='1'?FX_PRE_S1:0)|(row[2]=='1'?FX_PRE_S2:0);
            if(!i && keys) {status="NOT_RELEASED";break;}
            if(keys && !pressed) {pressed=now;next=0;}
            if(!next || ((pressed || check) && now>=next)) {
                if(cap-used<sizeof row+192) {status="LIMIT";break;}
                int result=cycle_point(api,base,keys,row,sizeof row);
                if(result<0 || (!i && !result)) {status=row;break;}
                uint64_t end=probe_us();
                if(end<now || end-now>150000) {status="CP_LATENCY";break;}
                int len=snprintf(out+used,cap-used,"C %u %u %u %s\n",(unsigned)(now-start),
                                 (unsigned)(end-start),keys,row);
                if(len<0 || (size_t)len>=cap-used) return -4;
                used+=(size_t)len;
                next=end+120000;
            }
        }
        long interval=cycle && !pressed?100000000L:20000000L;
        if(nanosleep(&(struct timespec){.tv_nsec=interval},NULL)) {status="INTERRUPTED";break;}
    }
    /* Retain earlier observations on a stopped trace, never turn it into
     * a successful full cycle. No automatic restart or inference of release. */
    snprintf(out+used,cap-used,"%s points=%u gaps=%u last_us=%u max_gap_us=%u\n",
             status,points,gaps,(unsigned)(last-start),(unsigned)max_gap);
    return 0;
}
