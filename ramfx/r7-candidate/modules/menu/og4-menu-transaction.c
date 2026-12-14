/* Call under the native OG state lock. Backends must not return success
 * until their actual live read-back agrees with want_on. */
#include "og4-menu-transaction.h"

static int restore(struct og4_tx *tx, const struct og4_backend *ops)
{
    for (unsigned i=OG4_COUNT; i>0; --i) {
        enum og4_stage s=(enum og4_stage)(i-1);
        unsigned bit=1u<<s;
        if (!(tx->attempted & bit)) continue;
        /* A failed setter may already have restored all bytes. */
        if (ops->check(ops->ctx,s,0)) {
            (void)ops->set(ops->ctx,s,0);
            if (ops->check(ops->ctx,s,0)) continue;
        }
        tx->attempted &= ~bit;
    }
    tx->state=tx->attempted ? OG4_RECOVERY : OG4_STOCK;
    return tx->attempted ? -2 : 0;
}

int og4_menu_set(struct og4_tx *tx, const struct og4_backend *ops, int enable)
{
    if (!tx || !ops || !ops->check || !ops->set) return -1;
    if (!enable) return restore(tx,ops);
    if (tx->state==OG4_RECOVERY) return -2;
    if (tx->state==OG4_ON) {
        for (unsigned i=0; i<OG4_COUNT; i++)
            if (ops->check(ops->ctx,(enum og4_stage)i,1))
                return restore(tx,ops) ? -2 : -1;
        return 0;
    }
    /* Refuse a mixed or foreign baseline before touching any stage. */
    for (unsigned i=0; i<OG4_COUNT; i++)
        if (ops->check(ops->ctx,(enum og4_stage)i,0)) return -1;

    for (unsigned i=0; i<OG4_COUNT; i++) {
        enum og4_stage s=(enum og4_stage)i;
        tx->attempted |= 1u<<s;
        if (ops->set(ops->ctx,s,1) || ops->check(ops->ctx,s,1))
            return restore(tx,ops) ? -2 : -1;
    }
    for (unsigned i=0;i<OG4_COUNT;i++)
        if (ops->check(ops->ctx,(enum og4_stage)i,1))
            return restore(tx,ops) ? -2 : -1;
    tx->state=OG4_ON;
    return 0;
}
