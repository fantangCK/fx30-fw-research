// SPDX-License-Identifier: GPL-3.0-only
// FX30 6.01 only. Serialized by the OG lock. Data layout from tables.py.
#define _POSIX_C_SOURCE 200809L
#include <string.h>

/* BEGIN inlined implementation: og-output-cp.c */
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
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_mutex_lock,pthread_mutex_lock@GLIBC_2.17");
__asm__(".symver pthread_mutex_unlock,pthread_mutex_unlock@GLIBC_2.17");
#endif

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
    for (unsigned j = 0; j < o->plan->ns; ++j) for (unsigned i = 0; i < 4; ++i) {
        unsigned offset = (s[j].addr & (PAGE - 1)) + i;
        u8 b = before[s[j].page][offset];
        stock &= b == s[j].stock[i]; target &= b == s[j].target[i];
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
    int rc = cp_session_body(apply, plan, probe);
    __atomic_clear(&busy, __ATOMIC_RELEASE);
    return rc;
#else
    /* transfer and the shared line buffers are not reentrant.  Production CP
     * operations are short, so wait rather than fail a user action when the
     * ADC watchdog happens to be verifying the selector bytes. */
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&lock);
    int rc = cp_session_body(apply, plan, probe);
    pthread_mutex_unlock(&lock);
    return rc;
#endif
}

static int run_cp(int apply,const struct plan *plan)
{
    return run_cp_session(apply, plan, NULL);
}

int ramfx_og_output_cp(int op){if(op<4)l16_detail="L16 setup";return run_cp(op,&output_plan);}
int ramfx_og_preview_cp(int op){return run_cp(op,&screen_plan);}

/* END inlined implementation: og-output-cp.c */
#include "og4-data.h"
#if RAMFX_OG4_HS422_LAB
#include "og4-hs50.h"
#endif
#if RAMFX_OG4_ORDER_LAB || RAMFX_OG4_HS422_LAB
#include "og4-order.h"
#endif
#include "og-ntsc.h"
extern int ramfx_og_region(void);
static int sensor_region=-1;
#include "og57-data.h"
/* Blob selection is latched: it may only change while nothing is applied,
 * so a restore always uses the same tables as the matching apply. */
