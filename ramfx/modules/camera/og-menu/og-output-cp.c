/* SPDX-License-Identifier: GPL-3.0-only */
/* Adapted from ArcaneLantern fx30-open-gate-test contrib/fx30-6.01-1080p-oversample. */
#include "og-output-sites.h"

/* BEGIN inlined implementation: og4-screen.c */
#include "og-output-sites.h"
const unsigned preview_site_pages[] = {0x1e2000,0x1e3000,0x663000,0xde7000};
const struct site preview_expected_sites[] = {
{0x1e2f38,0,{0x4f,0xf0,0x3,0xa},{0x4f,0xf0,0x1,0xa} },
{0x1e2f3c,0,{0x8,0x25,0xdf,0xe8},{0x3,0x25,0xdf,0xe8} },
{0x1e2f90,0,{0x4f,0xf0,0x2d,0xa},{0x4f,0xf0,0x14,0xa} },
{0x1e2f94,0,{0x68,0x25,0x6,0xe0},{0x27,0x25,0x6,0xe0} },
{0x1e2f98,0,{0x4f,0xf0,0x3,0xa},{0x4f,0xf0,0x4,0xa} },
{0x1e2f9c,0,{0x8,0x25,0x2,0xe0},{0x9,0x25,0x2,0xe0} },
{0x1e2fa0,0,{0x4f,0xf0,0xf,0xa},{0x4f,0xf0,0x28,0xa} },
{0x1e2fa4,0,{0x2c,0x25,0x78,0x69},{0x63,0x25,0x78,0x69} },
{0x1e3048,1,{0x4f,0xf0,0x9,0xe},{0x4f,0xf0,0x2,0xe} },
{0x1e304c,1,{0x10,0x20,0x7,0xe0},{0x3,0x20,0x7,0xe0} },
{0x663b0c,2,{0x4,0x28,0x5a,0xd1},{0x5,0x28,0x5a,0xd1} },
{0x663b3c,2,{0x41,0xe0,0x4,0x28},{0x41,0xe0,0x5,0x28} },
{0xde78f4,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde78f8,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
{0xde791c,3,{0x0,0x0,0x26,0x0},{0x0,0x0,0x0,0x0} },
{0xde7920,3,{0x80,0x2,0x94,0x1},{0x80,0x2,0xe0,0x1} },
{0xde7944,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde7948,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
{0xde796c,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde7970,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
{0xde7994,3,{0x0,0x0,0x26,0x0},{0x0,0x0,0x0,0x0} },
{0xde7998,3,{0x80,0x2,0x94,0x1},{0x80,0x2,0xe0,0x1} },
{0xde79bc,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde79c0,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
{0xde79e4,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde79e8,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
{0xde7a0c,3,{0x0,0x0,0x26,0x0},{0x0,0x0,0x0,0x0} },
{0xde7a10,3,{0x80,0x2,0x94,0x1},{0x80,0x2,0xe0,0x1} },
{0xde7a34,3,{0x0,0x0,0x3c,0x0},{0x0,0x0,0x1a,0x0} },
{0xde7a38,3,{0x80,0x2,0x68,0x1},{0x80,0x2,0xac,0x1} },
};
const struct guard preview_guards[] = {
{1,36,16,{0x80,0xb5,0x6f,0x46,0xd7,0xf8,0xc,0xc0,0x5,0x2b,0x2f,0xd8,0x4f,0xf0,0x3,0xe} },
{1,56,16,{0x3,0xf0,0x13,0x3,0x7,0xb,0x2b,0xf,0x4f,0xf0,0x2,0xe,0x3,0x20,0xb,0xe0} },
{1,80,16,{0x1,0x20,0x4f,0xf0,0x1,0xe,0x3,0xe0,0x4f,0xf0,0x87,0xe,0x4f,0xf4,0x80,0x70} },
{0,3304,16,{0x2,0x46,0x8a,0x42,0x1,0xd1,0x0,0x20,0x70,0x47,0x0,0x20,0x5,0x29,0x18,0xd8} },
{0,3384,8,{0x3,0x0,0x0,0x0,0x3,0x0,0x0,0x0} },
{0,3856,16,{0xf0,0xb5,0x3,0xaf,0x2d,0xe9,0x0,0x7,0xd7,0xf8,0x10,0x90,0xc,0x46,0x1e,0x46} },
{0,3872,16,{0xd9,0xf8,0x0,0x0,0xd0,0xf8,0x58,0x17,0x48,0x46,0x88,0x47,0x0,0x78,0xd7,0xf8} },
{0,3904,16,{0x0,0xf0,0x2,0xb,0x13,0x32,0x2,0x2e,0x22,0xd0,0x5,0x2e,0x15,0xd1,0x40,0xf2} },
{0,3968,16,{0xa8,0xf8,0x2,0x0,0x20,0xc,0xa8,0xf8,0x4,0x40,0xa8,0xf8,0x6,0x0,0x45,0xe0} },
{0,4008,16,{0xa8,0xf8,0x4,0x40,0x4,0x28,0x19,0xd1,0xd9,0xf8,0x0,0x0,0xd0,0xf8,0x98,0x16} },
{2,2780,16,{0x3,0xaf,0x4d,0xf8,0x4,0x8d,0x16,0x46,0x80,0x46,0xd,0x46,0x30,0x46,0x13,0xf0} },
{2,2812,16,{0x30,0x68,0xd0,0xf8,0x58,0x17,0x30,0x46,0x88,0x47,0x0,0x78,0x1,0x2c,0x18,0xd1} },
{2,2832,16,{0xa8,0x7f,0x5,0x28,0x2d,0xd0,0x2,0x28,0x55,0xd1,0xb8,0xf8,0xc,0x10,0xb8,0xf8} },
{2,2884,16,{0x12,0x0,0x6,0x21,0x1,0xeb,0x80,0x0,0x4a,0xf6,0xab,0x21,0xca,0xf6,0xaa,0x21} },
{3,2284,8,{0x6a,0x0,0x0,0x0,0xac,0x1,0xac,0x1} },
{3,2300,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
{3,2324,8,{0x6b,0x0,0x0,0x0,0xaa,0x1,0xe0,0x1} },
{3,2340,8,{0x0,0x0,0x32,0x0,0x80,0x2,0x7c,0x1} },
{3,2364,8,{0x6a,0x0,0x1a,0x0,0xac,0x1,0xac,0x1} },
{3,2380,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
{3,2404,8,{0x6a,0x0,0x0,0x0,0xac,0x1,0xac,0x1} },
{3,2420,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
{3,2444,8,{0x6b,0x0,0x0,0x0,0xaa,0x1,0xe0,0x1} },
{3,2460,8,{0x0,0x0,0x32,0x0,0x80,0x2,0x7c,0x1} },
{3,2484,8,{0x6a,0x0,0x1a,0x0,0xac,0x1,0xac,0x1} },
{3,2500,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
{3,2524,8,{0x6a,0x0,0x0,0x0,0xac,0x1,0xac,0x1} },
{3,2540,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
{3,2564,8,{0x6b,0x0,0x0,0x0,0xaa,0x1,0xe0,0x1} },
{3,2580,8,{0x0,0x0,0x32,0x0,0x80,0x2,0x7c,0x1} },
{3,2604,8,{0x6a,0x0,0x1a,0x0,0xac,0x1,0xac,0x1} },
{3,2620,8,{0x0,0x0,0x47,0x0,0x80,0x2,0x52,0x1} },
};


/* END inlined implementation: og4-screen.c */
#define COUNT(a) (sizeof(a)/sizeof(*(a)))
struct plan {
    const unsigned *pages;
    const struct site *sites;
    const struct guard *checks;
    unsigned np,ns,ng;
};
#define PLAN(x) {x##site_pages,x##expected_sites,x##guards,COUNT(x##site_pages),COUNT(x##expected_sites),COUNT(x##guards)}
static const struct plan output_plan=PLAN(),screen_plan=PLAN(preview_);
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

typedef unsigned long u64;
typedef unsigned int u32;
typedef unsigned char u8;
enum { PAGE = 4096, LIMIT = 64, OPENAT = 56, CLOSE = 57, WRITE = 64,
       GETEUID = 175, MUNMAP = 215, MMAP = 222 };
typedef u64 (*alloc_fn)(u32, u32 *);
typedef u64 (*release_fn)(u32);
typedef u32 (*dma_fn)(u32, u64, u64, u32);
static dma_fn transfer;
static void barrier(void) { __asm__ volatile("dsb sy" ::: "memory"); }
struct output { const struct plan *plan; };
static void text(struct output *o,const char *msg){
    fprintf(stderr,"OG %s %s",o->plan==&output_plan?"L16":"S16",msg);
}
static void note(struct output *o,const char *msg,unsigned p,const char *tail){
    fprintf(stderr,"OG %s%#x%s",msg,o->plan->pages[p],tail);
}

struct dma { u64 phys; volatile u8 *buf; };
static __attribute__((noinline)) int read_page(struct dma *d, u32 page, u8 *capture, const u8 *compare)
{
    /* Complement every expected byte to catch silent short/no-op DMA. */
    for (unsigned i = 0; i < PAGE; ++i) d->buf[i] = compare ? (u8)~compare[i] : 0xa5;
    barrier();
    u32 rc = transfer(0, page, d->phys, PAGE);
    barrier();
    if (rc) return 0;
    for (unsigned i = 0; i < PAGE; ++i) {
        u8 b = d->buf[i];
        if (compare && b != compare[i]) return 0;
        if (capture) capture[i] = b;
    }
    return 1;
}
static __attribute__((noinline)) int write_page(struct dma *d, u32 page, const u8 *image)
{
    for (unsigned i = 0; i < PAGE; ++i) d->buf[i] = image[i];
    barrier();
    u32 rc = transfer(1, d->phys, page, PAGE);
    barrier();
    return rc == 0;
}

static int validate(struct output *o, const struct site *s, unsigned n)
{
    u32 unique[LIMIT];
    unsigned np = 0;
    for (unsigned i = 0; i < n; ++i) {
        u32 a = s[i].addr & ~(u32)(PAGE - 1);
        unsigned j = 0;
        while (j < np && a != unique[j]) ++j;
        if (j == np) {
            if (np == LIMIT) {
                text(o, "!! more than 64 unique CP pages; nothing is written\nNOT DONE: page limit\n");
                return 0;
            }
            unique[np++] = a;
        }
    }
    if (np > 4 || np != o->plan->np || n != o->plan->ns) goto invalid;
    for (unsigned i = 0; i < n; ++i) {
        if (s[i].page >= o->plan->np || (s[i].addr & 1) ||
            (s[i].addr & ~(u32)(PAGE - 1)) != o->plan->pages[s[i].page]) goto invalid;
        for (unsigned j = 0; j < i; ++j) if (s[i].addr == s[j].addr) goto invalid;
    }
    return 1;
invalid:
    text(o, "!! invalid site metadata; nothing is written\nNOT DONE: invalid patch plan\n");
    return 0;
}

#include <string.h>

/* BEGIN inlined implementation: og-l16.c */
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


/* END inlined implementation: og-l16.c */

/* BEGIN inlined implementation: og-l57.c */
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


/* END inlined implementation: og-l57.c */
static u8 before[4][PAGE], expected[4][PAGE];
static int transact(struct output *o, struct dma *d, const struct site *s, int apply)
{
    if(o->plan==&output_plan){
        extern int ramfx_og57_selected(void);
        return ramfx_og57_selected()?l57_run(d,apply):l16_run(d,apply);
    }
    int stock = 1, target = 1;
    unsigned touched = 0, written[4];
    for (unsigned p = 0; p < o->plan->np; ++p) {
        if (!read_page(d, o->plan->pages[p], before[p], 0) || !read_page(d, o->plan->pages[p], 0, before[p])) {
            note(o, "!! DMA precheck failed at ", p, "; nothing is written\n");
            text(o, "NOT DONE: precheck failed\n");
            return -1;
        }
        for (unsigned i = 0; i < PAGE; ++i) expected[p][i] = before[p][i];
    }
    for (unsigned j = 0; j < o->plan->ng; ++j) {
        const struct guard *g = &o->plan->checks[j];
        for (unsigned i=0; i<g->count; ++i)
            if (before[g->page][g->pos+i] != g->stock[i]) {
                text(o, "guard mismatch; nothing written\n");
                return -2;
            }
    }
    for (unsigned j = 0; j < o->plan->ns; ++j) for (unsigned i = 0; i < 4; ++i) {
        unsigned offset = (s[j].addr & (PAGE - 1)) + i;
        u8 b = before[s[j].page][offset];
        stock &= b == s[j].stock[i]; target &= b == s[j].target[i];
        expected[s[j].page][offset] = apply ? s[j].target[i] : s[j].stock[i];
    }
    if (!stock && !target) {
        text(o, "!! mixed or unexpected site bytes; nothing is written\nNOT DONE: global precheck refused\n");
        return -2;
    }
    if (apply == 2 || apply == 3) return (apply == 3 ? target : stock) ? 0 : -1;
    if (apply ? target : stock) {
        text(o, apply ? "NOTHING TO DO: every site already holds the target bytes\n" :
                        "NOTHING TO DO: every site already holds the stock bytes\n");
        return 0;
    }
    for (unsigned p = 0; p < o->plan->np; ++p) {
        if (!read_page(d, o->plan->pages[p], 0, before[p])) {
            note(o, "!! pre-write page comparison failed at ", p, touched ? "\n" : "; nothing is written\n");
            goto undo;
        }
        /* A failed DMA may have written part of this page. */
        unsigned different=0;
        for (unsigned i=0;i<PAGE;++i) different |= before[p][i] != expected[p][i];
        if (!different) continue;
        written[touched++] = p;
        if (!write_page(d, o->plan->pages[p], expected[p])) {
            note(o, "!! DMA write failed at ", p, "\n");
            goto undo;
        }
        if (!read_page(d, o->plan->pages[p], 0, expected[p])) {
            note(o, "!! full-page readback failed at ", p, "\n");
            goto undo;
        }
    }
    text(o, apply ? "DONE: every site holds the target bytes; full pages verified\n" :
                    "DONE: every site holds the stock bytes; full pages verified\n");
    return 0;
undo:;
    int incomplete = 0;
    unsigned count = touched;
    while (touched) {
        unsigned p = written[--touched];
        /* Restore the verified entry state, even for a failed putback. */
        int wrote = write_page(d, o->plan->pages[p], before[p]);
        int verified = read_page(d, o->plan->pages[p], 0, before[p]);
        if (!wrote || !verified) {
            incomplete = 1;
            note(o, "!! UNDO INCOMPLETE at ", p, "\n");
        }
    }
    text(o, incomplete ? "NOT DONE: battery pull required\n" : count ?
            "NOT DONE: original pages restored and verified\n" : "NOT DONE: no CP write attempted\n");
    return incomplete ? -2 : -1;
}

/* Called only from the native menu UI thread. No constructor, flash or
   service result file. Use the camera's already loaded DMA implementation. */
int sensor(struct dma *,int);
int select_matrix(struct dma *d, int pack);
static int cp_session_body(int apply,const struct plan *plan, int (*probe)(struct dma *))
{
    struct output o = {plan};
    int rc = -1;
    if (plan && !validate(&o, plan->sites, plan->ns))
        return -1;

    void *lib = dlopen("libsencore.so", RTLD_LAZY | RTLD_NOLOAD);
    void *lookup = lib ? lib : RTLD_DEFAULT;
    alloc_fn alloc = (alloc_fn)dlsym(lookup, "_Z9dmm_allocjPj");
    release_fn release = (release_fn)dlsym(lookup, "_Z8dmm_freej");
    transfer = (dma_fn)dlsym(lookup, "sen_dma_transfer");
    if (!alloc || !release || !transfer)
        goto done;
    u32 h = 0;
    u64 phys = alloc(PAGE, &h);
    if (!phys)
        goto done;
    if (!(phys & 63) && phys >= 0x400000000UL && phys <= 0x500000000UL - PAGE) {
        int fd = open("/dev/mem", O_RDWR | O_SYNC);
        if (fd >= 0) {
            u64 lead = phys & (PAGE - 1);
            size_t len = (lead + PAGE + PAGE - 1) & ~(u64)(PAGE - 1);
            void *map = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)(phys - lead));
            if (map != MAP_FAILED) {
                struct dma d = {phys, (volatile u8 *)map + lead};
                if (probe) rc = probe(&d);
                else if (!plan) rc = select_matrix(&d, apply);
                else if (apply >= 4) rc = sensor(&d, apply-4);
                else rc = transact(&o, &d, plan->sites, apply);
                munmap(map, len);
            }
            close(fd);
        }
    }
    release(h);
done:
    if (lib)
        dlclose(lib);
    return rc;
}

static int run_cp_session(int apply,const struct plan *plan, int (*probe)(struct dma *))
{
#ifdef RAMFX_SENSOR_TRACE
    /* transfer is shared. Never block a menu callback behind the sampler. */
    static unsigned char busy;
    if (__atomic_test_and_set(&busy, __ATOMIC_ACQUIRE)) return -1;
#endif
    int rc = cp_session_body(apply, plan, probe);
#ifdef RAMFX_SENSOR_TRACE
    __atomic_clear(&busy, __ATOMIC_RELEASE);
#endif
    return rc;
}

static int run_cp(int apply,const struct plan *plan)
{
    return run_cp_session(apply, plan, NULL);
}

int ramfx_og_output_cp(int op){if(op<4)l16_detail="L16 setup";return run_cp(op,&output_plan);}
int ramfx_og_preview_cp(int op){return run_cp(op,&screen_plan);}
