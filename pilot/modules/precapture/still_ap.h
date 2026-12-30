#pragma once
#include "pilot.h"
#include "precapture.h"
#include <string.h>
#include <stdio.h>

/* Discover only the original executable mapping. The SDK range check and
 * leaf signatures are checked independently on every read. */
static inline uintptr_t fx_photo_appfw_base(void)
{
    FILE *f=fopen("/proc/self/maps","re");
    if(!f) return 0;
    char line[512];
    uintptr_t result=0;
    while(fgets(line,sizeof line,f)) {
        const char *path=strchr(line,'/');
        if(!path || strcmp(path,"/usr/lib/appFw.so\n") || !strstr(line," r-xp 00000000 ")) continue;
        size_t n=strspn(line,"0123456789abcdef");
        if(result || !n || n>2*sizeof result || line[n]!='-') { result=0; break; }
        for(size_t i=0;i<n;i++) result=result*16+(line[i]<='9'?line[i]-'0':line[i]-'a'+10);
    }
    fclose(f);
    return result;
}

/* FX30 6.01 appFw model. Never poll libObj or turn AF into a shutter press.
 * Model observations can veto provider events, not establish a frame source. */
typedef struct { uint32_t mode,allowed,user_af,full,origin; } FxPhotoAp;
typedef struct { uintptr_t leaf,cell; uint32_t code[5]; } FxPhotoField;
static const FxPhotoField photo_fields[]={
    {0x292fe28,0x822ad98,{0xb002c780,0xd2950b01,0x91150000,0x8b010000,0xd65f03c0}},
    {0x292ef28,0x8229ba0,{0xd002c780,0xd292cc01,0x91150000,0x8b010000,0xd65f03c0}},
    {0x293d0c0,0x83227dc,{0xf002c700,0x91150000,0x91440800,0x910a7000,0xd65f03c0}},
    {0x29300f8,0x822aecc,{0x9002c780,0xd2953181,0x91150000,0x8b010000,0xd65f03c0}},
    {0x29300d0,0x822aeb8,{0x9002c780,0xd2952f01,0x91150000,0x8b010000,0xd65f03c0}}
};
/* Additional common settings from the same FX30 6.01 model as --profile.
 * The two still shutter enums use different values for electronic (1/2). */
static const FxPhotoField burst_fields[]={
    {0x2935e68,0x831ebd8,{0xf002c740,0x91150000,0x9143f800,0x911a6000,0xd65f03c0}},
    {0x293af54,0x8321714,{0xd002c720,0x91150000,0x91440400,0x91075000,0xd65f03c0}},
    {0x2934630,0x831d9fc,{0x9002c760,0x91150000,0x9143f400,0x9112f000,0xd65f03c0}},
    {0x2934658,0x831da10,{0x9002c760,0x91150000,0x9143f400,0x91134000,0xd65f03c0}},
    {0x29362a0,0x831edb4,{0xd002c740,0x91150000,0x9143f800,0x9121d000,0xd65f03c0}},
    {0x29362c8,0x831edc4,{0xd002c740,0x91150000,0x9143f800,0x91221000,0xd65f03c0}}
};
/* Only status (+0). The separate +4 word is not a key level. */
static const FxPhotoField tact_fields[]={
    {0x2943100,0x8362ae4,{0xb002c6e0,0x91150000,0x91450800,0x91169000,0xd65f03c0}},
    {0x2943178,0x8362b20,{0xb002c6e0,0x91150000,0x91450800,0x91178000,0xd65f03c0}}
};
/* Preserve the six-field diagnostic prefix. The first two are shooting
 * states (e0/e1), NOT card write flags. The RAW ledger fence reads fields 2..15. */
static const FxPhotoField stat_fields[]={
    {0x292eed8,0x8229b80,{0xd002c780,0xd292c801,0x91150000,0x8b010000,0xd65f03c0}},
    {0x292ef00,0x8229b90,{0xd002c780,0xd292ca01,0x91150000,0x8b010000,0xd65f03c0}},
    {0x293bb5c,0x8321eec,{0xb002c720,0x91150000,0x91440400,0x9126b000,0xd65f03c0}},
    {0x293bbd4,0x8321f1c,{0xb002c720,0x91150000,0x91440400,0x91277000,0xd65f03c0}},
    {0x293c82c,0x8322414,{0x9002c720,0x91150000,0x91440400,0x913b5000,0xd65f03c0}},
    {0x293c854,0x8322424,{0x9002c720,0x91150000,0x91440400,0x913b9000,0xd65f03c0}},
    {0x293bb34,0x8321edc,{0xb002c720,0x91150000,0x91440400,0x91267000,0xd65f03c0}},
    {0x293bb84,0x8321efc,{0xb002c720,0x91150000,0x91440400,0x9126f000,0xd65f03c0}},
    {0x293bbac,0x8321f0c,{0xb002c720,0x91150000,0x91440400,0x91273000,0xd65f03c0}},
    {0x293bef4,0x832206c,{0xb002c720,0x91150000,0x91440400,0x912cb000,0xd65f03c0}},
    {0x293bf94,0x83220ac,{0xb002c720,0x91150000,0x91440400,0x912db000,0xd65f03c0}},
    /* Ordinary capture_start_proc can set these before the first 1017. */
    {0x292eeb0,0x8229b70,{0xd002c780,0xd292c601,0x91150000,0x8b010000,0xd65f03c0}},
    {0x292f6f8,0x8229ecc,{0xb002c780,0xd2933181,0x91150000,0x8b010000,0xd65f03c0}},
    /* is_waiting_first_still_info survives a zero-entry grouping end. */
    {0x2932d80,0x8230d3a,{0xd002c760,0x91150000,0x91404000,0x911fe800,0xd65f03c0}},
    /* S+548 is the independent pseudo-media queue, not card 1 or 2. */
    {0x293c87c,0x8322434,{0x9002c720,0x91150000,0x91440400,0x913bd000,0xd65f03c0}},
    {0x293bfbc,0x83220bc,{0xb002c720,0x91150000,0x91440400,0x912df000,0xd65f03c0}}
};
enum { FX_LEDGER_FIELDS=sizeof stat_fields/sizeof *stat_fields-2 };