extern int ramfx_og4_owned(void);
static int og57_sel;
static u8 raw[(unsigned)END>(unsigned)END57?END:END57];
static unsigned sel_ap(void){return og57_sel?AP57:AP;}
static unsigned sel_lm(void){return og57_sel?LM57:LM;}
static unsigned sel_end(void){return og57_sel?END57:END;}
static const u8 *sel_packed(void){return og57_sel?packed57:packed;}
int ramfx_og57_select(int on){
    if(ramfx_og4_owned())return -1;
    sensor_region=ramfx_og_region();
    if((unsigned)sensor_region>1)return -1;
    og57_sel=!!on;
    return 0;
}
int ramfx_og57_selected(void){return og57_sel;}
static int unpack(void){
    const u8 *pk=sel_packed();
    unsigned sz=og57_sel?sizeof packed57:sizeof packed;
    unsigned end=sel_end();
    unsigned j=0;
    for(unsigned i=0;i<sz;){
        u8 b=pk[i++];
        if(b==255){
            if(i==sz)return 0;
            unsigned n=pk[i++];
            if(n){
                if(sz-i<2 || n>end-j)return 0;
                unsigned dist=pk[i]+256u*pk[i+1];
                i+=2;
                if(!dist || dist>j)return 0;
                while(n--){raw[j]=raw[j-dist];j++;}
                continue;
            }
        }
        if(j>=end)return 0;
        raw[j++]=b;
    }
#if RAMFX_OG4_HS422_LAB
    if (!og57_sel && j==end && ramfx_og50_ordered()) return og4_order(raw+AP,LM-AP);
#elif RAMFX_OG4_ORDER_LAB
    if (!og57_sel && j==end) return og4_order(raw+AP,LM-AP);
#endif
    return j==end;
}
static u32 word(const u8 *p){u32 w;memcpy(&w,p,4);return w;}
struct row { u32 a,n; const u8 *from,*to; };
static struct row rows[560];
static u8 line[4096],again[4096];
static int pointer(u32 a){return a>=0x108000 && a<0x10000000 && !(a&3);}
static int lines(struct dma *d,u32 a,u32 n,u8 *out){
    if(a<0x108000 || a>=0x10000000 || n>4096 || n>0x10000000-a)return 0;
    for(int k=0;k<2;k++){
        for(u32 j=0;j<n;j++)d->buf[j]=k?(u8)~out[j]:0xa5;
        barrier();
        if(transfer(0,a,d->phys,n))return 0;
        barrier();
        for(u32 j=0;j<n;j++){
            if(k && out[j]!=d->buf[j])return 0;
            out[j]=d->buf[j];
        }
    }
    return 1;
}
static u8 *fetch(struct dma *d,u32 a,u32 n){
    return pointer(a)&&lines(d,a&~63u,((a&63)+n+63)&~63u,line)?line+(a&63):NULL;
}
static const u8 *offsets;
#ifdef RAMFX_OG_MSC_TEST
/* FW 6.01, 46d2ec/46d300. Sequential samples, not a crash history. */
/* Diagnostic reads only. Keep full-line equality for all patch transactions. */
static int refresh_field(struct dma *d,u32 addr,unsigned off,unsigned len,u32 *value){
    u8 first[64],second[64];
    for(unsigned pass=0;pass<2;pass++){
        for(unsigned i=0;i<64;i++)d->buf[i]=pass?(u8)~first[i]:0xa5;
        barrier();
        if(transfer(0,addr,d->phys,64))return -1;
        barrier();
        for(unsigned i=0;i<64;i++)(pass?second:first)[i]=d->buf[i];
    }
    if(memcmp(first+off,second+off,len))return -2;
    *value=first[off];
    if(len==4)*value=word(first+off);
    if(len==2)*value|=(u32)first[off+1]<<8;
    int changed=memcmp(first,second,64)!=0;
    /* 46d424: sequence reference; 46d496: last successful L0 output. */
    if(addr==0x01571dc0){
        if(memcmp(first+0x28,second+0x28,4))changed|=2;
        if(memcmp(first+0x3c,second+0x3c,4))changed|=4;
    }
    return changed;
}
static int refresh_sample(struct dma *d){
    u32 count,flags;
    int r=refresh_field(d,0x01571dc0,0x34,4,&count);
    if(r<0)return r==-1?-2:-3;
    if(count>0xffff)return -4;
    int f=refresh_field(d,0x0155d500,0x2f,1,&flags);
    if(f<0)return f==-1?-5:-6;
    /* 46d476 sets the transient request, 46d484 sets its companion. */
    u32 lost;
    int l=refresh_field(d,0x01615400,0x11,2,&lost);
    if(l<0)return l==-1?-7:-8;
    unsigned bits=(!!(lost&255)) | ((!!(lost>>8))<<1);
    return (int)((count<<8)|flags|((r&1)<<24)|(f<<25)|((r>>1)<<26)|(bits<<28));
}
int ramfx_refresh_sample(void){return run_cp_session(0,NULL,refresh_sample);}
#endif
static int layout(struct dma *d){
    u8 *p=raw;
    for(int i=0;i<9;i++){
        u32 n=word(p+2)>>16;
        rows[i]=(struct row){word(p),n,p+6,p+6+n};
        p+=6+2*n;
    }
    offsets=p;p+=48;
    u8 *q=fetch(d,0x13bd0d8,4);
    if(!q || !pointer(word(q)) || !(q=fetch(d,word(q)+0x690,4)) ||
       !(q=fetch(d,word(q),24)))return 0;
    u32 n=word(q+4),ids=word(q+8),base=word(q+16);
    if(!n || n>64 || !pointer(base) || base+352*n>0x10000000 || !(q=fetch(d,ids,n*4)))return 0;
    /* Restore with the same timing table even if the UI has changed. */
    int region=ramfx_og4_owned()?sensor_region:ramfx_og_region();
    if((unsigned)region>1)return 0;
    for(int r=9;r<14;r++,p+=52){
        int found=0;
        for(u32 j=0;j<n;j++)if(word(q+j*4)==word(p)){
            if(found++)return 0;
            const u8 *rec=region?p+4:ntsc_records[r-9];
            rows[r]=(struct row){base+j*352,24,rec,rec+24};
        }
        if(!found)return 0;
    }
    return p==raw+sel_ap();
}
static int sensor_site(struct dma *d,int i,int from,int put,int undo){
    struct row s=rows[i];
    u32 a=s.a&~63u,lead=s.a-a,n=(lead+(i<9?s.n:352)+63)&~63u;
    if(!lines(d,a,n,line))return 0;
    for(u32 j=0;j<s.n;j++){
        u32 k=lead+(i<9?j:(u32)offsets[2*j]+256u*offsets[2*j+1]);
        u8 x=s.from[j],y=s.to[j],b=line[k];
        if(b!=(from?y:x) && (!undo || b!=(from?x:y)))return 0;
        if(put)line[k]=from?x:y;
    }
    if(!put)return 1;
    if(!lines(d,a,n,again))return 0;
    // Re-read and reject a race including unrelated bytes in the same lines.
    for(u32 j=0;j<s.n;j++){
        u32 k=lead+(i<9?j:(u32)offsets[2*j]+256u*offsets[2*j+1]);
        if(!undo && again[k]!=(from?s.to[j]:s.from[j]))return 0;
        if(undo && again[k]!=s.to[j] && again[k]!=s.from[j])return 0;
        again[k]=line[k];
    }
    if(memcmp(line,again,n))return 0;
    for(u32 j=0;j<n;j++)d->buf[j]=line[j];
    barrier();
    int err=transfer(1,d->phys,a,n);
    barrier();
    return !err && lines(d,a,n,again) && !memcmp(line,again,n);
}
int sensor(struct dma *d,int op){
    int from=op>=2?op-2:!op;
    if(!unpack() || !layout(d))return -1;
    u32 saved[5];
    for(int i=0;i<14;i++){
        if(i>=9)saved[i-9]=rows[i].a;
        if(!sensor_site(d,i,from,0,0))return -1;
    }
    if(op>=2)return 0;
    int done=0;
    while(done<14){
        if(!layout(d))return -2;
        for(int i=0;i<5;i++)if(saved[i]!=rows[i+9].a)return -2;
        int i=op?done:13-done;
        done++;
        if(!sensor_site(d,i,from,1,0)){
            int bad=0;
            while(done){
                --done;
                if(!layout(d))return -2;
                for(int j=0;j<5;j++)if(saved[j]!=rows[j+9].a)return -2;
                bad|=!sensor_site(d,op?done:13-done,op,1,1);
            }
            return bad?-2:-1;
        }
    }
    return 0;
}
struct ap {volatile u8 *av,*lm; u64 size; int fd,pm;};
#define AVBASE 0x401000000UL
static int match(struct ap *m,struct row s,int lm,const u8 *want){
    u8 b[16];
    if(lm ? s.a+s.n>m->size : s.a<0x390000 || s.a+s.n>0x3cf000)return 0;
    volatile u8 *p=lm?m->lm+s.a:m->av+(s.a-0x390000);
    for(u32 j=0;j<s.n;j++)if(p[j]!=want[j])return 0;
    return lm || (pread(m->fd,b,s.n,AVBASE+s.a)==s.n && !memcmp(b,want,s.n));
}
static int put(struct ap *m,struct row s,int lm,const u8 *want){
    if(lm){
        if(pwrite(m->pm,want,s.n,(off_t)(m->lm+s.a))!=s.n)return 0;
    }else for(u32 j=0;j<s.n;j++)m->av[s.a-0x390000+j]=want[j];
    barrier();
    return match(m,s,lm,want);
}
static int encoder(struct ap *m,int op){
    if(!unpack())return -1;
    int count=0,from=op>=2?op-2:!op;
    /* 5.7K applies every libmpr row: the g_videoParamComb input-resolution
       rows are record-critical — skipping them (55a10a5, meant to drop only
       the playback rows) left the encoder input at 3840x2160 against a
       5760x3840 pipeline and recording restarted the camera at record
       start.  This is the exact 65c54c9 behaviour validated by the first
       FX30 5760x3840 recording. */
    for(u8 *p=raw+sel_ap();p<raw+sel_end();){
        u32 n=p[4],change=p[5];
        struct row s={word(p),n,p+6,p+6+(change?n:0)};
        if(!match(m,s,p>=raw+sel_lm(),from?s.to:s.from))return -1;
        if(change)rows[count++]=s;
        p+=6+n*(1+change);
    }
    if(op>=2)return 0;
    int order[560],done=0;
    for(int k=0;k<count;k++){
        int i=op?k:count-1-k;
        struct row s=rows[i];
        int lm=s.from>=raw+sel_lm();
        if(!match(m,s,lm,from?s.to:s.from))goto undo;
        order[done++]=i;
        if(!put(m,s,lm,op?s.to:s.from))goto undo;
    }
    return 0;
undo:;
    int bad=0;
    while(done){
        struct row s=rows[order[--done]];
#if RAMFX_OG4_HS422_LAB
        if(ramfx_og50_ordered()){
            int lm=s.from>=raw+sel_lm();
            if(match(m,s,lm,from?s.to:s.from))continue;
            if(!match(m,s,lm,from?s.from:s.to)){bad=1;continue;}
        }
#endif
        bad|=!put(m,s,s.from>=raw+sel_lm(),from?s.to:s.from);
    }
    return bad?-2:-1;
}
int ramfx_og_encoder(int op){
    struct ap m={.pm=-1};
    FILE *f=fopen("/proc/self/maps","r");
    if(!f)return -1;
    char buf[512],path[256],perm[5];
    u64 a,b,off;
    int matches=0,rc=-1;
    while(fgets(buf,sizeof buf,f)){
        if(sscanf(buf,"%lx-%lx %4s %lx %*s %*s %255s",&a,&b,perm,&off,path)!=5 ||
           off || strcmp(path,"/usr/lib/libmpr.so") || perm[0]!='r' || perm[3]!='p' || b<=a)continue;
        matches++;m.lm=(volatile u8*)a;m.size=b-a;
    }
    fclose(f);
    if(matches!=1)return -1;
    m.fd=open("/dev/mem",op>=2?O_RDONLY:O_RDWR);
    if(m.fd<0)return -1;
    m.av=mmap(NULL,0x3f000,op>=2?PROT_READ:PROT_READ|PROT_WRITE,MAP_SHARED,m.fd,AVBASE+0x390000);
    if(m.av!=MAP_FAILED){
        if(op>=2 || (m.pm=open("/proc/self/mem",O_RDWR))>=0)rc=encoder(&m,op);
        if(m.pm>=0)close(m.pm);
        munmap((void*)m.av,0x3f000);
    }
    close(m.fd);
    return rc;
}

