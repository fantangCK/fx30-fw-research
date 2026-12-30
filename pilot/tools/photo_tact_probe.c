/* One-shot Pilot SDB diagnostic, not a boot module. No file writes,
 * callbacks or shutter input. Default is AP-only. Explicit CP modes
 * also read fixed FX30 6.01 CP metadata; no pointer following or image data.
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

#include "../modules/precapture/still_cycle.h"
#include "photo_dmm_probe.h"

FX_PUBLIC int sdb_probe_main(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    int burst=arg && !strcmp(arg,"burst"),pool=arg && !strcmp(arg,"pool");
    int cycle=burst || (arg && !strcmp(arg,"cycle")),check=arg && !strcmp(arg,"check");
    int stage=arg && !strcmp(arg,"stage");
    if(!out || cap<256 || (arg && *arg && !cycle && !check && !stage && !pool)) return -1;
    *out=0;
    uintptr_t base=fx_photo_appfw_base();
    if(!base || fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY ||
       !fx_photo_hi_plus(api,base)) return -2;
    FxPhotoLedger baseline;
    if(stage || pool || burst) {
        FxPhotoLedger end;
        FxPhotoAp ap;
        uint64_t begin=probe_us();
        if(!begin || !fx_photo_ap_read(api,base,&ap) || !fx_photo_allows(&ap,0) || ap.user_af ||
           !fx_photo_quiet(api,base,&baseline) || !fx_cp_boundary(api,base,0) ||
           !fx_photo_quiet(api,base,&end) || memcmp(&baseline,&end,sizeof end) ||
           !fx_photo_hi_plus(api,base) || fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY) return -6;
        uint64_t stop=probe_us();
        if(stop<begin || stop-begin>500000) return -7;
        if(pool) return pool_report(api,base,&end,out,cap);
        if(stage) {
            snprintf(out,cap,"END released=1 candidates=0 read=0 afterread=0 devinit=0 elapsed_us=%u\n",
                     (unsigned)(stop-begin));
            return 0;
        }
    }
    if((cycle || check) && (!fx_photo_quiet(api,base,&baseline) || !cycle_verified(api))) return -5;
    char row[224],previous[224]={0};
    size_t used=0;
    uint64_t start=probe_us(),last=start,max_gap=0;
    if(!start) return -3;
    unsigned points=0,gaps=0,consecutive=0;
    const char *status="END";
    uint64_t pressed=0,next=0;
    unsigned sampled_keys=0,valid_half=0,valid_full=0,valid_release=0;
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
            if(!next || (burst && keys!=sampled_keys) || ((pressed || check) && now>=next)) {
                if(cap-used<sizeof row+192) {status="LIMIT";break;}
                int result=cycle_point(api,base,keys,row,sizeof row,burst);
                if(result<0 || (!i && !result)) {status=row;break;}
                uint64_t end=probe_us();
                if(end<now || end-now>150000) {status="CP_LATENCY";break;}
                int len=snprintf(out+used,cap-used,"%c %u %u %u %s\n",burst?'B':'C',(unsigned)(now-start),
                                 (unsigned)(end-start),keys,row);
                if(len<0 || (size_t)len>=cap-used) return -4;
                used+=(size_t)len;
                if(burst && result>0) {
                    if(!valid_full && keys==FX_PRE_S1) valid_half++;
                    if(keys&FX_PRE_S2) valid_full++;
                    valid_release=!keys && pressed;
                }
                sampled_keys=keys;
                next=end+(burst && (keys&FX_PRE_S2)?40000u:120000u);
            }
        }
        long interval=cycle && !pressed?100000000L:20000000L;
        if(nanosleep(&(struct timespec){.tv_nsec=interval},NULL)) {status="INTERRUPTED";break;}
    }
    if(burst && !strcmp(status,"END")) {
        FxPhotoLedger end;
        if(!valid_half || !valid_release || sampled_keys) status="INCOMPLETE";
        else if(!fx_photo_hi_plus(api,base) || !fx_photo_quiet(api,base,&end) ||
                end.capacity!=baseline.capacity || !fx_cp_boundary(api,base,0)) status="END_UNVERIFIED";
        else if(!valid_full) status="HALF_ONLY";
    }
    /* Retain earlier observations on a stopped trace, never turn it into
     * a successful full cycle. No automatic restart or inference of release. */
    snprintf(out+used,cap-used,"%s points=%u gaps=%u last_us=%u max_gap_us=%u\n",
             status,points,gaps,(unsigned)(last-start),(unsigned)max_gap);
    return 0;
}