/* Only diagnostics may request both samples to label a transition. With
 * no second buffer, a disagreement remains an immediate veto. */
static inline int fx_photo_read_pair(const PilotApi *api,uintptr_t base,const FxPhotoField *fields,
                                     unsigned n,uint32_t *v,uint32_t *second)
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<offsetof(PilotApi,memory_patch) ||
       !(api->feature_flags&PILOT_FEATURE_APPFW_MEMORY) || !api->memory_read || !base ||
       (base&4095) || base>UINTPTR_MAX-0x8362b24) return 0;
    for(unsigned i=0;i<n;i++) {
        uint32_t code[5];
        if(api->memory_read(base+fields[i].leaf,code,sizeof code)!=PILOT_STATUS_OK ||
           memcmp(code,fields[i].code,sizeof code)) return 0;
    }
    for(unsigned pass=0;pass<2;pass++) for(unsigned i=0;i<n;i++) {
        /* is_s2_on and is_waiting_first_still_info are byte cells. */
        uint32_t value=0;
        size_t width=fields[i].cell==photo_fields[3].cell || fields[i].cell==stat_fields[13].cell?1:4;
        if(api->memory_read(base+fields[i].cell,&value,width)!=PILOT_STATUS_OK ||
           (pass && !second && v[i]!=value)) return 0;
        if(!pass) v[i]=value;
        else if(second) second[i]=value;
    }
    return 1;
}
static inline int fx_photo_read_fields(const PilotApi *api,uintptr_t base,const FxPhotoField *fields,
                                       unsigned n,uint32_t *v)
{
    return fx_photo_read_pair(api,base,fields,n,v,NULL);
}
/* During native pre-selection the RAW ledger is expected to be busy. Active
 * encoding, DB registration or card work makes a second handoff unsafe. */
static inline int fx_photo_media_idle(const PilotApi *api,uintptr_t base)
{
    const FxPhotoField media[]={stat_fields[4],stat_fields[5],stat_fields[9],stat_fields[10],
                                stat_fields[11],stat_fields[12],stat_fields[13],stat_fields[14],stat_fields[15]};
    enum { N=sizeof media/sizeof *media };
    uint32_t v[N];
    if(!fx_photo_read_fields(api,base,media,N,v)) return 0;
    for(unsigned i=0;i<N;i++) if(v[i]) return 0;
    return 1;
}
typedef struct { uint32_t capacity,alloc,cp,mp; } FxPhotoLedger;
/* Negative evidence only. Counts are weighted and asynchronously published;
 * even an exact balance cannot prove release or certify a durable file. */
static inline int fx_photo_quiet(const PilotApi *api,uintptr_t base,FxPhotoLedger *out)
{
    uint32_t v[FX_LEDGER_FIELDS];
    if(!out || !fx_photo_read_fields(api,base,stat_fields+2,FX_LEDGER_FIELDS,v)) return 0;
    const uint32_t alloc=v[0],total=v[1],capacity=v[4],cp=v[5],mp=v[6];
    if(!capacity || capacity%4 || capacity>4u*UINT16_MAX || alloc!=total ||
       (uint64_t)cp+mp!=total || v[2] || v[3]) return 0;
    for(unsigned i=7;i<FX_LEDGER_FIELDS;i++) if(v[i]) return 0;
    *out=(FxPhotoLedger){capacity,alloc,cp,mp};
    return 1;
}
static inline int fx_photo_ap_read(const PilotApi *api,uintptr_t base,FxPhotoAp *out)
{
    if(!out) return 0;
    memset(out,0xff,sizeof *out);
    uint32_t v[5];
    if(!fx_photo_read_fields(api,base,photo_fields,5,v) || v[1]>1 || v[2]>1 || v[3]>1 || v[4]>5) return 0;
    *out=(FxPhotoAp){v[0],v[1],v[2],v[3],v[4]};
    return 1;
}
static inline int fx_photo_hi_plus(const PilotApi *api,uintptr_t base)
{
    uint32_t v[6];
    return fx_photo_read_fields(api,base,burst_fields,6,v) && v[0]==1 && v[1]==0 &&
           v[2]==1 && v[3]==5 && v[4]==1 && v[5]==2;
}
/* Passive AP observation only: no event time or guarantee of origin. */
static inline int fx_photo_tact_read(const PilotApi *api,uintptr_t base,unsigned *keys)
{
    if(!keys) return 0;
    *keys=UINT32_MAX;
    uint32_t v[2];
    if(!fx_photo_read_fields(api,base,tact_fields,2,v) || v[0]>1 || v[1]>1) return 0;
    *keys=(v[0]?FX_PRE_S1:0) | (v[1]?FX_PRE_S2:0);
    return 1;
}
static inline int fx_photo_allows(const FxPhotoAp *s,unsigned keys)
{
    return s->mode==2 && s->allowed==1 && s->full==!!(keys&FX_PRE_S2) &&
           (!s->full || s->origin==0); /* only CAM_S2_TRIGGER_USER_S2 */
}