#include "../../features.h"
#include "../../adc14/adc14.h"
static int read_matrix(void *ctx, unsigned address, u8 *out, unsigned size)
{
    return lines(ctx, address, size, out);
}

#ifdef RAMFX_SENSOR_LAB

/* BEGIN inlined implementation: sensor-shadow.c */
#include "sensor-shadow.h"
/* FX30 6.01 descriptor RAM, not physical register readback. Each row is
 * {u16 command, u8 data, u8 reserved}. Stock loader columns 11 and 12. */
int sensor_shadow(void *ctx, adc14_stable_reader read_line, unsigned char out[7])
{
    static const struct { unsigned addr, cmd; unsigned char slow, fast; } fields[] = {
        {0x1123de8, 0x001, 1, 2}, {0x1123ef8, 0x052, 0x7e, 0x90},
        {0x1123efc, 0x053, 0, 4}, {0x1123f78, 0x0d7, 0x82, 2},
        {0x1123f7c, 0x0d8, 0x11, 0x10}, {0x112400c, 0x515, 3, 0},
        {0x11241e8, 0xa83, 3, 1}
    };
    unsigned char buf[64];
    int slow = 1, fast = 1;
    for (unsigned pass=0; pass<2; ++pass) {
        unsigned prev = 0;
        for (unsigned i=0; i<7; ++i) {
            unsigned base = fields[i].addr & ~63u, k = fields[i].addr & 63u;
            if (base != prev && read_line(ctx, base, buf, sizeof buf) != 1) return -2;
            prev = base;
            if ((buf[k] | ((unsigned)buf[k+1]<<8)) != fields[i].cmd) return -3;
            unsigned char v = buf[k+2];
            if (pass && out[i] != v) return -4;
            out[i] = v;
            slow &= v == fields[i].slow;
            fast &= v == fields[i].fast;
        }
    }
    return slow ? 11 : fast ? 12 : 0;
}


