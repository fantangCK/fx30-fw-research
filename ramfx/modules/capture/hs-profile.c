/* FX30 6.01 experimental HS 23.98p AP settings. No CP, sensor or encoder writes. */
#include "../features.h"
#include <stddef.h>

#ifndef RAMFX_EXPERIMENTAL_HS_AP
int ramfx_hs_active(void) { return 0; }
const char *ramfx_hs_select(uintptr_t base, int enable)
{
    (void)base; (void)enable;
    return "HS experiment not built";
}
#else
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

enum field { FORMAT, RATE, QUALITY, FIELD_COUNT };
enum { HS = 6, FPS_2398 = 4 };
enum outcome { GOOD, BAD_FORMAT, BAD_RATE, BAD_QUALITY, NOT_READY };
struct saved { unsigned value[FIELD_COUNT]; int valid; };
struct io {
    void *ctx;
    unsigned (*get)(void *, enum field);
    void (*set)(void *, enum field, unsigned);
    int (*allowed)(void *, enum field, unsigned);
    int (*ready)(void *);
};

static int rec_valid(unsigned v)
{
    return v==16 || v==17 || v==23 || v==24 || v==27;
}

static int set_checked(const struct io *io, enum field f, unsigned val)
{
    if (io->get(io->ctx,f)==val) return 1;
    if (!io->ready(io->ctx) || !io->allowed(io->ctx,f,val)) return 0;
    io->set(io->ctx,f,val);
    return io->get(io->ctx,f)==val;
}

static int restore(const struct io *io, struct saved *s)
{
    if (!s->valid) return 1;
    /* Turning the AP preset off must never overwrite a newer native
       format or frame-rate choice, even if changed outside RAMFX. */
    if (io->get(io->ctx,FORMAT)==HS && io->get(io->ctx,RATE)==FPS_2398) {
        if (!set_checked(io,QUALITY,s->value[QUALITY])) return 0;
    }
    s->valid=0;
    return 1;
}

static enum outcome enter(const struct io *io, struct saved *s)
{
    if (!io->ready(io->ctx) || s->valid) return NOT_READY;
    if (io->get(io->ctx,FORMAT)!=HS) return BAD_FORMAT;
    if (io->get(io->ctx,RATE)!=FPS_2398) return BAD_RATE;
    const unsigned quality=io->get(io->ctx,QUALITY);
    if (!rec_valid(quality)) return BAD_QUALITY;
    s->value[QUALITY]=quality;
    s->valid=1;
    return GOOD;
}

struct desc {
    unsigned parent,pid,get,set,blocked;
};
static const struct desc descs[FIELD_COUNT]={
    {0x43afa88,0x399,0x1de69f4,0x1e34a58,0x1e2f748},
    {0x43dd5a8,0x39c,0x1de727c,0x1e498ec,0x1e2f4a8},
    {0x43ece98,0x3a5,0x1de76b4,0x1e4a654,0x1e2e718}
};
struct native_row { unsigned address, value, blocked; };
static const struct native_row format_rows[]={{0x4366748,6,0x1e2f8d0},{0x43667e0,7,0x1e2f898}};
static const struct native_row rate_rows[]={{0x43df420,0,0x1e2f5f8},{0x43df550,4,0x1e2f588},{0x43df5e8,5,0x1e2f550}};
static const struct native_row quality_rows[]={
    {0x43edb40,16,0x1e2e868},{0x43edbd8,17,0x1e2e830},{0x43edc70,23,0x1e2e7f8},
    {0x43edd08,24,0x1e2e7c0},{0x43edda0,27,0x1e2e788}
};
typedef unsigned (*get_fn)(void);
typedef void (*set_fn)(unsigned);
typedef const unsigned *(*cell_fn)(void);

static unsigned word(uintptr_t a) { unsigned v; memcpy(&v,(const void *)a,sizeof(v)); return v; }
static uintptr_t ptr(uintptr_t a) { uintptr_t v; memcpy(&v,(const void *)a,sizeof(v)); return v; }

