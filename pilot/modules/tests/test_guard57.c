#include "../playback/guard57.h"
#include <assert.h>
#include <stdio.h>
static uint32_t image[0x100000/4];
static int writes, fault;
static int store(uintptr_t addr,uint32_t word)
{
    ++writes;
    if (fault==1) return -1;
    *(uint32_t *)addr=fault==3 ? 0 : word;
    return fault==2 ? -1 : 0;
}
int main(int argc,char **argv)
{
    if (argc==2) {
        FILE *f=fopen(argv[1],"rb"); assert(f);
        assert(fread(image,1,sizeof image,f)==sizeof image); fclose(f);
    } else {
        memcpy(image+0xffa00/4,"\xfd\x7b\xba\xa9\x01\x03\x80\x52\xfd\x03\x00\x91\xf5\x5b\x02\xa9",16);
        memcpy(image+PB57_END/4,"\x60\x00\x80\x52\xbf\x37\x01\x39\xbf\x3b\x01\x39\xa0\x33\x01\x39",16);
        image[PB57_SITE/4]=PB57_STOCK;
    }
    uintptr_t b=(uintptr_t)image;
    struct guard57 g={0};
    assert(guard57_change(&g,b,1,store)==1 && image[PB57_SITE/4]==0x1400006a);
    assert(guard57_change(&g,b,1,store)==1 && writes==1);
    assert(guard57_change(&g,b+4,0,store)<0);
    fault=1; assert(guard57_change(&g,b,0,store)<0 && g.owner==b);
    fault=0; assert(!guard57_change(&g,b,0,store) && image[PB57_SITE/4]==PB57_STOCK);
    image[PB57_END/4]^=1; assert(guard57_change(&g,b,1,store)<0); image[PB57_END/4]^=1;
    image[PB57_SITE/4]=PB57_STOP; assert(guard57_change(&g,b,1,store)<0);
    image[PB57_SITE/4]=PB57_STOCK; fault=2;
    assert(guard57_change(&g,b,1,store)<0 && !g.owner && image[PB57_SITE/4]==PB57_STOCK);
    fault=3; assert(guard57_change(&g,b,1,store)<0 && g.fault);
    puts("OK: 5.7K playback guard ownership, error branch, rollback and fault latch");
}