/* END inlined implementation: sensor-shadow.c */
#ifdef RAMFX_SENSOR_TRACE

/* BEGIN inlined implementation: sensor-trace.c */
#include "sensor-trace.h"
/* Read-only CP shadow trace. No worker access to camera UI objects. */
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_detach,pthread_detach@GLIBC_2.17");
#endif

#ifdef RAMFX_SELECT_V7
#include "sensor-selector.h"
#endif
#ifdef RAMFX_WATCH_V8
#define TRACE_SECONDS 15
#else
#define TRACE_SECONDS 8
#endif
struct trace_result {
#ifdef RAMFX_WATCH_V8
    unsigned count_a0, count_a1, back_ms, back_seen, invalid;
#endif
#ifdef RAMFX_SELECT_V7
    struct selector_sample select[3];
    int select_guard;
#endif
    unsigned polls, errors, changes, hits, hints, elapsed;
    int first, last, status;
#ifdef RAMFX_TRACE_V4
    unsigned mode, index, marker, mode_ms, mode_errors, mode_reads, mode_hits;
    int controller;
#endif
#ifdef RAMFX_TRACE_V3
    unsigned ref_first, ref_last, ref_count, ref_errors, ref_changes, ref_ms;
    unsigned near_ref, near_ms, shadow_ms, near_valid;
    int guard;
#endif
};
static struct trace_result trace_result;
static atomic_int trace_active, trace_stop;
static long trace_ms(void)
{
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) return -1;
    return t.tv_sec*1000L + t.tv_nsec/1000000;
}

#ifdef RAMFX_TRACE_V4
/* Stock singleton 8e77fc, vtable 8e7806. 352c54 stores the request,
 * 352c68 the lookup index. Neither proves physical sensor acceptance. */
static unsigned trace_word(const unsigned char *p)
{
    unsigned v;
    memcpy(&v,p,4);
    return v;
}
static int controller_guard(void *ctx, adc14_stable_reader read_line)
{
    unsigned char buf[64];
    if (read_line(ctx,0x13bd0c0,buf,64)!=1) return -2;
    if (trace_word(buf+24)!=0x13bd364) return -3;
    if (read_line(ctx,0x13bd340,buf,64)!=1) return -2;
    return trace_word(buf+36)==0xd10c4c ? 1 : -3;
}
static void sample_controller(struct trace_result *r, void *ctx,
                              adc14_stable_reader read_line, unsigned marker)
{
    unsigned char buf[64];
    if (r->controller!=1 || r->mode_errors>=4) return;
    if (read_line(ctx,0x13bd880,buf,64)!=1) { ++r->mode_errors; return; }
    unsigned id=trace_word(buf+24), idx=buf[36];
    ++r->mode_reads;
    unsigned bit = id==0xa000 && idx==25 ? 1 : id==0xa100 && idx==26 ? 2 : 0;
    /* Keep the first matched pair, otherwise the last candidate observation. */
    if (!r->mode_hits) {
        r->mode=id; r->index=idx; r->marker=marker; r->mode_ms=r->elapsed;
    }
#ifdef RAMFX_WATCH_V8
    /* Ordered controller samples only. Never combine a Shadow and a Drive hit. */
    if (bit==1) ++r->count_a0;
    else if (bit==2) {
        ++r->count_a1;
        if (r->count_a0 && !r->back_seen) {
            r->back_ms=r->elapsed;
            r->back_seen=1;
        }
    } else if (id==0xa000 || id==0xa100) ++r->invalid;
#endif
    r->mode_hits |= bit;
}
#endif

/* Poll command 0001. Recheck all seven on a new candidate, including
 * retries after torn reads. A marker alone never counts as a match. */