static int anchored(uintptr_t base)
{
    if (!base) return 0;
    for(unsigned i=0;i<FIELD_COUNT;i++){
        const struct desc *d=descs+i;
        uintptr_t p=base+d->parent;
        if(word(p+0x64)!=d->pid || ptr(p+0x78)!=base+d->get ||
           ptr(p+0x80)!=base+d->set || ptr(p+0xa8)!=base+d->blocked) return 0;
    }
    return 1;
}

static unsigned native_get(void *ctx, enum field f)
{
    return ((get_fn)((uintptr_t)ctx+descs[f].get))();
}
static void native_set(void *ctx, enum field f, unsigned val)
{
    if (f==QUALITY) ((set_fn)((uintptr_t)ctx+descs[QUALITY].set))(val);
}
static int native_ready(void *ctx)
{
    uintptr_t b=(uintptr_t)ctx;
    if (!anchored(b)) return 0;
    const unsigned *mode=((cell_fn)(b+0x293c9e4))();
    const unsigned *expo=((cell_fn)(b+0x294e2c0))();
    const unsigned *region=((cell_fn)(b+0x293dc78))();
    return mode && expo && region && *mode==1 && *expo!=2 && *region==0 &&
           ((get_fn)(b+0x1de976c))()==1;
}

static int native_allowed(void *ctx, enum field field, unsigned value)
{
    uintptr_t b=(uintptr_t)ctx;
    const struct native_row *rows;
    unsigned n;
#define USE(table) rows=table; n=sizeof(table)/sizeof(*table)
    switch(field) {
    case FORMAT: USE(format_rows); break;
    case RATE: USE(rate_rows); break;
    case QUALITY: USE(quality_rows); break;
    default: return 0;
    }
#undef USE
    if (((get_fn)(b+descs[field].blocked))()) return 0;
    for (unsigned i=0;i<n;i++) {
        uintptr_t r=b+rows[i].address;
        if (rows[i].value==value)
            return word(r+0x40)==value && word(r+0x44)==descs[field].pid &&
                   ptr(r+0x78)==b+rows[i].blocked &&
                   *(const unsigned char *)(r+0x22)!=0 &&
                   !((get_fn)(b+rows[i].blocked))();
    }
    return 0;
}

static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static _Atomic int state;
static uintptr_t bound_base;
static struct saved previous;
int ramfx_hs_active(void) { return state; }

const char *ramfx_hs_select(uintptr_t base, int enable)
{
    const struct io io={(void *)base,native_get,native_set,native_allowed,native_ready};
    const char *reason=NULL;
    pthread_mutex_lock(&lock);
    if (state && base!=bound_base) {
        reason="App changed; check native state";
    } else if (!enable && state) {
        if (restore(&io,&previous)) {
            state=0;
            bound_base=0;
            fprintf(stderr,"FX30_RAMFX_HS_AP disabled; native format/rate untouched\n");
        } else {
            state=-1;
            reason="Restore pending; check mode";
        }
    } else if (enable && !state) {
        switch (enter(&io,&previous)) {
        case GOOD:
            bound_base=base;
            state=1;
            fprintf(stderr,"FX30_RAMFX_HS_AP fmt=%u fps=%u quality=%u (AP only)\n",
                    native_get((void *)base,FORMAT),native_get((void *)base,RATE),
                    native_get((void *)base,QUALITY));
            break;
        case NOT_READY: reason="Use NTSC Movie, Proxy Off"; break;
        case BAD_FORMAT: reason="Set XAVC HS 4K first"; break;
        case BAD_RATE: reason="Set native 23.98p first"; break;
        case BAD_QUALITY: reason="Select native HS Quality"; break;
        }
    } else if (enable && (state<0 || !native_ready((void *)base) ||
                          native_get((void *)base,FORMAT)!=HS ||
                          native_get((void *)base,RATE)!=FPS_2398 ||
                          !rec_valid(native_get((void *)base,QUALITY)))) {
        reason="Return to OG Stock first";
    }
    pthread_mutex_unlock(&lock);
    return reason;
}
#endif

