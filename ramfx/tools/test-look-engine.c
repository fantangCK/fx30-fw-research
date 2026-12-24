/* CPU fixture for the same aligned transport used by the experimental package. */
#define RAMFX_DIAGNOSTICS
#define RAMFX_LOOK_TONE
#include "../modules/creative-look/cl.h"
#include <assert.h>

static unsigned char cp[0x1330000], baseline[sizeof cp];
static unsigned writes, fail, after_write, corrupt;
static int sample(void *ctx, unsigned addr, unsigned char *out, unsigned size)
{
    (void)ctx;
    assert(!(addr%64) && !(size%64) && size <= 1024 && addr+size <= sizeof cp);
    memcpy(out, cp+addr, size);
    return 1;
}
static int update(void *ctx,unsigned a,const unsigned char *from,const unsigned char *to,unsigned n)
{
    (void)ctx;
    assert(!memcmp(cp+a,from,n));
    if (++writes == fail && !after_write) return 0;
    memcpy(cp+a,to,n);
    if (corrupt && writes == fail) cp[a] ^= 1;
    return writes != fail;
}
static int apply(int p)
{
    writes=0;
    return ramfx_tone_transaction(NULL,p,sample,update);
}
static void setup(int state)
{
    atomic_store(&current,0);
    for (unsigned i=0; i<TONE_COUNT; ++i) {
        const struct tone_span *s=tone_spans+i;
        memcpy(cp+s->addr,tone_value(s,state),s->size);
    }
}
int main(void)
{
    memset(cp,0xa5,sizeof cp);
    setup(0);
    memcpy(baseline,cp,sizeof cp);
    unsigned faults=0;
    unsigned transitions=0;
    for (int old=0;old<TONE_STATES;++old) for (int p=0;p<TONE_STATES;++p) {
        if (p>3 && p!=7) continue;
        ++transitions;
        setup(old);
        assert(!apply(-1) && !writes);
        assert(!apply(p) && ramfx_cl_current()==p);
        unsigned count=writes;
        if (p==7) {
            assert(!apply(-1) && !strcmp(tone_message,"RB Swap"));
            assert(!memcmp(cp+0x10b000,baseline+0x10b000,17280));
            assert(!memcmp(cp+0x13285c8,baseline+0x13285c8,2640));
            assert(cp[INDEX+30]==22 && cp[INDEX+36]==23);
            for (int slot=22;slot<=28;++slot)
                for (int j=0;j<48;++j) {
                    const short expected[]={0,-1024,0,0,-1024,0};
                    assert(!memcmp(cp+GRID+slot*STRIDE+j*12,expected,12));
                }
        }
        assert(!apply(p) && !writes);
        assert(!apply(0) && !memcmp(cp,baseline,sizeof cp));
        for (unsigned i=1;i<=count;++i) for (int j=0;j<=1;++j) {
            setup(old);
            fail=i; after_write=j;
            assert(apply(p)==-1);
            struct tone_io io={NULL,sample,update};
            assert(tone_detect(&io)==old);
            fail=0;
            ++faults;
        }
    }
    setup(0);
    cp[0x1328d18]^=1;
    assert(apply(2)==-1 && !writes);
    setup(0);
    corrupt=after_write=fail=1;
    assert(apply(2)==-2 && ramfx_cl_current()==-1);
    assert(apply(0)==-2 && !writes);
    printf("PASS %u transitions, %u failures, occupied slot and restart latch\n", transitions, faults);
}
