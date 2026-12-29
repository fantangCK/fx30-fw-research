/* Exercise the actual guard against synthetic appFw descriptors. Never open devices. */
#define _GNU_SOURCE
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <string.h>
static uintptr_t base;
static unsigned writes, fail_at;
static int mock_open(const char *path,int flags) {
    assert(!strcmp(path,"/proc/self/mem") && flags==O_RDWR);
    return 123;
}
static ssize_t mock_pwrite(int fd,const void *src,size_t size,off_t off) {
    assert(fd==123 && size==sizeof(uintptr_t));
    assert((uintptr_t)off>=base && (uintptr_t)off+size<=base+0x4400000);
    if (++writes==fail_at) return -1;
    memcpy((void *)(uintptr_t)off,src,size);
    return size;
}
static int mock_close(int fd) {assert(fd==123); return 0;}
#define open mock_open
#define pwrite mock_pwrite
#define close mock_close
#include "../modules/camera/og-menu/og4-native-guard.c"
static int ordered=1;
int ramfx_og50_ordered(void){return ordered;}
int ramfx_og50_live(void){return ordered;}
int ramfx_og50_change(uintptr_t b,unsigned q){(void)b;(void)q;abort();}
int ramfx_og57_selected(void){return 0;}
int ramfx_og_region(void){return 1;}
uintptr_t ramfx_record_100p_show_slot(uintptr_t b,unsigned f){return b+f*8;}
static void seed(uintptr_t a,unsigned off,uintptr_t v){memcpy((void *)(a+off),&v,8);}
static void row(uintptr_t a,unsigned q,unsigned pid,unsigned inhibit){
    *(unsigned char *)(a+0x22)=1;
    seed(a,0x40,q | ((uintptr_t)pid<<32)); seed(a,0x78,base+inhibit);
}
int main(void){
    base=(uintptr_t)calloc(1,0x4400000);assert(base);
    for(unsigned i=0;i<sizeof hooks/sizeof *hooks;i++){
        struct parent_def *h=hooks+i; uintptr_t a=base+h->parent;
        seed(a,0x64,h->pid);seed(a,0x78,base+h->get);seed(a,0x80,base+h->set);seed(a,0xa8,base+h->block);
    }
    for(unsigned i=0;i<sizeof row_hooks/sizeof *row_hooks;i++){
        struct row_def *h=row_hooks+i;
        row(base+h->rows+0x98*h->slot,h->value,h->pid,h->inhibit);
    }
    for(unsigned t=0;t<2;t++){
        const struct rate_table_def *d=rate_tables+t;
        *(unsigned *)(base+d->parent+0x54)=d->count; seed(base+d->parent,0x58,base+d->rows);
        for(unsigned i=0;i<d->count;i++)row(base+d->rows+i*0x98,d->pre[i].value,d->pid,d->pre[i].inhibit);
    }
    uintptr_t proxy=base+0x43e6078+0x80, q=base+0x43f7468+0x78, q24=base+0x43edb40+0x78;
    seed(proxy,0,42);assert(ramfx_og4_guard_apply(base) && !writes && !armed);
    seed(proxy,0,base+0x1e3505c);
    fail_at=10; assert(ramfx_og4_guard_apply(base) && !armed && readptr(proxy)==base+0x1e3505c);
    fail_at=0; assert(!ramfx_og4_guard_apply(base) && armed);
    assert(readptr(proxy)==(uintptr_t)hook_proxy_set && ramfx_og50_guard_intact(base));
    assert(readptr(q)==base+0x1e2e9f0 && readptr(q+2*0x98)==base+0x1e2e980);
    assert(readptr(q24)==(uintptr_t)inhibit_always);
    assert(hs50_quality_allowed(8) && hs50_quality_allowed(16) && !hs50_quality_allowed(9));
    assert(!rate_row_state[0][1].active && rate_row_state[0][2].active);
    seed(q24,0,42);seed(proxy,0,43);assert(!ramfx_og50_guard_intact(base));
    assert(ramfx_og4_guard_restore() && armed && readptr(q24)==42 && readptr(proxy)==43);
    seed(q24,0,base+0x1e2e868);seed(proxy,0,base+0x1e3505c);
    assert(!ramfx_og4_guard_restore() && !armed);
    ordered=0; assert(!ramfx_og4_guard_apply(base));
    assert(readptr(proxy)==base+0x1e3505c && readptr(q)==(uintptr_t)inhibit_always);
    assert(!hs50_quality_allowed(8) && !hs50_quality_allowed(16));
    assert(!ramfx_og4_guard_restore() && readptr(q)==base+0x1e2e9f0);
    free((void *)base);puts("OG4 HS50 native guard: OK");
}