static int trace_poll(struct trace_result *r, void *ctx, adc14_stable_reader read_line)
{
    unsigned char buf[64], data[7];
    if (read_line(ctx, 0x1123dc0, buf, 64) != 1) return -2;
    if (buf[40] != 1 || buf[41]) return -3;
    int v = buf[42];
#ifdef RAMFX_WATCH_V8
    int previous=r->last;
#endif
    if (!r->polls) r->first = v;
    else if (v != r->last) ++r->changes;
    r->last = v;
    ++r->polls;
#ifdef RAMFX_WATCH_V8
    /* Poll independently of Shadow every fifth poll; also sample candidate edges. */
    if (r->polls%5==1 || ((v==1 || v==2) && v!=previous))
        sample_controller(r,ctx,read_line,v);
#endif
    if (v != 1 && v != 2) return 0;
    unsigned bit = 1u << (v-1);
    r->hints |= bit;
#if defined(RAMFX_TRACE_V4) && !defined(RAMFX_WATCH_V8)
    if (!(r->mode_hits & bit) && r->mode_reads<16) sample_controller(r,ctx,read_line,v);
#endif
    if (r->hits & bit) return 0;
    int rc = sensor_shadow(ctx, read_line, data);
    if (rc < 0) return rc;
    if (data[0] != v) return -4;
    if (rc == 10+v) r->hits |= bit;
    return 0;
}

#ifdef RAMFX_TRACE_V3
/* The sync comparison record is NOT a live request or a hardware readback.
 * Check the stock copy routine and getter before reading its first word. */
