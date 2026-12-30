/* FX30 6.01, read-only diagnostics, for photo_tact_probe.c only. */
#pragma once
#include "../modules/precapture/still_cp.h"

/* b65b68 -> b684e8: 1023 fixed 64-byte unit descriptors. Only the first
 * 16 bytes are interpreted. No indirect read, payload or address in output. */
typedef struct {
    uint32_t type,serial;
    uint8_t refs,opens,delayed,generation;
    uint16_t state,extents;
} DmmHeader;
_Static_assert(sizeof(DmmHeader)==16,"FX30 unit header");
typedef struct { unsigned index; DmmHeader header; } DmmUnit;
typedef struct { unsigned count; DmmUnit unit[64]; } DmmSnapshot;

static int dmm_identity(const PilotCpMemApi *cp)
{
    static const struct { uint32_t va,code[4]; } sites[]={
        {0xb65b68,{0x5178f642,0xf2c04620,0xf00211da,0xf643fcb9}},
        {0xb6851a,{0x1959f2c0,0x1859f2c0,0x1559f2c0,0x60304401}},
        {0xb68986,{0x1e83eb0c,0x200bf89e,0x2184f3c1,0xd1144291}},
        {0xb68e16,{0x5f08f813,0xd8142d01,0xb1d57a8d,0x80102004}}
    };
    for(unsigned i=0;i<sizeof sites/sizeof *sites;i++) {
        uint32_t v[4];
        if(cp->read(sites[i].va,v,sizeof v)!=PILOT_STATUS_OK || memcmp(v,sites[i].code,sizeof v)) return 0;
    }
    return 1;
}
static int dmm_snapshot(const PilotCpMemApi *cp,DmmSnapshot *snap)
{
    enum { ROOT=0x1da2d78, UNITS=1023, STRIDE=64, BLOCK=64 };
    unsigned char buf[BLOCK*STRIDE];
    _Static_assert(sizeof buf<=PILOT_CP_MEM_TRANSFER_MAX,"SDK limit");
    snap->count=0;
    for(unsigned pass=0;pass<2;pass++) {
        unsigned k=0;
        uint32_t root;
        if(cp->read(0x1594018,&root,4)!=PILOT_STATUS_OK || root!=ROOT) return 0;
        for(unsigned i=0;i<UNITS;i+=BLOCK) {
            unsigned n=UNITS-i<BLOCK?UNITS-i:BLOCK;
            if(cp->read(ROOT+i*STRIDE,buf,n*STRIDE)!=PILOT_STATUS_OK) return 0;
            for(unsigned j=0;j<n;j++) {
                DmmHeader h;memcpy(&h,buf+j*STRIDE,sizeof h);
                if(!h.state || (h.type!=0x50504 && h.type!=0x50505 && h.type!=0x5056e)) continue;
                if(!h.generation || h.generation>31 || h.state>7 || h.extents>12 ||
                   k>=sizeof snap->unit/sizeof *snap->unit) return 0;
                if(!pass) snap->unit[k]=(DmmUnit){i+j,h};
                else if(k>=snap->count || snap->unit[k].index!=i+j ||
                        memcmp(&snap->unit[k].header,&h,sizeof h)) return 0;
                ++k;
            }
        }
        if(cp->read(0x1594018,&root,4)!=PILOT_STATUS_OK || root!=ROOT) return 0;
        if(pass && k!=snap->count) return 0;
        snap->count=k;
    }
    return 1;
}

/* Called only after the preflight and an empty-stage check. Compare all
 * retained metadata, not just totals. A match is NOT a last-release ACK. */
static int pool_report(const PilotApi *api,uintptr_t base,const FxPhotoLedger *before,char *out,size_t cap)
{
    DmmSnapshot snap;
    FxPhotoLedger end;
    uint64_t start=probe_us();
    if(!start || !dmm_identity(api->cp_mem) || !dmm_snapshot(api->cp_mem,&snap) ||
       !fx_cp_boundary(api,base,0) || !fx_photo_hi_plus(api,base) ||
       !fx_photo_quiet(api,base,&end) || memcmp(before,&end,sizeof end)) return -8;
    uint64_t stop=probe_us();
    if(stop<start || stop-start>500000) return -7;
    size_t used=0;
    if(cap<128u*(snap.count+1)) return -4;
    for(unsigned i=0;i<snap.count;i++) {
        const DmmHeader *h=&snap.unit[i].header;
        int n=snprintf(out+used,cap-used,"U %u %x %u %u %u %u %u %u %u\n",snap.unit[i].index,
                       h->type,h->serial,h->generation,h->state,h->refs,h->opens,h->delayed,h->extents);
        if(n<0 || (size_t)n>=cap-used) return -4;
        used+=(size_t)n;
    }
    snprintf(out+used,cap-used,"END units=%u elapsed_us=%u\n",snap.count,(unsigned)(stop-start));
    return 0;
}
