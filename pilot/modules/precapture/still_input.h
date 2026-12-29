#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* FX30 6.01 libObj.so only. Diagnostic cache observation, NOT a body-origin
 * attestation. Reader must constrain accesses to verified ELF + ordinary heap
 * snapshots, fail on partial reads, and return exactly 1 on success. */
typedef int (*FxStillRead)(void *ctx,uintptr_t address,void *dst,size_t size);
typedef struct { uint32_t code,sub_code,status,ex_info,from_type; } FxStillKey;
typedef struct { FxStillKey s1,s2; } FxStillInput;
_Static_assert(sizeof(FxStillKey)==20 && sizeof(uintptr_t)==8,"FX30 ABI");

typedef struct { uintptr_t config; uint32_t reserved,count; uintptr_t other,cache; } FxStillTables;
_Static_assert(offsetof(FxStillTables,cache)==24,"InfraInput table layout");
static inline int fx_still_key_read(FxStillRead rd,void *ctx,const FxStillTables *t,
                                    uint32_t code,FxStillKey *out)
{
    uint32_t lo=0,hi=t->count;
    while(lo<hi) {
        uint32_t i=lo+(hi-lo)/2,key;
        if(rd(ctx,t->config+48*i+8,&key,sizeof key)!=1) return 0;
        if(key<code) lo=i+1;
        else if(key>code) hi=i;
        else return rd(ctx,t->cache+44*i,out,sizeof *out)==1 &&
                    out->code==code && out->status<=1;
    }
    return 0;
}
/* base is the verified libObj load bias, not appFw. Never creates an
 * InfraInput instance, calls firmware, consumes an event or sends a key. */
static inline int fx_still_input_probe_v1(uintptr_t base,FxStillRead rd,void *ctx,FxStillInput *out)
{
    static const uint32_t singleton[]={0xb0001033,0xf90013f5,0xb0001034,0xf9472660,0xb5000160};
    static const uint32_t lookup[]={0x52800582,0xf9401e81,0x9b220401,0xb9400820,0xb40000b3};
    uint32_t code[5];
    if(!out) return 0;
    memset(out,0xff,sizeof *out); /* failure is not released */
    if(!rd || !base || (base&4095) || base>UINTPTR_MAX-0x2ce000 ||
       rd(ctx,base+0xc8bc0,code,sizeof code)!=1 || memcmp(code,singleton,sizeof code) ||
       rd(ctx,base+0xc9c24,code,sizeof code)!=1 || memcmp(code,lookup,sizeof code)) return 0;
    FxStillInput pair[2];
    uintptr_t obj[2];
    FxStillTables t[2];
    for(unsigned i=0;i<2;i++) {
        uintptr_t vt;
        if(rd(ctx,base+0x2cde48,&obj[i],8)!=1 || !obj[i] || (obj[i]&7) ||
           obj[i]>UINTPTR_MAX-0x298 || rd(ctx,obj[i],&vt,8)!=1 || vt!=base+0x251ca0 ||
           rd(ctx,obj[i]+0x20,&t[i],sizeof t[i])!=1 || !t[i].count || t[i].count>4096 ||
           !t[i].config || !t[i].cache || ((t[i].config|t[i].cache)&3) ||
           t[i].config>UINTPTR_MAX-48*t[i].count || t[i].cache>UINTPTR_MAX-44*t[i].count ||
           !fx_still_key_read(rd,ctx,&t[i],0x1f1,&pair[i].s1) ||
           !fx_still_key_read(rd,ctx,&t[i],0xa7,&pair[i].s2)) return 0;
    }
    if(obj[0]!=obj[1] || memcmp(t,t+1,sizeof *t) || memcmp(pair,pair+1,sizeof *pair)) return 0;
    *out=pair[0];
    return 1;
}
