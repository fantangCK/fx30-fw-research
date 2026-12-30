#pragma once
#include "still_diag.h"

/* Local FX30 counter signatures. The one-shot SDB host additionally checks
 * the complete installed CP route with capture_plan(). */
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
typedef struct { uint32_t seq,cont,exp; int agreed; } CycleCounts;
static int cycle_sample(const PilotApi *api,uintptr_t base,unsigned keys,char *row,size_t n,
                        int burst,CycleCounts *counts,FxMovieEvidence *e)
{
    if(counts) *counts=(CycleCounts){0};
    static const uint32_t va[]={0x1550d8c,0x1550dbc,0x1550e4c};
    uint32_t seq[2][6],tick[2],v[2][3][12],ledger[2][12],k[2][2];
    if(fx_movie_input_observe(api,base,NULL,e)!=FX_MOVIE_STANDBY || !fx_photo_hi_plus(api,base))
        return tact_label(row,n,"CYCLE_MODE",-1);
    for(unsigned i=0;i<2;i++) {
        if(api->cp_mem->read(0x1547838,seq[i],sizeof seq[i])!=PILOT_STATUS_OK ||
           api->cp_mem->read(0x155ab64,&tick[i],sizeof tick[i])!=PILOT_STATUS_OK)
            return tact_label(row,n,"CP_READ",-1);
        if(burst) for(unsigned j=0;j<3;j++) {
            uint32_t *s=v[i][j];
            if(api->cp_mem->read(va[j],s,sizeof v[0][0])!=PILOT_STATUS_OK)
                return tact_label(row,n,"STAGE_READ",-1);
            if((s[11]&255)!=1 || ((s[11]>>8)&255)>1 || s[3]>500 || s[7]>500)
                return tact_label(row,n,"STAGE_RANGE",-1);
        }
    }
    /* The original cycle mode requests only fields 9..12. Burst mode reads
     * the original ledger prefix; pseudo-media is observed separately. */
    unsigned skip=burst?0:7,fields=burst?12:4;
    if(!fx_photo_read_pair(api,base,stat_fields+2+skip,fields,ledger[0]+skip,ledger[1]+skip) ||
       !fx_photo_read_pair(api,base,tact_fields,2,k[0],k[1]) ||
       fx_movie_input_observe(api,base,NULL,e)!=FX_MOVIE_STANDBY)
        return tact_label(row,n,"CYCLE_GUARD",-1);
    for(unsigned i=0;i<2;i++) {
        const uint32_t *l=ledger[i];
        if(k[i][0]>1 || k[i][1]>1 || l[7]>1 || l[8]>1 ||
           (burst && (l[11]>1 || !l[4] || l[4]%4 || l[4]>4u*UINT16_MAX)))
            return tact_label(row,n,"CYCLE_INVALID",-1);
        if(k[i][0]*FX_PRE_S1+k[i][1]*FX_PRE_S2!=keys) return tact_label(row,n,"GAP_KEYS",0);
    }
    /* A changing stage, shared callback or ledger invalidates the joint row,
     * not an independently agreed sequence. Never promote it to a B sample. */
    if(memcmp(seq[0],seq[1],sizeof seq[0])) return tact_label(row,n,"GAP_CYCLE",0);
    if(counts) *counts=(CycleCounts){seq[0][0],seq[0][3],seq[0][5],1};
    if(tick[0]!=tick[1] ||
       memcmp(ledger[0]+skip,ledger[1]+skip,fields*sizeof(uint32_t)) ||
       (burst && memcmp(v[0],v[1],sizeof v[0]))) return tact_label(row,n,"GAP_CYCLE",0);
    const uint32_t *l=ledger[0];
    int len=snprintf(row,n,"%u %u %u %u %u %u %u %u %u",seq[0][0],seq[0][1],seq[0][3],seq[0][5],
                     tick[0],l[7],l[8],l[9],l[10]);
    if(len<0 || (size_t)len>=n) return -1;
    if(!burst) return len;
    /* +1c linked jobs may remain even with +2d occupancy already zero. */
    size_t used=(size_t)len;
    for(unsigned j=0;j<3;j++) {
        const uint32_t *s=v[0][j];
        len=snprintf(row+used,n-used," %u/%u/%u",s[3],s[7],(s[11]>>8)&255);
        if(len<0 || (size_t)len>=n-used) return -1;
        used+=(size_t)len;
    }
    len=snprintf(row+used,n-used," %u %u %u %u %u",l[0],l[1],l[5],l[6],l[11]);
    return len>0 && (size_t)len<n-used?(int)used+len:-1;
}

static inline int cycle_point(const PilotApi *api,uintptr_t base,unsigned keys,char *row,size_t n,int burst)
{
    return cycle_sample(api,base,keys,row,n,burst,NULL,NULL);
}
