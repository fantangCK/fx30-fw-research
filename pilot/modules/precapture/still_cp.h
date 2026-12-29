#pragma once
#include "still_ap.h"
#include "movie_input.h"

/* FX30 6.01. Veto only: not authorization to trigger the camera, not
 * evidence of ownership or a guarantee that a frame was saved. Never
 * dereference observed pointers or inspect C/work/image memory here. */
static const struct { uint32_t va,expected[4]; } fx_cp_fields[]={
    {0x40bf42,{0x6830f64f,0xa6a0466d,0x0ba4f244,0x0936f244}},
    {0x40b260,{0xf001e8df,0x0f03060c,0xf1050012,0xe00d0028}},
    {0xa37438,{0x0440f100,0x0900f04f,0x25002600,0xb1387820}},
    {0xa37828,{0x47706041,0x74024408,0x44084770,0x47707c00}},
    {0xa3772a,{0xf64bd005,0xf2c01057,0xf05a00eb,0x60acfb9a}},
    {0xa378a0,{0x4151f24b,0x76acf504,0x0140f2c0,0xf7ff4630}},
    {0xa37546,{0x0414f108,0xb1487820,0x1004f8d8,0x47884630}},
    {0xa65a10,{0x20004601,0xb93a780a,0x700a2201,0x1c53884a}},
    {0xa66b34,{0x558cf640,0x1555f2c0,0x602b1d2e,0xe010f8c5}},
    {0x10497d8,{0x1550d8c,4,0x435d55,0x1559fa8}},
    {0x10497f0,{0x1550dbc,5,0x433aa1,0x155a214}},
    {0x1049808,{0x1550e4c,6,0xa68f9b,0x155a458}}
};
static inline int fx_cp_empty_stage(const PilotCpMemApi *cp,uint32_t addr)
{
    uint32_t v[12];
    /* Both circular lists must point to their own sentinels. Counts alone
     * do not catch pending retirement, reordered work or an uninitialized list. */
    return cp->read(addr,v,sizeof v)==PILOT_STATUS_OK &&
           v[1]==addr+4 && v[2]==addr+4 && !v[3] &&
           v[5]==addr+20 && v[6]==addr+20 && !v[7] && !v[9] &&
           (v[11]&0xffff)==1; /* one slot, none in use */
}
/* a3742e scans 23 byte flags at +0x40 with a 12-byte stride. Split at
 * a slot boundary to stay within the SDK transfer limit. Only body S1 is
 * allowed on BEGIN; no key source may remain on IDLE. */
static inline int fx_cp_body_only(const PilotCpMemApi *cp,uint32_t m,unsigned half)
{
    uint32_t slots[36];
    for(unsigned first=0;first<23;first+=12) {
        unsigned n=first?11:12;
        if(cp->read(m+0x40+12*first,slots,n*12)!=PILOT_STATUS_OK) return 0;
        for(unsigned i=0;i<n;i++) if((slots[3*i]&255)!=(first+i==1?half:0)) return 0;
    }
    return 1;
}
static inline int fx_cp_boundary(const PilotApi *api,uintptr_t base,unsigned keys)
{
    const uint32_t m=0x152fe30,half=keys==FX_PRE_S1;
    if((keys && !half) || !api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api ||
       !(api->feature_flags&PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
       api->cp_mem->struct_size<offsetof(PilotCpMemApi,write) || !api->cp_mem->read) return 0;
    const PilotCpMemApi *cp=api->cp_mem;
    unsigned tact;
    if(fx_movie_input_read(api,base,NULL)!=FX_MOVIE_STANDBY ||
       !fx_photo_tact_read(api,base,&tact) || tact!=keys) return 0;
    for(unsigned i=0;i<sizeof fx_cp_fields/sizeof *fx_cp_fields;i++) {
        uint32_t code[4];
        if(cp->read(fx_cp_fields[i].va,code,sizeof code)!=PILOT_STATUS_OK ||
           memcmp(code,fx_cp_fields[i].expected,sizeof code)) return 0;
    }
    for(unsigned pass=0;pass<2;pass++) {
        uint32_t s1[2],sources[53],gate[12],seq;
        if(cp->read(m+0x10,s1,sizeof s1)!=PILOT_STATUS_OK || s1[0]!=half || s1[1]!=1 ||
           !fx_cp_body_only(cp,m,half) ||
           cp->read(m+0x15c,sources,sizeof sources)!=PILOT_STATUS_OK ||
           sources[0]!=0x40b451 || sources[1] || sources[2]!=1) return 0;
        for(unsigned i=0;i<13;i++) if(sources[4+4*i]&255) return 0;
        /* Reject an existing candidate, another S1 source or a live lock.
         * Don't change any mask, and never interpret clear as permission. */
        if(cp->read(m+0x26c,gate,sizeof gate)!=PILOT_STATUS_OK || gate[0]!=m+0x158 ||
           gate[1]!=m+0x288 || gate[3] || (gate[5]&65535) || gate[8]!=half || gate[9] || gate[10] ||
           (gate[11]&65535) || /* S2 grant and independent D004 gate, not S1 */
           cp->read(0x154c110,&seq,sizeof seq)!=PILOT_STATUS_OK || (seq&0xffff00ffu) ||
           !fx_cp_empty_stage(cp,0x1550d8c) || !fx_cp_empty_stage(cp,0x1550dbc) ||
           !fx_cp_empty_stage(cp,0x1550e4c)) return 0;
    }
    return fx_photo_tact_read(api,base,&tact) && tact==keys &&
           fx_movie_input_read(api,base,NULL)==FX_MOVIE_STANDBY;
}
