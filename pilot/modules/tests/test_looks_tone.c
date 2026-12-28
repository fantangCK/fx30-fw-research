/* Exercise the Pilot transport, not just the table generator. */
#define PILOT_LOOK_TONE 1
#define PILOT_TONE_HEADER "look-engine-data.h"
#include "../looks/pilot_looks.c"
#include <assert.h>
#include "../looks/cl-data.h"
static unsigned char image[0x1330000], baseline[sizeof image];
static unsigned writes, fail, landed, corrupt, bad_read;
static PilotStatus rd(uint64_t addr, void *out, size_t n)
{
    assert(!(addr%64) && !(n%64) && n<=1024 && addr+n<=sizeof image);
    if (bad_read) return PILOT_STATUS_SYSTEM;
    memcpy(out,image+addr,n);
    return PILOT_STATUS_OK;
}
static PilotStatus wr(uint64_t addr, const void *data, size_t n)
{
    assert(!(addr%64) && !(n%64) && n<=1024 && addr+n<=sizeof image);
    int fault = ++writes == fail;
    if (!fault || landed) memcpy(image+addr,data,n);
    if (fault && corrupt) image[addr]^=1;
    return fault ? PILOT_STATUS_SYSTEM : PILOT_STATUS_OK;
}
static void setup(int state)
{
    atomic_store(&current,0);
    writes=0;
    for (unsigned i=0;i<TONE_COUNT;++i) {
        const struct tone_span *s=tone_spans+i;
        assert(s->addr+s->size<=sizeof image && tone_window(s)<=1024);
        memcpy(image+s->addr,tone_value(s,state),s->size);
    }
}
int main(void)
{
    const PilotCpMemApi mock={.read=rd,.write=wr}; cp=&mock;
    memset(image,0xa5,sizeof image); setup(0); memcpy(baseline,image,sizeof image);
    /* Check against Pilot's independent matrix-only payloads, not just
       the seven states reconstructed from the experimental table. */
    assert(!memcmp(image+INDEX+30,stock_indices,sizeof stock_indices));
    for (int i=0;i<5;i++)
        assert(!memcmp(image+GRID+2*i*STRIDE,stock_matrices+i*MATRIX,MATRIX));
    const unsigned char *data[]={fl2fl3,fuji,leica};
    for (int i=0;i<3;i++) {
        setup(4+i);
        for (int j=0;j<(i?7:4);j++)
            assert(!memcmp(image+GRID+(22+j)*STRIDE,data[i]+j*MATRIX,MATRIX));
        assert(!memcmp(image+0x10b000,baseline+0x10b000,17280));
        assert(!cl_select(i+1));
        assert(memcmp(image+0x10b000,baseline+0x10b000,17280));
        assert(!memcmp(image+0x1328d18,baseline+0x1328d18,128));
        assert(live_pack()==i+1);
    }
    unsigned faults=0;
    for (int old=0;old<7;++old) for (int pack=0;pack<=3;++pack) {
        setup(old); assert(live_pack()==old && !writes);
        assert(!cl_select(pack) && live_pack()==pack && pilot_cl_current_v1()==pack);
        unsigned count=writes;
        assert(!cl_select(pack) && writes==count);
        assert(!cl_select(0) && !memcmp(image,baseline,sizeof image));
        for (unsigned i=1;i<=count;++i) for (landed=0;landed<2;++landed) {
            setup(old); fail=i; assert(cl_select(pack)==-1); fail=0;
            assert(live_pack()==old && pilot_cl_current()==(old>3?old-3:old));
            ++faults;
        }
    }
    /* Recreate the three Leica spans seen on the camera, independently
       of the detector. Ordinary selection must never repair this state. */
    for (unsigned fault=0;fault<=3;fault++) for (landed=0;landed<2;landed++) {
        setup(3);
        for (unsigned i=0;i<TONE_COUNT;i++) {
            const struct tone_span *s=tone_spans+i;
            if (s->addr!=0x13285c8 && s->addr!=0x1328b98 && s->addr!=0x1328d98)
                memcpy(image+s->addr,baseline+s->addr,s->size);
        }
        assert(live_pack()==7 && !writes);
        for(int p=0;p<4;p++) assert(cl_select(p)<0 && !writes);
        image[0x1328d98]^=1; on_restore(&options[2],NULL); assert(!writes);
        image[0x1328d98]^=1;
        fail=fault; on_restore(&options[2],NULL); fail=0;
        if (fault) assert(live_pack()==7 && pilot_cl_current()==0);
        else assert(writes==3 && !memcmp(image,baseline,sizeof image));
    }
    setup(0); bad_read=1; assert(cl_select(2)<0 && !writes); bad_read=0;
    image[0x1328d18]^=1; assert(cl_select(2)<0 && !writes);
    setup(0); assert(!atomic_flag_test_and_set(&cl_busy));
    assert(cl_select(2)==-3 && !writes); atomic_flag_clear(&cl_busy);
    fail=landed=corrupt=1; assert(cl_select(2)==-2 && pilot_cl_current()==-1);
    unsigned saved=writes; assert(cl_select(0)==-2 && writes==saved);
    printf("PASS: 28 transitions, %u write faults, full restore, refusal and lockout\n",faults);
}
