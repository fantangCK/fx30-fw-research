/* Build with -DRAMFX_ADC14_LAB and adc14.c. Feed the stock 64-byte line on stdin. */
#include "../modules/features/adc14.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>
static unsigned char cp[64], stock[64];
static int writes, fault;
static int read_cp(void *ctx, unsigned addr, unsigned char *out, unsigned n)
{
    assert(ctx == cp && addr == 0x220dc0 && n == 64);
    memcpy(out, cp, n);
    return fault != 1;
}
static int replace(void *ctx, unsigned addr, const unsigned char *old,
                   const unsigned char *next, unsigned n)
{
    assert(ctx == cp && addr == 0x220dc0 && n == 64 && !memcmp(cp, old, n));
    unsigned changed = 0;
    for (unsigned i=0; i<n; ++i) if (old[i]!=next[i]) {
        assert(i==5 || i==9);
        ++changed;
    }
    assert(changed==1);
    ++writes;
    if (fault!=2) memcpy(cp, next, n);
    return fault!=3;
}
int ramfx_adc14_change(unsigned mode) { return ramfx_adc14_transaction(cp,mode,read_cp,replace); }
int ramfx_adc14_probe(void) { return ramfx_adc14_bridge(cp,read_cp); }
int main(void)
{
    assert(fread(stock,1,64,stdin)==64);
    memcpy(cp,stock,64);
    assert(ramfx_adc14_probe()==1);
    assert(ramfx_adc14_change(0)==-1 && ramfx_adc14_change(4)==-1);
    assert(ramfx_adc14_change(3)==1 && !writes);
    for (unsigned i=1; i<=2; ++i) {
        assert(!ramfx_adc14_select(i));
        assert(ramfx_adc14_probe()==(i==1 ? 3 : 0));
        assert(!ramfx_adc14_select(i));
        assert(ramfx_adc14_change(3-i)==-6);
        assert(ramfx_adc14_change(3)==1 && !memcmp(cp,stock,64));
    }
    assert(writes==4);
    for (unsigned i=0; i<64; ++i) {
        cp[i]^=128;
        assert(ramfx_adc14_change(1)<0 && ramfx_adc14_change(3)<0);
        cp[i]^=128;
    }
    cp[5]=0xa1; cp[9]=0xa0;
    assert(ramfx_adc14_change(3)==-5);
    memcpy(cp,stock,64);
    fault=1; assert(ramfx_adc14_change(1)==-2 && writes==4);
    fault=2; assert(ramfx_adc14_change(1)==-7 && writes==5);
    fault=3; assert(ramfx_adc14_change(2)==-7 && writes==6);
    fault=0; assert(ramfx_adc14_probe()==0 && ramfx_adc14_change(3)==1);
    assert(!memcmp(cp,stock,64));
    puts("ADC lab transitions, guards, failure and recovery passed");
}
