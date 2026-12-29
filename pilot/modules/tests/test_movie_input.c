#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../precapture/movie_input.h"

#define BASE ((uintptr_t)0x10000000)
static FILE *stock;
static unsigned calls,fail,corrupt,change;
static uint32_t values[4];
static PilotStatus read_mock(uintptr_t address,void *out,size_t size)
{
    static const uintptr_t cells[]={0x8322c18,0x8322c28,0x8364da4,0x8364db4};
    ++calls;
    if(calls==fail) return PILOT_STATUS_IO;
    uintptr_t off=address-BASE;
    if(size==20) {
        static const uintptr_t leaf[]={0x293dae8,0x293db10,0x2944114,0x294413c};
        static const uint32_t last[]={0x911b6000,0x911ba000,0x91219000,0x9121d000};
        unsigned i=0;
        while(i<4 && leaf[i]!=off) i++;
        assert(i<4);
        if(stock) {
            assert(!fseek(stock,(long)off,SEEK_SET) && fread(out,1,size,stock)==size);
        } else {
            uint32_t words[]={i<2?0xf002c700:0x9002c6e0,0x91150000,
                              i<2?0x91440800:0x91451000,last[i],0xd65f03c0};
            memcpy(out,words,size);
        }
        if(corrupt==i+1) ((unsigned char *)out)[12]^=1;
        return PILOT_STATUS_OK;
    }
    assert(size==4);
    for(unsigned i=0;i<4;i++) if(off==cells[i]) {
        uint32_t v=values[i] ^ (change==i+1 && calls>8);
        memcpy(out,&v,4);
        return PILOT_STATUS_OK;
    }
    assert(0); return PILOT_STATUS_RANGE;
}
static PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api,
                     .feature_flags=PILOT_FEATURE_APPFW_MEMORY,.memory_read=read_mock};
static void check(unsigned a,unsigned b,unsigned c,unsigned d,FxMovieRec expected)
{
    values[0]=a; values[1]=b; values[2]=c; values[3]=d; calls=0;
    FxMovieInput raw;
    assert(fx_movie_input_read(&api,BASE,&raw)==expected);
    if(!api.feature_flags || fail || corrupt || change) assert(raw.state==UINT32_MAX && raw.slot2==UINT32_MAX);
    else assert(raw.state==a && raw.haita==b && raw.slot1==c && raw.slot2==d);
}
int main(int argc,char **argv)
{
    if(argc>1) {stock=fopen(argv[1],"rb"); assert(stock);}
    assert(fx_movie_input_read(NULL,BASE,NULL)==FX_MOVIE_UNKNOWN);
    assert(fx_movie_input_read(&api,UINTPTR_MAX,NULL)==FX_MOVIE_UNKNOWN);
    api.feature_flags=0; check(1,1,0,1,FX_MOVIE_UNKNOWN); assert(!calls);
    api.feature_flags=PILOT_FEATURE_APPFW_MEMORY;
    check(0,0,1,1,FX_MOVIE_STANDBY);
    check(1,1,0,1,FX_MOVIE_RECORDING); check(1,1,1,0,FX_MOVIE_RECORDING); check(1,1,0,0,FX_MOVIE_RECORDING);
    check(0,0,0,0,FX_MOVIE_UNKNOWN); check(1,1,1,1,FX_MOVIE_UNKNOWN);
    check(1,0,0,1,FX_MOVIE_UNKNOWN); check(0,1,1,1,FX_MOVIE_UNKNOWN);
    check(2,0,1,1,FX_MOVIE_UNKNOWN); check(0,2,1,1,FX_MOVIE_UNKNOWN);
    check(1,1,0,2,FX_MOVIE_UNKNOWN); check(1,1,UINT32_MAX,0,FX_MOVIE_UNKNOWN);
    for(fail=1;fail<=12;fail++) check(1,1,0,1,FX_MOVIE_UNKNOWN);
    fail=0;
    for(corrupt=1;corrupt<=4;corrupt++) check(1,1,0,1,FX_MOVIE_UNKNOWN);
    corrupt=0;
    for(change=1;change<=4;change++) check(1,1,0,0,FX_MOVIE_UNKNOWN);
    if(stock) fclose(stock);
    puts("OK: FX30 AP REC enum/slot consensus, version gates, read faults and torn samples");
}
