/* FX30 6.01 PAL HS50 only. No memory mapping or firmware needed. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../modules/features.h"
#include "../modules/camera/og-menu/og4-hs50.h"
#include "../modules/camera/og-menu/og4-menu-transaction.h"

static struct og50_sample sample;
static unsigned reads, change, fail;
static int read_sample(uintptr_t base, struct og50_sample *out)
{
    assert(base == 1);
    *out = sample;
    if (++reads == change) out->quality = 12;
    return reads != fail;
}
static int probe(void)
{
    reads = 0;
    return og50_route(1,read_sample);
}
static unsigned live, bad, writes, no_restore;
static int check(void *unused, enum og4_stage stage, int on)
{
    (void)unused;
    return !!(live & (1u << stage)) != on;
}
static int set(void *unused, enum og4_stage stage, int on)
{
    (void)unused;
    ++writes;
    if (on) live |= 1u << stage;
    else if (!no_restore) live &= ~(1u << stage);
    return on && bad == (unsigned)stage;
}
static void transactions(void)
{
    const struct og4_backend ops = {check,set,NULL};
    struct og4_tx tx={0};
    live=1; assert(og4_menu_set(&tx,&ops,1)==-1 && !writes);
    live=0;
    for (bad=0;bad<OG4_COUNT;bad++) {
        assert(og4_menu_set(&tx,&ops,1)==-1 && !live && !tx.attempted);
    }
    bad=OG4_ENCODER; no_restore=1;
    assert(og4_menu_set(&tx,&ops,1)==-2 && tx.state==OG4_RECOVERY);
    unsigned before=writes;
    assert(og4_menu_set(&tx,&ops,1)==-2 && writes==before);
    no_restore=0; assert(!og4_menu_set(&tx,&ops,0) && !live);
    bad=OG4_COUNT;
    assert(!og4_menu_set(&tx,&ops,1) && tx.state==OG4_ON);
    before=writes;
    assert(!og4_menu_set(&tx,&ops,1) && writes==before);
    assert(!og4_menu_set(&tx,&ops,0) && !live);
}
int main(void)
{
    unsigned id=ramfx_quality_match(RAMFX_OG_S4K,0,6,1,1);
    assert(id && ramfx_quality_count(id)==5);
    assert(!strcmp(ramfx_quality_label(id,0),"200M 4:2:2 10bit"));
    assert(!strcmp(ramfx_quality_label(id,2),"100M 4:2:2 10bit"));
    assert(!ramfx_quality_match(RAMFX_OG_57K,0,6,1,1));
    sample=(struct og50_sample){.rec={1,6,1},.proxy=1,.proxy_cell=1};
    for (unsigned q=0;q<32;q++) {
        sample.quality=q;
        int allowed=q==8 || q==12 || q==16 || q==21 || q==26;
        assert(probe()==(allowed ? 1 : -1));
    }
    sample.quality=8; change=2; assert(probe()==-1); change=0;
    for (fail=1;fail<=2;fail++) assert(probe()==-1);
    fail=0; sample.proxy=0; assert(probe()==-1);
    sample.proxy_cell=0; assert(probe()==-1);
    sample.proxy=1; sample.proxy_cell=2; assert(probe()==-1);
    sample.proxy_cell=1; sample.rec.region=0; assert(probe()==-1);
    sample.rec.rate=4; assert(probe()==0);
    sample.rec=(struct ramfx_record_state){1,7,1}; assert(probe()==0);
    sample.rec.format=10; assert(probe()==0);
    transactions();
    puts("OG4 HS50 route, quality and transaction: OK");
}
