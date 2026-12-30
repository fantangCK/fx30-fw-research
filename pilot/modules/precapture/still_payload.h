#pragma once
#include "still_shift.h"
#include <string.h>

/* Serialized, zero-initialized sidecar for a single ticket. The caller supplies
 * stable completed bytes outside the arena and an independently owned lease.
 * Copying a payload does NOT acquire native work or release its auxiliaries. */
typedef struct {
    FxShift *queue;
    uint64_t ticket;
    unsigned char *arena;
    size_t stride;
    struct { FxShiftLease lease; size_t size; } slots[FX_SHIFT_SLOTS];
} FxPayloadStore;
typedef struct {
    FxShiftLease lease;
    uint64_t ticket;
    const unsigned char *data;
    size_t size;
    unsigned slot;
} FxPayloadView;

static inline int fx_payload_bind(FxPayloadStore *s,FxShift *q,uint64_t ticket,
                                  void *arena,size_t bytes,size_t stride)
{
    if(!s || s->queue || !q || !ticket || q->ticket!=ticket || q->numbered ||
       !arena || !stride || !q->capacity || q->capacity>FX_SHIFT_SLOTS ||
       q->capacity>bytes/stride) return 0;
    s->queue=q;s->ticket=ticket;s->arena=arena;s->stride=stride;
    return 1;
}
static inline int fx_payload_copy(FxPayloadStore *s,const FxShiftLease *lease,
                                  uint64_t delivered,const void *src,size_t size)
{
    if(!s || !s->queue || s->ticket!=s->queue->ticket || !lease || !src ||
       !size || size>s->stride) return 0;
    for(unsigned i=0;i<s->queue->capacity;i++) if(!s->slots[i].size) {
        s->slots[i].lease=*lease;
        memcpy(s->arena+i*s->stride,src,size);
        if(!fx_shift_offer(s->queue,s->ticket,&s->slots[i].lease,delivered,0)) return 0;
        s->slots[i].size=size;
        return 1;
    }
    return 0;
}
/* A RELEASE still requires real provider acknowledgement. A DEVELOP view
 * expires at successful ack; the consumer must be done with the bytes. */
static inline unsigned fx_payload_take(FxPayloadStore *s,FxPayloadView *v)
{
    if(!s || !s->queue || !v) return 0;
    FxShiftLease f;
    unsigned op=fx_shift_take(s->queue,s->ticket,&f);
    if(!op) return 0;
    for(unsigned i=0;i<s->queue->capacity;i++) {
        if(!s->slots[i].size || !fx_shift_same(&s->slots[i].lease,&f)) continue;
        *v=(FxPayloadView){.lease=f,.ticket=s->ticket,.slot=i};
        if(op==FX_SHIFT_DEVELOP) {v->data=s->arena+i*s->stride;v->size=s->slots[i].size;}
        return op;
    }
    fx_shift_ack(s->queue,s->ticket,&f,0); /* mixed providers: quarantine */
    return 0;
}
static inline int fx_payload_done(FxPayloadStore *s,const FxPayloadView *v,int confirmed)
{
    if(!s || !s->queue || !v || v->ticket!=s->ticket || v->slot>=s->queue->capacity ||
       !s->slots[v->slot].size || !fx_shift_same(&s->slots[v->slot].lease,&v->lease) ||
       !fx_shift_ack(s->queue,s->ticket,&v->lease,confirmed)) return 0;
    s->slots[v->slot].size=0;
    return 1;
}
