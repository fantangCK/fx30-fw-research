#pragma once
#include "pilot.h"
#include <string.h>

/* FX30 6.01 AP model observations only. This is not a media or ES probe.
 * UNKNOWN is not idle. Compare by name; do not use the enum as a bool. */
typedef enum { FX_MOVIE_UNKNOWN, FX_MOVIE_STANDBY, FX_MOVIE_RECORDING } FxMovieRec;
typedef struct { uint32_t state,haita,slot1,slot2; } FxMovieInput;

/* Optional diagnostic copy of this decision, never a retry. For LEAF/CODE
 * index is the failed getter; otherwise it counts completed cell reads. */
typedef struct { const char *reason; unsigned index; uint32_t pass[2][4]; } FxMovieEvidence;

/* Caller supplies the verified appFw.so load bias, after AP startup. No
 * retained pointers, background work, firmware calls or CP access. */
static inline FxMovieRec fx_movie_input_observe(const PilotApi *api,uintptr_t base,FxMovieInput *raw,
                                                FxMovieEvidence *e)
{
    static const struct { uintptr_t leaf,cell; uint32_t code[5]; } fields[]={
        {0x293dae8,0x8322c18,{0xf002c700,0x91150000,0x91440800,0x911b6000,0xd65f03c0}},
        {0x293db10,0x8322c28,{0xf002c700,0x91150000,0x91440800,0x911ba000,0xd65f03c0}},
        {0x2944114,0x8364da4,{0x9002c6e0,0x91150000,0x91451000,0x91219000,0xd65f03c0}},
        {0x294413c,0x8364db4,{0x9002c6e0,0x91150000,0x91451000,0x9121d000,0xd65f03c0}}
    };
    if(e) *e=(FxMovieEvidence){.reason="API"};
    if(raw) *raw=(FxMovieInput){UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX};
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<offsetof(PilotApi,memory_patch) ||
       !(api->feature_flags&PILOT_FEATURE_APPFW_MEMORY) || !api->memory_read ||
       !base || (base & 4095u) || base>UINTPTR_MAX-0x8364db8u) return FX_MOVIE_UNKNOWN;
    for(unsigned i=0;i<4;i++) {
        uint32_t code[5];
        if(e) {e->reason="LEAF";e->index=i;}
        if(api->memory_read(base+fields[i].leaf,code,sizeof code)!=PILOT_STATUS_OK) return FX_MOVIE_UNKNOWN;
        if(memcmp(code,fields[i].code,sizeof code)) {
            if(e) e->reason="CODE";
            return FX_MOVIE_UNKNOWN;
        }
    }
    /* Compare two complete samples; per-field immediate retries would miss
     * changes to earlier cells while reading the later ones. */
    uint32_t v[2][4];
    if(e) {e->reason="CELL";e->index=0;}
    for(unsigned pass=0;pass<2;pass++) for(unsigned i=0;i<4;i++) {
        if(api->memory_read(base+fields[i].cell,&v[pass][i],sizeof(uint32_t))!=PILOT_STATUS_OK)
            return FX_MOVIE_UNKNOWN;
        if(e) {e->pass[pass][i]=v[pass][i];e->index++;}
    }
    if(memcmp(v[0],v[1],sizeof v[0])) {
        if(e) e->reason="TORN";
        return FX_MOVIE_UNKNOWN;
    }
    FxMovieInput s={v[0][0],v[0][1],v[0][2],v[0][3]};
    if(raw) *raw=s;
    if(s.state>1 || s.haita>1 || s.slot1>1 || s.slot2>1) {
        if(e) e->reason="RANGE";
        return FX_MOVIE_UNKNOWN;
    }
    if(s.state!=s.haita) {
        if(e) e->reason="HAITA";
        return FX_MOVIE_UNKNOWN;
    }
    /* Slot polarity is inverted: 0=RECORDING, 1=NOT_RECORDING. */
    int media_rec=!s.slot1 || !s.slot2;
    if((int)s.state!=media_rec) {
        if(e) e->reason="MEDIA";
        return FX_MOVIE_UNKNOWN;
    }
    if(e) e->reason=media_rec?"ACTIVE":"IDLE";
    return media_rec ? FX_MOVIE_RECORDING : FX_MOVIE_STANDBY;
}

static inline FxMovieRec fx_movie_input_read(const PilotApi *api,uintptr_t base,FxMovieInput *raw)
{
    return fx_movie_input_observe(api,base,raw,NULL);
}
