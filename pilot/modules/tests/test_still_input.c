#include <assert.h>
#include <stdio.h>
#include "../precapture/still_input.h"
#define BASE 0x10000000u
static unsigned char image[0x300000];
static unsigned reads,fail_at,flip;
static int copy(void *ctx,uintptr_t addr,void *out,size_t n)
{
    assert(ctx==image && addr>=BASE && addr-BASE<=sizeof image-n);
    if(++reads==fail_at) return -1;
    memcpy(out,image+(addr-BASE),n);
    if(flip && addr==BASE+0x8100) image[0x8108]^=1;
    return 1;
}
static void put(size_t a,uint64_t value){ memcpy(image+a,&value,8); }
static FxStillInput sample;
static int probe(void){ reads=0; return fx_still_input_probe_v1(BASE,copy,image,&sample); }
int main(int argc,char **argv)
{
    const uint32_t sig[]={0xb0001033,0xf90013f5,0xb0001034,0xf9472660,0xb5000160,
                          0x52800582,0xf9401e81,0x9b220401,0xb9400820,0xb40000b3};
    memcpy(image+0xc8bc0,sig,20); memcpy(image+0xc9c24,sig+5,20);
    if(argc==2) {
        FILE *f=fopen(argv[1],"rb");
        assert(f && fread(image,1,0xd0000,f)==0xd0000 && !fclose(f));
    }
    assert(!probe());
    put(0x2cde48,BASE+0x6000); put(0x6000,BASE+0x251ca0);
    put(0x6020,BASE+0x7000); put(0x602c,2); put(0x6038,BASE+0x8100);
    put(0x7008,0xa7); put(0x7038,0x1f1);
    put(0x8100,0xa7); put(0x812c,0x1f1); put(0x813c,7);
    for(unsigned i=0;i<4;i++) {
        put(0x8108,i>>1); put(0x8134,i&1);
        assert(probe() && sample.s1.status==(i&1) && sample.s2.status==(i>>1) && sample.s1.from_type==7);
    }
    unsigned total=reads;
    for(fail_at=1;fail_at<=total;fail_at++) assert(!probe() && sample.s1.status==UINT32_MAX);
    fail_at=0; flip=1; assert(!probe()); flip=0;
    put(0x8108,0x7fffffff); assert(!probe()); put(0x8108,0);
    put(0x8100,1); assert(!probe()); put(0x8100,0xa7);
    put(0x7008,0xb0); assert(!probe()); put(0x7008,0xa7);
    put(0x602c,4097); assert(!probe()); put(0x602c,2);
    put(0x6038,UINT64_MAX-3); assert(!probe()); put(0x6038,BASE+0x8100);
    assert(probe()); image[0xc9c24]^=1; assert(!probe());
    puts("OK: FX30 cache snapshot, key identity, all levels, origin, torn/read failures, bounds, signatures");
}
