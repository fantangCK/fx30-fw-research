#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../precapture/still_event.h"

/* First LOAD maps text/rodata 1:1, second LOAD data VA = file offset + 0x10000. */
static void check_stock(void)
{
    const char *path=getenv("PILOT_PHOTO_STOCK_ELF");
    if(!path) return;
    FILE *f=fopen(path,"rb"); assert(f);
    static const struct { long va; unsigned n; uint32_t words[8]; } windows[]={
        {0x16f0c64,8,{0xa9400e62,0xa9000c02,0xa9410e62,0xf9401fa1,0xa9010c02,0x52807c00,0x72a00aa0,0x97fa89ac}},
        {0x16f1c98,6,{0xaa1403e1,0x52807c00,0x12800002,0x72a00aa0,0x52800013,0x97fa8555}},
        {0x16f1dd4,5,{0xaa1403e1,0x52807c00,0x72a00aa0,0x97fa8508,0x17ffffb3}},
        {0x16f1900,6,{0x97fa8934,0x52802501,0x72a01061,0x6b01001f,0xf94002a1,0x54000821}},
        {0x2f9d390,4,{FX_RAW_HALF,0x1d,FX_RAW_HALF,0x1e}},
        {0x2f9d320,4,{FX_RAW_FULL,0x0f,FX_RAW_FULL,0x10}},
        {0x47d1780,4,{0x1d,FX_HALF_DOWN,5,FX_HALF_UP}},
        {0x47d1820,4,{0x0f,FX_FULL_DOWN,5,FX_FULL_UP}},
    };
    for(size_t i=0;i<sizeof windows/sizeof windows[0];i++) {
        long va=windows[i].va;
        uint32_t buf[8];
        assert(!fseek(f,va-(va>=0x3d23d38?0x10000:0),SEEK_SET));
        assert(fread(buf,4,windows[i].n,f)==windows[i].n);
        assert(!memcmp(buf,windows[i].words,4*windows[i].n));
    }
    fclose(f);
    puts("OK: FX30 stock input sender, both receivers, source filter, raw and action tables");
}

static unsigned feed(FxShutterTrace *t,uint32_t raw,unsigned down,uint64_t us)
{
    uint32_t msg[]={raw,0,down,!down,1,0,1,0xabcdef00};
    unsigned char unaligned[33];
    memcpy(unaligned+1,msg,32);
    unsigned action=fx_shutter_observe(t,0x5503e0,0x5503e0,unaligned+1,32,us);
    assert(!memcmp(unaligned+1,msg,32));
    return action;
}

int main(void)
{
    check_stock();
    FxShutterTrace t={0};
    assert(feed(&t,0x1f1,1,10)==FX_HALF_DOWN);
    assert(!feed(&t,0x1f1,1,11)); /* duplicate */
    assert(!feed(&t,0x1f0,1,15)); /* movie */
    assert(feed(&t,0xa7,1,20)==FX_FULL_DOWN);
    assert(!feed(&t,0xa7,1,21));
    assert(feed(&t,0xa7,0,22)==FX_FULL_UP);
    assert(feed(&t,0x1f1,0,23)==FX_HALF_UP);
    assert(t.cycles==1 && t.cancelled==0 && t.last_lead_us==10);
    assert(feed(&t,0x1f1,1,30)==FX_HALF_DOWN);
    assert(feed(&t,0x1f1,0,34)==FX_HALF_UP && t.cancelled==1);
    assert(!feed(&t,0xa7,1,40) && !feed(&t,0xa7,0,42)); /* orphan */
    assert(feed(&t,0x1f1,1,45)==FX_HALF_DOWN);
    assert(!feed(&t,0xa7,1,44)); /* reversed time breaks correlation */
    assert(!feed(&t,0xa7,1,52));
    uint32_t msg[]={0x1f1,0,1,0,0,0,1,0};
    assert(!fx_shutter_observe(NULL,0x5503e0,1,msg,32,60));
    assert(!fx_shutter_observe(&t,0x5503e0,1,NULL,32,60));
    assert(!fx_shutter_observe(&t,0x5503e0,1,msg,31,60));
    assert(!fx_shutter_observe(&t,0x5503e0,1,msg,33,60));
    assert(!fx_shutter_observe(&t,1,1,msg,32,60));
    assert(!fx_shutter_observe(&t,0x5503e0,0x830128,msg,32,60));
    for(unsigned i=1;i<8;i++) {
        if(i==4) continue; /* ex_info is not a key level */
        uint32_t save=msg[i];msg[i]=(i==2 || i==6)?2:1;
        assert(!fx_shutter_observe(&t,0x5503e0,1,msg,32,60+i));
        msg[i]=save;
    }
    assert(feed(&t,0x1f1,1,80)==FX_HALF_DOWN);
    assert(!feed(&t,0xa7,1,30000081));
    assert(t.cycles==1 && t.cancelled==1);
    puts("OK: immutable App32, ordered S1/S2, duplicate, cancel, foreign, stale and malformed samples");
}
