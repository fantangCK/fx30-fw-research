#include "../opengate/pilot_opengate.c"
#include <assert.h>

/* Sparse CP fixture: exact production 4K table sizes, never device memory. */
#define N REC_LEN(OG_CP_TABLES)
static unsigned char image[N][4096];
static unsigned writes, fail_at, drift;
static size_t index_of(uint64_t addr, size_t len) {
    for (size_t i=0;i<N;i++)
        if (addr==OG_CP_TABLES[i].addr && len==OG_CP_TABLES[i].len) return i;
    abort();
}
static PilotStatus get(uint64_t addr,void *out,size_t len) {
    memcpy(out,image[index_of(addr,len)],len);
    return PILOT_STATUS_OK;
}
static PilotStatus put(uint64_t addr,const void *in,size_t len) {
    memcpy(image[index_of(addr,len)],in,len);
    if (++writes==1 && drift) image[1][0]^=0x55;
    return writes==fail_at ? PILOT_STATUS_IO : PILOT_STATUS_OK;
}
static void check(int applied) {
    for (size_t i=0;i<N;i++) {
        const struct vm_patch *p=&OG_CP_TABLES[i];
        assert(!memcmp(image[i],applied?p->patch:p->stock,p->len));
    }
}
int main(void) {
    static const PilotApi api={0};
    static const PilotCpMemApi mem={.struct_size=sizeof mem,.read=get,.write=put};
    cp=&mem; g_api=&api;
    for (size_t i=0;i<N;i++) memcpy(image[i],OG_CP_TABLES[i].stock,OG_CP_TABLES[i].len);
    int already=0;
    assert(cp_patch_set(OG_CP_TABLES,N,1,&already)==1); check(1);
    assert(cp_patch_set(OG_CP_TABLES,N,1,&already)==0 && already && writes==N);
    assert(cp_patch_set(OG_CP_TABLES,N,0,&already)==1); check(0);
    for (fail_at=1;fail_at<=N;fail_at++) {
        writes=0;
        assert(cp_patch_set(OG_CP_TABLES,N,1,&already)==-13); check(0);
    }
    fail_at=0; writes=0; drift=1;
    assert(cp_patch_set(OG_CP_TABLES,N,1,&already)<0);
    assert(writes==2); /* only first table applied and restored */
    image[1][0]^=0x55; check(0);
    puts("OK: OG CP tables apply, restore, idempotence, landed errors and concurrent drift");
}