static int sync_guard(void *ctx, adc14_stable_reader read_line)
{
    static const unsigned char code[] = {
        0x4d,0xf6,0x28,0x51,0xc0,0xf2,0x2d,0x11,0x81,0xe8,0x0c,0x50,
        0x80,0xbd,0x4d,0xf6,0x28,0x50,0xc0,0xf2,0x2d,0x10,0x70,0x47
    };
    unsigned char buf[128];
    if (read_line(ctx,0xa89e80,buf,128)!=1) return -2;
    return memcmp(buf+46,code,sizeof code) ? -3 : 1;
}
static void sync_sample(struct trace_result *r, void *ctx, adc14_stable_reader read_line,
                        unsigned ms, int near_hit)
{
    unsigned char buf[64];
    if (read_line(ctx,0x12ddd00,buf,64)!=1) { ++r->ref_errors; return; }
    unsigned v;
    memcpy(&v,buf+40,sizeof v);
    if (!r->ref_count) r->ref_first=v;
    else if (v!=r->ref_last && !r->ref_changes++) r->ref_ms=ms;
    r->ref_last=v;
    ++r->ref_count;
    if (near_hit) { r->near_ref=v; r->near_ms=ms; r->near_valid=1; }
}
#endif
static int trace_run(struct dma *d)
{
    struct trace_result *r = &trace_result;
    long start = trace_ms();
    if (start < 0) return -5;
#ifdef RAMFX_TRACE_V3
    if (atomic_load(&trace_stop)) return 2;
    r->guard=sync_guard(d,read_matrix);
#ifdef RAMFX_TRACE_V4
    r->controller=controller_guard(d,read_matrix);
#ifdef RAMFX_SELECT_V7
    r->select_guard=selector_guard(d,read_matrix);
    if (r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[0],d,read_matrix);
#endif
#endif
#endif
    for (unsigned i=0; i<TRACE_SECONDS*200; ++i) {
        long now = trace_ms();
        if (now < start) return -5;
        r->elapsed = (unsigned)(now-start);
        if (atomic_load(&trace_stop)) return 2;
        if (now-start >= TRACE_SECONDS*1000) break;
#ifdef RAMFX_TRACE_V3
        unsigned before=r->hits;
#endif
        int rc = trace_poll(r, d, read_matrix);
        if (rc < 0) {
            ++r->errors;
            if (rc == -3 || r->errors >= 32) return rc;
        }
#ifdef RAMFX_TRACE_V3
        /* Finish the seven-field check before any extra DMA. Times are
         * poll start and subsequent reference read start, not shutter time. */
        int hit=!before && r->hits;
        if (hit) r->shadow_ms=r->elapsed;
        if (r->guard==1 && r->ref_errors<4 && (hit || i%10==0) && !atomic_load(&trace_stop)) {
            long stamp=trace_ms();
            if (stamp<start) return -5;
            if (stamp-start<TRACE_SECONDS*1000) sync_sample(r,d,read_matrix,(unsigned)(stamp-start),hit);
        }
#endif
#ifdef RAMFX_SELECT_V7
        if (hit && r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[1],d,read_matrix);
#endif
        if (nanosleep(&(struct timespec){0,5000000}, NULL)) return -5;
    }
#ifdef RAMFX_SELECT_V7
    if (r->select_guard==1 && !atomic_load(&trace_stop)) selector_read(&r->select[2],d,read_matrix);
#endif
    return 1;
}
static void *trace_worker(void *unused)
{
    (void)unused;
    trace_result.status = run_cp_session(0, NULL, trace_run);
    atomic_store(&trace_active, 0);
    return NULL;
}
int ramfx_trace_busy(void) { return atomic_load(&trace_active); }
/* Called exclusively on the menu thread. Read results only after publication. */
void ramfx_trace_menu(int action, char labels[4][32])
{
#ifdef RAMFX_TRACE_V3
    static int details;
    if (action==0) details=0;
#ifdef RAMFX_SELECT_V7
    if (action==5 && !ramfx_trace_busy()) details=(details+1)%4;
#elif defined(RAMFX_TRACE_V4)
    if (action==5 && !ramfx_trace_busy()) details=(details+1)%3;
#else
    if (action==5 && !ramfx_trace_busy()) details=!details;
#endif
#endif
    if (action == 0 && !atomic_exchange(&trace_active, 1)) {
        pthread_t thread;
        trace_result = (struct trace_result){0};
        atomic_store(&trace_stop, 0);
        if (pthread_create(&thread, NULL, trace_worker, NULL)) {
            trace_result.status = -6;
            atomic_store(&trace_active, 0);
        } else pthread_detach(thread);
    }
    if (action == 1) atomic_store(&trace_stop, 1);
    memset(labels, 0, 4*32);
    if (ramfx_trace_busy()) {
        strcpy(labels[0], atomic_load(&trace_stop) ? "Stopping" : "Running: shoot now");
        snprintf(labels[1],32,"Reopen after %ds",TRACE_SECONDS);
        return;
    }
    struct trace_result r = trace_result;
    const char *state = r.status == 1 ? "Done" : r.status == 2 ? "Stopped" :
        r.status == -1 ? "CP busy/setup failed" : r.status == -3 ? "Guard mismatch" :
        r.status == -5 ? "Clock error" : r.status == -6 ? "Thread failed" :
        r.status == 0 ? "Idle" : "Read limit";
    snprintf(labels[0],32,"%s %ums",state,r.elapsed);
    if (r.polls) snprintf(labels[1],32,"%02X > %02X  Changes %u",r.first,r.last,r.changes);
    else strcpy(labels[1],"No samples");
    static const char *const names[] = {"None","A000","A100","Both"};
    snprintf(labels[2],32,"Shadow %s / Hint %s",names[r.hits],names[r.hints]);
#ifdef RAMFX_TRACE_V3
    snprintf(labels[3],32,"Reads %u Err %u >Sync",r.polls,r.errors);
#ifdef RAMFX_SELECT_V7
    if (details==3) { snprintf(labels[3],32,"Reads %u Err %u >Back",r.polls,r.errors); return; }
#ifdef RAMFX_WATCH_V8
    if (!details) {
        unsigned errors=r.errors+r.mode_errors+r.invalid;
        snprintf(labels[1],32,"Drive A000:%u A100:%u",r.count_a0,r.count_a1);
        if (r.back_seen) snprintf(labels[2],32,"A000>A100 poll %ums",r.back_ms);
        else if (r.status!=1 || r.controller!=1 || errors || !r.mode_reads || r.elapsed<15000)
            strcpy(labels[2],"UNKNOWN");
        else strcpy(labels[2],r.count_a0 ? "No return observed" : "No A000 observed");
        snprintf(labels[3],32,"S:%s Err:%u >Sync",names[r.hits],errors);
        return;
    }
#endif
    if (!details && r.select_guard) {
        if (r.select_guard==1) selector_labels(r.select,labels);
        else strcpy(labels[1],r.select_guard==-3?"Selector guard mismatch":"Selector read failed");
        if (r.select_guard==1 && !r.hits) strcpy(labels[2],"No full Shadow hit");
        snprintf(labels[3],32,"S:%s D:%s >Sync",names[r.hits],names[r.mode_hits]);
    }
#endif
    if (!details) return;
    if (r.guard!=1 || !r.ref_count) {
        strcpy(labels[0],r.guard==-3 ? "Sync guard mismatch" :
               r.guard==-2 ? "Sync guard read failed" : "Sync Ref unavailable");
    } else snprintf(labels[0],32,"Ref %08X > %08X",r.ref_first,r.ref_last);
    if (r.ref_changes) snprintf(labels[1],32,"Chg %u first %ums",r.ref_changes,r.ref_ms);
    else strcpy(labels[1],r.ref_count>1 ? "No observed Ref change" : "Insufficient Ref data");
    if (r.near_valid) snprintf(labels[2],32,"%ums>%ums %08X",r.shadow_ms,r.near_ms,r.near_ref);
    else strcpy(labels[2],r.hits ? "Hit: Ref unavailable" : "No full Shadow hit");
#ifdef RAMFX_TRACE_V4
    snprintf(labels[3],32,"Ref %u Err %u >Drive",r.ref_count,r.ref_errors);
    if (details!=2) return;
    if (r.mode_reads) {
        snprintf(labels[0],32,"ID %08X Index %u",r.mode,r.index);
        snprintf(labels[1],32,"Poll %ums Marker %02X",r.mode_ms,r.marker);
    } else {
        strcpy(labels[0],r.controller==-3 ? "Drive guard mismatch" :
               r.controller==-2 ? "Drive guard read failed" : "No drive sample");
        strcpy(labels[1],"ID unknown");
    }
    snprintf(labels[2],32,"ID+Index %s",names[r.mode_hits]);
#ifdef RAMFX_SELECT_V7
    snprintf(labels[3],32,"Drive %u Err %u >Stats",r.mode_reads,r.mode_errors);
#else
    snprintf(labels[3],32,"Drive %u Err %u >Back",r.mode_reads,r.mode_errors);
#endif
#else
    snprintf(labels[3],32,"Ref %u Err %u >Back",r.ref_count,r.ref_errors);
#endif
#else
    snprintf(labels[3],32,"Reads %u  Errors %u",r.polls,r.errors);
#endif
}


/* END inlined implementation: sensor-trace.c */
#ifdef RAMFX_PARAMS_V5

