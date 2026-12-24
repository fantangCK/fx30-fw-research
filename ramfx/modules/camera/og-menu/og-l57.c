#include "og-output-context.h"
#include <string.h>
/* FX30 6.01 og57cp_fx30_v1: the 5.7K output step.  Three independent 64-byte
 * line edits across two coprocessor pages, each with the same careful
 * read-verify-write-verify protocol as l16_run, with undo in reverse order. */
struct l57_edit { u8 off; u8 stock[4]; u8 target[4]; };
struct l57_guard { u8 off,len; u8 bytes[8]; };
struct l57_line { u32 base; u8 nguard; u8 nedit; struct l57_guard g[2]; struct l57_edit e[2]; };
static const struct l57_line l57_lines[3] = {
    {0x155d440, 1, 2,
        {{0x00, 4, {0x3e,0x04,0x00,0x00}}},
        {{0x04, {0x00,0x0f,0x70,0x08}, {0x80,0x16,0x00,0x0f}},
         {0x08, {0xd9,0x02,0x00,0x00}, {0x3f,0x04,0x00,0x00}}}},
    {0x155d600, 2, 1,
        {{0x28, 8, {0,0,0,0,0,0,0,0}},
         {0x34, 4, {0,0,0,0}}},
        {{0x30, {0,0,0,0}, {3,0,0,0}}}},
    {0x20b6c80, 1, 2,
        {{0x00, 8, {0x45,0x04,0x00,0x00,0x80,0x8c,0x0b,0x02}}},
        {{0x08, {0x46,0x04,0x00,0x00}, {0x3f,0x04,0x00,0x00}},
         {0x0c, {0x88,0x8c,0x0b,0x02}, {0x60,0x8d,0x0b,0x02}}}},
};
static int l57_read(struct dma *d, u32 base, u8 line[64]) {
    u8 sample[64];
    for (unsigned pass=0;pass<2;pass++) {
        for (unsigned j=0;j<64;j++) d->buf[j]=pass?(u8)~sample[j]:0xa5;
        barrier();
        u32 rc=transfer(0,base,d->phys,64);
        barrier();
        if(rc){l16_detail="L57 DMA";return -1;}
        for(unsigned j=0;j<64;j++){
            u8 b=d->buf[j];
            if(pass && sample[j]!=b){l16_detail="L57 busy";return -1;}
            sample[j]=b;
        }
    }
    memcpy(line,sample,64);
    return 0;
}
static int l57_write(struct dma *d, u32 base, const u8 line[64]) {
    for(unsigned j=0;j<64;j++)d->buf[j]=line[j];
    barrier();
    u32 rc=transfer(1,d->phys,base,64);
    barrier();
    return rc==0;
}
/* One line: verify guards, classify stock/target, write if op<2. */
static int l57_line_run(struct dma *d, const struct l57_line *L, int op) {
    u8 orig[64],next[64],now[64];
    if(l57_read(d,L->base,orig))return -1;
    for(unsigned g=0;g<L->nguard;g++)
        if(memcmp(orig+L->g[g].off,L->g[g].bytes,L->g[g].len)){l16_detail="L57 guard";return -2;}
    int stock=1,target=1;
    for(unsigned e=0;e<L->nedit;e++){
        if(memcmp(orig+L->e[e].off,L->e[e].stock,4))stock=0;
        if(memcmp(orig+L->e[e].off,L->e[e].target,4))target=0;
    }
    if(!stock && !target){l16_detail="L57 word";return -2;}
    if((op&1)?target:stock)return 0;
    if(op>=2){l16_detail="L57 state";return -1;}
    if(l57_read(d,L->base,now) || memcmp(now,orig,64)){l16_detail="L57 race";return -1;}
    memcpy(next,orig,64);
    for(unsigned e=0;e<L->nedit;e++)
        memcpy(next+L->e[e].off,(op&1)?L->e[e].target:L->e[e].stock,4);
    int ok=l57_write(d,L->base,next);
    if(l57_read(d,L->base,now)){l16_detail="L57 verify";return -2;}
    if(ok && !memcmp(now,next,64))return 0;
    l16_detail="L57 write";
    if(!memcmp(now,orig,64))return -1;
    if(memcmp(now,next,64)){l16_detail="L57 drift";return -2;}
    if(!l57_write(d,L->base,orig) || l57_read(d,L->base,now) || memcmp(now,orig,64)){
        l16_detail="L57 undo";return -2;
    }
    return -1;
}
int l57_run(struct dma *d, int op) {
    if(op>=2){
        int bad=0;
        for(unsigned i=0;i<3;i++)bad|=l57_line_run(d,&l57_lines[i],op)!=0;
        return bad?-1:0;
    }
    int done=0;
    for(unsigned i=0;i<3;i++){
        if(l57_line_run(d,&l57_lines[i],op)){
            int bad=0;
            while(done){
                --done;
                bad|=l57_line_run(d,&l57_lines[done],op?0:1)!=0;
            }
            return bad?-2:-1;
        }
        done++;
    }
    return 0;
}

