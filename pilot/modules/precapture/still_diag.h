#pragma once
/* Diagnostic only: shared by the one-shot probe and opt-in trace build. */
#include "still_ap.h"
#include "movie_input.h"

/* Positive: one agreed row. Zero: a transition, never a usable reading.
 * Negative: stop now. Do not retry a lost REC guard, mode, or read. */
static inline int tact_label(char *row,size_t n,const char *label,int result)
{
    int len=snprintf(row,n,"%s",label);
    return len>0 && (size_t)len<n?result:-1;
}
static inline int tact_observe(const PilotApi *api,uintptr_t base,char *row,size_t n,FxMovieEvidence *e)
{
    uint32_t k[4][2],p[2][5],s[2][6];
    FxMovieRec rec=fx_movie_input_observe(api,base,NULL,e);
    if(rec!=FX_MOVIE_STANDBY)
        return tact_label(row,n,rec==FX_MOVIE_RECORDING?"REC_BEFORE":"REC_UNKNOWN_BEFORE",-1);
    if(!fx_photo_read_pair(api,base,tact_fields,2,k[0],k[1])) return tact_label(row,n,"KEYS_READ",-1);
    if(!fx_photo_read_pair(api,base,photo_fields,5,p[0],p[1])) return tact_label(row,n,"PHOTO_READ",-1);
    for(unsigned i=0;i<2;i++) {
        if(p[i][0]!=2) return tact_label(row,n,"MODE",-1);
        if(p[i][1]>1 || p[i][2]>1 || p[i][3]>1 || p[i][4]>5) return tact_label(row,n,"PHOTO_INVALID",-1);
    }
    if(!fx_photo_read_pair(api,base,stat_fields,6,s[0],s[1])) return tact_label(row,n,"STATS_READ",-1);
    if(!fx_photo_read_pair(api,base,tact_fields,2,k[2],k[3])) return tact_label(row,n,"KEYS_READ_AFTER",-1);
    rec=fx_movie_input_observe(api,base,NULL,e);
    if(rec!=FX_MOVIE_STANDBY)
        return tact_label(row,n,rec==FX_MOVIE_RECORDING?"REC_AFTER":"REC_UNKNOWN_AFTER",-1);
    for(unsigned i=0;i<4;i++)
        if(k[i][0]>1 || k[i][1]>1) return tact_label(row,n,"KEYS_INVALID",-1);
    for(unsigned i=0;i<2;i++)
        if(s[i][0]>1 || s[i][1]>1) return tact_label(row,n,"STATS_INVALID",-1);
    for(unsigned i=1;i<4;i++)
        if(memcmp(k[0],k[i],sizeof k[0])) return tact_label(row,n,"GAP_KEYS",0);
    if(memcmp(p[0],p[1],sizeof p[0])) return tact_label(row,n,"GAP_PHOTO",0);
    if(memcmp(s[0],s[1],sizeof s[0])) return tact_label(row,n,"GAP_STATS",0);
    int len=snprintf(row,n,"%u %u %u %u %u %u %u %u %u %u %u %u",
                     k[0][0],k[0][1],p[0][2],p[0][3],p[0][4],p[0][1],
                     s[0][0],s[0][1],s[0][2],s[0][3],s[0][4],s[0][5]);
    return len>0 && (size_t)len<n?len:-1;
}

static inline int tact_point(const PilotApi *api,uintptr_t base,char *row,size_t n)
{
    return tact_observe(api,base,row,n,NULL);
}