/* BEGIN inlined implementation: sensor-params.c */
#include "sensor-params.h"
/* Fixed FX30 6.01 parameter records, never a sensor readback. */
static int param_guard(void *ctx, adc14_stable_reader read_line)
{
    int rc = controller_guard(ctx, read_line);
    if (rc != 1) return rc;
    unsigned char buf[128];
    if (read_line(ctx,0x13bd9c0,buf,128)!=1) return -2;
    if (trace_word(buf+52)!=0x13bd9fc || trace_word(buf+60)!=0xd12078 ||
        trace_word(buf+64)!=31 || trace_word(buf+68)!=0xd10d68 ||
        trace_word(buf+76)!=0x20d93a4) return -4;
    if (read_line(ctx,0xd10dc0,buf,64)!=1) return -2;
    return trace_word(buf+12)==0xa000 && trace_word(buf+16)==0xa100 ? 1 : -5;
}
unsigned char param_pair[768];
static int param_read(struct dma *d)
{
    int rc = param_guard(d,read_matrix);
    if (rc!=1) return rc;
    /* lines() reads twice. Both 352-byte records fit in these 12 lines. */
    if (read_matrix(d,0x20db600,param_pair,sizeof param_pair)!=1) return -2;
    rc = param_guard(d,read_matrix);
    if (rc!=1) return rc;
    return trace_word(param_pair+4+0x24)==0xa000 &&
           trace_word(param_pair+4+352+0x24)==0xa100 ? 1 : -6;
}
#ifdef RAMFX_PARAMS_V6
#include "sensor-delta.h"
#endif
void ramfx_param_snapshot(char labels[4][32])
{
    memset(labels,0,128);
#ifdef RAMFX_PARAMS_V6
    delta_count=delta_page=0;
#endif
    int rc=run_cp_session(0,NULL,param_read);
    if (rc!=1) {
        strcpy(labels[0],rc==-2 ? "Read unstable/failed" : rc==-3 ? "Controller mismatch" :
               rc==-4 ? "Layout mismatch" : rc==-5 ? "Index mismatch" :
               rc==-6 ? "Record ID mismatch" : "CP busy/setup failed");
        strcpy(labels[3],"No valid pair");
        return;
    }
    const unsigned char *a=param_pair+4, *b=a+352;
#ifndef RAMFX_PARAMS_V6
    unsigned diff=0;
    for (unsigned i=0;i<352;i++) diff+=a[i]!=b[i];
#endif
    snprintf(labels[0],32,"A000 [25] +12h = %u",(unsigned)a[0x12]);
    snprintf(labels[1],32,"A100 [26] +12h = %u",(unsigned)b[0x12]);
#ifdef RAMFX_PARAMS_V6
    param_compare(labels);
#else
    snprintf(labels[2],32,"+28h %08X / %08X",trace_word(a+40),trace_word(b+40));
    snprintf(labels[3],32,"Diff %u/352  Table only",diff);
#endif
}


/* END inlined implementation: sensor-params.c */
#endif
#endif
static unsigned char sensor_result[7];
static int read_sensor_shadow(struct dma *d)
{
    return sensor_shadow(d, read_matrix, sensor_result);
}
int ramfx_sensor_snapshot(unsigned char out[7])
{
    int rc = run_cp_session(0, NULL, read_sensor_shadow);
    if (rc >= 0) memcpy(out, sensor_result, 7);
    return rc;
}
#endif
static int adc14_read(struct dma *d)
{
    return ramfx_adc14_bridge(d, read_matrix);
}

int ramfx_adc14_probe(void)
{
    return run_cp_session(0, NULL, adc14_read);
}

static int replace_matrix(void *ctx, unsigned address, const u8 *expected,
                          const u8 *desired, unsigned size)
{
    struct dma *d = ctx;
    if (!lines(d, address, size, line) || memcmp(line, expected, size)) return 0;
    if (!memcmp(expected, desired, size)) return 1;
    for (unsigned i = 0; i < size; ++i) d->buf[i] = desired[i];
    barrier();
    int error = transfer(1, d->phys, address, size);
    barrier();
    return !error && lines(d, address, size, line) && !memcmp(line, desired, size);
}

