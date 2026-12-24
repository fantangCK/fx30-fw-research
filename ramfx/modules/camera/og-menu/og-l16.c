#include "og-output-context.h"
#include "og-output-sites.h"
#include <string.h>
#include <stdio.h>
/* FX30 6.01. The first guard straddles the preceding and target lines.
 * Sample both lines, but write only the 64 bytes containing the size word.
 * A failed write may already have reached the CP. Re-read before undo. */
char *l16_detail="L16 setup";
const char *ramfx_l16_detail(void){return l16_detail;}
#define LBASE (expected_sites[0].addr & ~63u)
#define WPOS (expected_sites[0].addr & 63u)
static int l16_read(struct dma *d,u8 line[64],int full){
    u8 sample[128];
    for(unsigned pass=0;pass<2;pass++){
        for(unsigned j=0;j<128;j++)d->buf[j]=pass?(u8)~sample[j]:0xa5;
        barrier();
        u32 rc=transfer(0,LBASE-64,d->phys,128);
        barrier();
        if(rc){l16_detail="L16 DMA";return -1;}
        for(unsigned j=0;j<128;j++){
            u8 b=d->buf[j];
            if(pass && j>=60 && (full || j<76) && sample[j]!=b){l16_detail="L16 busy";return -1;}
            sample[j]=b;
        }
    }
    if(memcmp(sample+60,guards[0].stock,8)){
        fprintf(stderr,"FX30_RAMFX_L16_GUARD addr=%#x actual=",LBASE-4);
        for(unsigned i=60;i<68;i++)fprintf(stderr,"%02x",sample[i]);
        fprintf(stderr," expected=");
        for(unsigned i=0;i<8;i++)fprintf(stderr,"%02x",guards[0].stock[i]);
        fprintf(stderr,"\n");
        l16_detail="L16 G1";return -2;
    }
    if(memcmp(sample+72,guards[1].stock,4)){
        fprintf(stderr,"FX30_RAMFX_L16_GUARD addr=%#x actual=",LBASE+8);
        for(unsigned i=72;i<76;i++)fprintf(stderr,"%02x",sample[i]);
        fprintf(stderr," expected=");
        for(unsigned i=0;i<4;i++)fprintf(stderr,"%02x",guards[1].stock[i]);
        fprintf(stderr,"\n");
        l16_detail="L16 G2";return -2;
    }
    memcpy(line,sample+64,64);
    return 0;
}
static int l16_write(struct dma *d,const u8 line[64]){
    for(unsigned j=0;j<64;j++)d->buf[j]=line[j];
    barrier();
    u32 rc=transfer(1,d->phys,LBASE,64);
    barrier();
    return rc==0;
}
int l16_run(struct dma *d,int op){
    u8 orig[64],next[64],now[64];
    const struct site *s=expected_sites;
    int rc=l16_read(d,orig,op<2);
    if(rc)return rc;
    int stock=!memcmp(orig+WPOS,s->stock,4);
    int target=!memcmp(orig+WPOS,s->target,4);
    if(!stock && !target){l16_detail="L16 word";return -2;}
    if((op&1)?target:stock)return 0;
    l16_detail=target?"L16 2560":"L16 2160";
    if(op>=2)return -1;
    if(l16_read(d,now,1) || memcmp(now,orig,64)){l16_detail="L16 race";return -1;}
    memcpy(next,orig,64);
    memcpy(next+WPOS,op?s->target:s->stock,4);
    int ok=l16_write(d,next);
    if(l16_read(d,now,1)){l16_detail="L16 verify";return -2;}
    if(ok && !memcmp(now,next,64))return 0;
    l16_detail="L16 write";
    if(!memcmp(now,orig,64))return -1;
    if(memcmp(now,next,64)){l16_detail="L16 drift";return -2;}
    if(!l16_write(d,orig) || l16_read(d,now,1) || memcmp(now,orig,64)){
        l16_detail="L16 undo";return -2;
    }
    return -1;
}

