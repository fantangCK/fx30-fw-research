/* Freestanding FIFO for detached work. No OS, allocator, image copies,
 * physical addresses or Sony calls. The platform binding is not supplied. */
#include "still_shift.h"

enum { SHIFT_OPEN=1, SHIFT_ABORT, SHIFT_COMMIT, SHIFT_SEALED, SHIFT_QUIET, SHIFT_FAULT };
enum { SHIFT_HELD=3 };

static int shift_match(const FxShiftLease *a,const FxRawExposure *b)
{
    return b->id==(uint64_t)a->frame.exposure+1 && b->us==a->us;
}
static int shift_next(const FxShift *q,const FxRawIdentity *f)
{
    /* Refuse gaps, rollback, reused numbers and counter overflow. This is
     * intentionally narrower than the AP controller's generic contract. */
    return f && q->numbered!=UINT32_MAX && f->exposure==q->numbered &&
           f->cont==q->numbered && (!q->numbered || f->sequence==q->sequence);
}
static int shift_hold(FxShift *q,const FxRawExposure *e)
{
    const FxShiftLease *f=&q->offer;
    if(!q->offering || !f->work || f->raw==UINT32_MAX || !shift_match(f,e) ||
       !shift_next(q,&f->frame) || q->held>=q->limit ||
       (q->numbered && f->us<=q->last_us)) return 0;
    unsigned free_slot=q->capacity;
    for(unsigned i=0;i<q->capacity;i++) {
        if(!q->slots[i].state) { free_slot=i;continue; }
        const FxShiftLease *other=&q->slots[i].lease;
        if(other->raw==f->raw || other->work==f->work || other->frame.capture==f->frame.capture) return 0;
    }
    if(free_slot==q->capacity) return 0; /* no credit for a pending release */
    q->slots[free_slot].lease=*f;
    q->slots[free_slot].accepted_us=q->offer_us;
    q->slots[free_slot].pending=q->reading;
    q->slots[free_slot].state=SHIFT_HELD;
    q->sequence=f->frame.sequence;q->last_us=f->us;
    ++q->held;++q->numbered;
    return 1;
}
static void shift_move(FxShift *q,unsigned action)
{
    for(unsigned i=0;i<q->capacity;i++)
        if(q->slots[i].state==SHIFT_HELD) q->slots[i].state=action;
    q->held=0;
}
static int shift_empty(const FxShift *q)
{
    for(unsigned i=0;i<q->capacity;i++) if(q->slots[i].state) return 0;
    return 1;
}
int fx_shift_io(void *user,FxRawOp op,const FxRawBatch *b)
{
    FxShift *q=user;
    if(!q || !b || !b->ticket || !q->capacity || q->capacity>FX_SHIFT_SLOTS) return 0;
    if(op==FX_RAW_BEGIN) {
        if(q->ticket || b->ticket<=q->last_ticket || b->count || !b->plan.frames ||
           b->plan.frames>=q->capacity) return 0;
        q->ticket=b->ticket;q->limit=b->plan.frames;q->phase=SHIFT_OPEN;
        q->numbered=q->returned=q->entries=0;
        return 1;
    }
    if(q->ticket!=b->ticket) return 0;
    if(op==FX_RAW_IDLE) {
        if(q->phase!=SHIFT_QUIET) return 0;
        q->last_ticket=q->ticket;q->ticket=0;q->phase=0;
        return 1;
    }
    if(q->phase!=SHIFT_OPEN) return 0;
    switch(op) {
    case FX_RAW_HOLD: return b->count==1 && shift_hold(q,b->frames);
    case FX_RAW_DROP:
        if(b->count!=1) return 0;
        for(unsigned i=0;i<q->capacity;i++) {
            if(q->slots[i].state==SHIFT_HELD && shift_match(&q->slots[i].lease,b->frames)) {
                q->slots[i].state=FX_SHIFT_RELEASE;--q->held;return 1;
            }
        }
        return 0;
    case FX_RAW_ABORT:
        shift_move(q,FX_SHIFT_RELEASE);q->phase=SHIFT_ABORT;return 1;
    case FX_RAW_SUBMIT:
        if(!b->count || b->count!=q->held) return 0;
        /* Validate the full bijection before publishing even the first job. */
        for(unsigned j=0;j<b->count;j++) {
            if(b->frames[j].us>=b->trigger_us || (j && b->frames[j-1].id+1!=b->frames[j].id)) return 0;
            unsigned i=0;
            for(;i<q->capacity;i++) if(q->slots[i].state==SHIFT_HELD && !q->slots[i].pending &&
                shift_match(&q->slots[i].lease,b->frames+j)) break;
            if(i==q->capacity) return 0;
        }
        q->first=(uint32_t)(b->frames[0].id-1);
        q->selected=b->count;q->post_start=q->numbered;
        shift_move(q,FX_SHIFT_DEVELOP);q->phase=SHIFT_COMMIT;return 1;
    default: return 0;
    }
}
unsigned fx_shift_take(FxShift *q,uint64_t ticket,FxShiftLease *out)
{
    if(!q || !out || !ticket || ticket!=q->ticket || q->flight || q->phase==SHIFT_FAULT) return 0;
    unsigned k=q->capacity;
    for(unsigned i=0;i<q->capacity;i++) {
        unsigned s=q->slots[i].state;
        if(q->slots[i].pending || (s!=FX_SHIFT_RELEASE && s!=FX_SHIFT_DEVELOP)) continue;
        if(k==q->capacity || s<q->slots[k].state || (s==q->slots[k].state &&
           q->slots[i].lease.us<q->slots[k].lease.us)) k=i;
    }
    if(k==q->capacity) return 0;
    q->flight=k+1;*out=q->slots[k].lease;
    return q->slots[k].state;
}
int fx_shift_ack(FxShift *q,uint64_t ticket,const FxShiftLease *f,int success)
{
    if(!q || !ticket || q->ticket!=ticket || !q->flight || !f || q->phase==SHIFT_FAULT) return 0;
    unsigned k=q->flight-1;
    if(!fx_shift_same(&q->slots[k].lease,f)) return 0;
    if(success!=1) { q->phase=SHIFT_FAULT;return 0; }
    if(q->slots[k].state==FX_SHIFT_RELEASE) ++q->returned;
    else ++q->entries;
    q->slots[k].state=0;q->flight=0;
    return 1;
}
int fx_shift_follow(FxShift *q,uint64_t ticket,const FxRawIdentity *f)
{
    if(!q || !ticket || q->ticket!=ticket || q->phase!=SHIFT_COMMIT ||
       !shift_empty(q) || !shift_next(q,f)) return 0;
    ++q->numbered;++q->entries;return 1;
}
int fx_shift_review(const FxShift *q,uint64_t ticket,uint32_t sequence,uint32_t cont,uint32_t *index)
{
    if(!index) return 0;
    *index=UINT32_MAX;
    if(!q || !ticket || q->ticket!=ticket || sequence!=q->sequence ||
       (q->phase!=SHIFT_COMMIT && q->phase!=SHIFT_SEALED) || cont<q->first || cont>=q->numbered) return 0;
    /* A discarded S2-tied tail can leave a hole between these two ranges. */
    uint32_t i=cont-q->first;
    if(cont>=q->post_start) i=q->selected+(cont-q->post_start);
    else if(i>=q->selected) return 0;
    if(i>=q->entries) return 0;
    *index=i;return 1;
}
int fx_shift_seal(FxShift *q,uint64_t ticket,uint32_t sequence,uint32_t total,uint32_t *out)
{
    if(!out) return 0;
    *out=0;
    if(!q || !ticket || ticket!=q->ticket || q->phase!=SHIFT_COMMIT || !shift_empty(q) ||
       sequence!=q->sequence || total!=q->numbered || !q->entries || total-q->returned!=q->entries) return 0;
    *out=q->entries;q->phase=SHIFT_SEALED;return 1;
}
int fx_shift_quiet(FxShift *q,uint64_t ticket)
{
    if(!q || !ticket || q->ticket!=ticket || !shift_empty(q) ||
       (q->phase!=SHIFT_ABORT && q->phase!=SHIFT_SEALED)) return 0;
    q->phase=SHIFT_QUIET;return 1;
}
