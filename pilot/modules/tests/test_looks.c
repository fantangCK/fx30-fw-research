#include "../looks/pilot_looks.c"
#include <assert.h>
/* Simulate the UI registry without depending on the dynamic loader. */
static const char *rows[8];
static unsigned seen;
static PilotStatus capture_row(uint32_t rid, const char *text) {
    for (unsigned i=0;i<8;i++) if (pilot_cl_labels[i].rid==rid) {
        seen |= 1u<<i; rows[i]=text; return PILOT_STATUS_OK;
    }
    return PILOT_STATUS_INVALID_ARGUMENT;
}
static void test_labels(void) {
    assert(!publish_cl_rows(2,capture_row) && seen==255);
    assert(!strcmp(rows[0],"Provia") && !strcmp(rows[1],"Astia"));
    assert(!publish_cl_rows(3,capture_row));
    assert(!strcmp(rows[0],"Leica Classic") && !strcmp(rows[1],"Leica Contemporary"));
    assert(!publish_cl_rows(1,capture_row));
    assert(!rows[0] && !rows[1] && !strcmp(rows[5],"FL2") && !strcmp(rows[6],"FL3"));
    assert(!publish_cl_rows(0,capture_row));
    for (unsigned i=0;i<8;i++) assert(!rows[i]);
}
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
    test_labels();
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
