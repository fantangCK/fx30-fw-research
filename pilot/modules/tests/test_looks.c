#include "../looks/pilot_looks.c"
#include <assert.h>
static unsigned char image[AUX+7*STRIDE-INDEX];
static int writes,fail;
static PilotStatus rd(uint64_t addr,void *out,size_t n) {
    assert(addr>=INDEX && addr-INDEX+n<=sizeof image);
    memcpy(out,image+ (addr-INDEX),n); return PILOT_STATUS_OK;
}
static PilotStatus wr(uint64_t addr,const void *data,size_t n) {
    assert(addr>=INDEX && addr-INDEX+n<=sizeof image);
    memcpy(image+(addr-INDEX),data,n);
    return ++writes==fail ? PILOT_STATUS_SYSTEM : PILOT_STATUS_OK;
}
static void reset_cp(void) {
    memset(image,0,sizeof image); indices(image+30,0);
    for (unsigned i=0;i<5;i++) memcpy(image+(GRID-INDEX)+2*i*STRIDE,stock_matrices+i*MATRIX,MATRIX);
}
int main(void) {
    const PilotCpMemApi mock={.read=rd,.write=wr}; cp=&mock;
    reset_cp(); assert(live_pack()==0);
    for (int i=1;i<=3;i++) assert(!cl_select(i) && live_pack()==i);
    /* Fuji and Leica use identical indices, but different matrices. */
    atomic_store(&current,CL_FUJIFILM);
    int saved=writes;
    assert(!atomic_flag_test_and_set(&cl_busy));
    assert(cl_select(CL_ORIGINAL)==-3 && writes==saved);
    atomic_flag_clear(&cl_busy);
    assert(!cl_select(CL_LEICA) && writes==saved && pilot_cl_current()==CL_LEICA);
    reset_cp(); assert(!cl_select(2) && live_pack()==2);
    atomic_store(&current,0); assert(!cl_select(0) && live_pack()==0);
    fail=writes+2; assert(cl_select(3)<0 && live_pack()==0);
    image[AUX-INDEX+40]=1; int prior=writes;
    assert(live_pack()<0 && cl_select(1)<0 && writes==prior);
    puts("OK: creative looks, CP reset, stale cache, rollback, foreign matrix refusal");
}