static int adc_control(struct dma *d) { return ramfx_adc14_transaction(d, 1, read_matrix, replace_matrix); }
static int adc_candidate(struct dma *d) { return ramfx_adc14_transaction(d, 2, read_matrix, replace_matrix); }
static int adc_restore_selector(struct dma *d) {
    static const unsigned a[]={0x457314u,0x4aaa9cu};
    static const unsigned char from[]={0x4f,0xf4,0x20,0x45,0x4f,0xf4,0x20,0x46};
    static const unsigned char to[]={0x4f,0xf4,0x21,0x45,0x4f,0xf4,0x21,0x46};
    unsigned char line[4];
    for (unsigned i=0; i<2; ++i) {
        if (!lines(d, a[i], 4, line)) return -2;
        if (!memcmp(line, to+i*4, 4)) continue;
        if (memcmp(line, from+i*4, 4)) return -2;
        for (unsigned j=0; j<4; ++j) d->buf[j] = to[i*4+j];
        barrier();
        if (transfer(1, d->phys, a[i], 4) || !lines(d, a[i], 4, line) || memcmp(line, to+i*4, 4)) return -3;
    }
    return 1;
}
static int adc_restore(struct dma *d) {
    int rc = ramfx_adc14_transaction(d, 3, read_matrix, replace_matrix);
    if (rc < 0) return rc;
    /* Matrix restoration may have written already. Never retry this phase. */
    rc = adc_restore_selector(d);
    return rc == -2 ? -3 : rc;
}
static int adc_force_selector(struct dma *d) {
    static const unsigned a[]={0x457314u,0x4aaa9cu};
    static const unsigned char from[]={0x4f,0xf4,0x21,0x45,0x4f,0xf4,0x21,0x46};
    static const unsigned char to[]={0x4f,0xf4,0x20,0x45,0x4f,0xf4,0x20,0x46};
    unsigned char line[8];
    int wrote = 0;
    for(unsigned i=0;i<2;++i) {
        if(!lines(d,a[i],4,line)) return wrote ? -3 : -2;
        /* Idempotent: Uncompressed and Lossless both request A000. */
        if(!memcmp(line,to+i*4,4)) continue;
        if(memcmp(line,from+i*4,4)) return -3;
        for(unsigned j=0;j<4;++j) { d->buf[j]=to[i*4+j]; }
        barrier();
        wrote = 1;
        if(transfer(1,d->phys,a[i],4)||!lines(d,a[i],4,line)||memcmp(line,to+i*4,4)) return -3;
    }
    return 1;
}
int ramfx_adc14_change(unsigned mode)
{
    if (mode < 1 || mode > 4) return -1;
    if (mode==4) return run_cp_session(0,NULL,adc_force_selector);
    return run_cp_session(0, NULL, mode == 1 ? adc_control : mode == 2 ? adc_candidate : adc_restore);
}

#ifdef RAMFX_LOOK_TONE
const char *ramfx_check_looks(void)
{
    ramfx_cl_reset_failure();
    run_cp(-1, NULL);
    return ramfx_cl_failure();
}
#elif defined(RAMFX_LOOK_CHECK)

/* BEGIN inlined implementation: look-check.c */
#include "look-check.h"
/* FX30 6.01. Probe only, independent of the active matrix pack. */
#include "look-check-data.h"
char look_check_text[32];

static int check_look_tables(void *ctx, int (*read_span)(void *, unsigned, unsigned char *, unsigned))
{
    static const struct {
        unsigned address, size;
        const unsigned char *expected;
    } ranges[] = {
        {0xd29318, sizeof check_modes, check_modes},
        {0x1043a6c, sizeof check_descs, check_descs},
        {0x13285c8, sizeof check_cmap, check_cmap},
        {0x1328618, sizeof check_colors, check_colors},
        {0x10b000, 17280, NULL}
    };
    unsigned char buf[1024];
    char status[] = "-----";
    unsigned first = 0;
    for (unsigned i = 0; i < sizeof ranges / sizeof ranges[0]; ++i) {
        unsigned start = ranges[i].address, end = start + ranges[i].size;
        status[i] = '+';
        for (unsigned addr = start & ~63u; addr < end;) {
            unsigned n = ((end - addr) + 63u) & ~63u;
            if (n > sizeof buf) n = sizeof buf;
            if (n > 4096 - (addr & 4095)) n = 4096 - (addr & 4095);
            if (!read_span(ctx, addr, buf, n)) {
                status[i] = '!';
                if (!first) first = addr;
                break;
            }
            for (unsigned k = 0; k < n && addr+k < end; ++k) {
                if (addr+k < start) continue;
                unsigned char want = ranges[i].expected ? ranges[i].expected[addr+k-start] : 0;
                if (buf[k] != want) {
                    status[i] = 'X';
                    if (!first) first = addr+k;
                    break;
                }
            }
            if (status[i] != '+') break;
            addr += n;
        }
    }
    snprintf(look_check_text, sizeof look_check_text, "MDCUG %s %08X", status, first);
    return 0;
}


/* END inlined implementation: look-check.c */
const char *ramfx_check_looks(void)
{
    return run_cp(-1, NULL) ? "Check Read Failed" : look_check_text;
}
#endif

int select_matrix(struct dma *d, int pack)
{
#ifdef RAMFX_LOOK_TONE
    return ramfx_tone_transaction(d, pack, read_matrix, replace_matrix);
#else
#ifdef RAMFX_LOOK_CHECK
    if (pack == -1) return check_look_tables(d, read_matrix);
#endif
    return ramfx_cl_transaction(d, pack, read_matrix, replace_matrix);
#endif
}

int ramfx_cl_select(int pack)
{
#ifdef RAMFX_DIAGNOSTICS
    ramfx_cl_reset_failure();
    int rc = run_cp(pack, NULL);
    if (!rc) ramfx_cl_mark_success();
    return rc;
#else
    return run_cp(pack, NULL);
#endif
}

#ifndef RAMFX_LOOK_TONE
static int sync_matrix(struct dma *d)
{
    return ramfx_cl_reconcile(d, read_matrix, replace_matrix);
}
#endif

/* Resume/watchdog entry point.  Unlike ramfx_cl_select(), this probes the
 * live CP tables first and adopts stock as the transaction baseline when a
 * warm power cycle erased an active custom pack. */
int ramfx_cl_sync(void)
{
#ifdef RAMFX_LOOK_TONE
    return -2;
#else
    return run_cp_session(0, NULL, sync_matrix);
#endif
}
