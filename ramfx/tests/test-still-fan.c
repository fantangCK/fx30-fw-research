#define _GNU_SOURCE
#define RAMFX_DIAGNOSTICS 1
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../modules/menu/menu-layout.h"
#include "../modules/camera/still-fan.c"

/* Host-only OSAL double. No camera libraries, kernel messages or real fan. */
static unsigned ap, bo[72], reads, sent, allocated, queues, fail_at;
static int block, corrupt, fail_send, fail_free, race, fail_alloc;
static uint32_t ctrl[60], query[52], reply[10];
static unsigned char event[8];
unsigned ramfx_fan_get(uintptr_t base) { assert(base==1); return ap; }
static void set_level(int on)
{
    ctrl[0]=ctrl[1]=on ? 7 : 0;
    ctrl[59]=on ? 2 : 0;
}
static int dynamic(unsigned op,unsigned type,uintptr_t arg)
{
    if (op==0x2a) {
        assert(type==0x92 && !queues++);
        *(uint32_t *)arg=123;
        return 0;
    }
    assert(op==0x4a && !type && arg==123 && queues--==1);
    return fail_free;
}
static int alloc(uint32_t route, void **msg, unsigned size, int wait)
{
    assert(wait==1);
    if (route==0x80920871) {
        assert(size==sizeof query);
        *msg=query;
    } else {
        assert(route==0x80920915 && size==8);
        if (fail_alloc) return -1;
        *msg=event;
        if (race>0) bo[race]++;
        if (race==-1) ctrl[59]=2;
    }
    allocated++;
    return 0;
}
static int send_msg(uint32_t route,void *msg)
{
    if (route==0x80920871) {
        assert(msg==query && query[0]==3 && query[2]==12 && query[8]==0x920172);
        assert(query[9]==1 && query[41]==123 && (query[10] & ~255u)==0xff00);
    } else {
        assert(route==0x80920915 && msg==event);
        assert(!memcmp(event,"\1\0\0\200",4) && !event[6] && !event[7]);
        assert((event[4]==1 && event[5]==3) || (event[4]==2 && event[5]==1));
        if (fail_send) return -1;
        sent++;
        if (!block) set_level(event[4]==1);
    }
    allocated--;
    return 0;
}
static int recv_msg(uint32_t q,void **msg,int timeout)
{
    assert(q==123 && timeout==100);
    unsigned id=query[10]&255;
    assert(id==2 || id==61 || id==70 || id==71);
    if (++reads==fail_at) return -1;
    reply[0]=corrupt==1;
    reply[8]=(id+(corrupt==2)) | (bo[id]<<8);
    *msg=reply;
    allocated++;
    return 0;
}
static int size_msg(void *msg) { assert(msg==reply); return corrupt==3 ? 33 : 40; }
static int release(uint32_t q,void *msg)
{
    assert((q==123 && msg==reply) || (q==0x80920915 && msg==event));
    allocated--;
    return 0;
}
static const struct still_bus mock={dynamic,alloc,send_msg,recv_msg,size_msg,release};
static int level;
static const char *run(int op)
{
    level=-1;
    const char *error=still_request(1,&mock,ctrl,op,&level);
    assert(!queues && !allocated);
    if (error) assert(level==-1);
    return error;
}
static void stock(void)
{
    ap=sent=reads=fail_at=block=corrupt=fail_send=fail_free=race=fail_alloc=0;
    bo[2]=2; bo[61]=bo[70]=0; bo[71]=1;
    set_level(0);
    ownership=IDLE;
}
static void check_controller(void)
{
    static uint32_t image[0x16420/4];
    ElfW(Phdr) segments[]={
        {.p_type=PT_LOAD,.p_flags=PF_R|PF_X,.p_memsz=0x5717},
        {.p_type=PT_LOAD,.p_flags=PF_R|PF_W,.p_vaddr=0x15d60,.p_memsz=0x890}
    };
    struct dl_phdr_info info={.dlpi_addr=(uintptr_t)image,.dlpi_phdr=segments,
                              .dlpi_name=CONTROLLER_PATH,.dlpi_phnum=2};
    image[0x1e08/4]=0x5280d222; image[0x3770/4]=0xb9041c40;
    image[0x3820/4]=0xb9000660; image[0x4364/4]=0xb90332d4;
    const volatile uint32_t *ptr=NULL;
    assert(controller(&info,sizeof info,&ptr) && ptr==image+0x16330/4);
    ptr=NULL; segments[1].p_memsz=0x16420-0x15d60-1;
    assert(controller(&info,sizeof info,&ptr) && !ptr);
    segments[1].p_memsz++; image[0x4364/4]++;
    assert(controller(&info,sizeof info,&ptr) && !ptr);
    info.dlpi_name="/other/libfan.so";
    assert(!controller(&info,sizeof info,&ptr) && !ptr);
}
int main(void)
{
    check_controller();
    assert(level_count[LV_FAN]==5 && level_rows[LV_FAN][4].value==LV_STILL_FAN);
    assert(level_rows[LV_STILL_FAN][0].value==STILL_READ);
    assert(level_rows[LV_STILL_FAN][3].action==ACT_CANCEL);
    for (unsigned i=0;i<level_count[LV_VERSION];i++) assert(level_rows[LV_VERSION][i].label);
    stock();
    assert(!run(STILL_READ) && level==0 && !sent);
    assert(!run(STILL_OFF) && !sent);
    assert(!run(STILL_ON) && level==7 && sent==1 && event[4]==1);
    assert(!run(STILL_ON) && sent==1);
    assert(!run(STILL_OFF) && level==0 && sent==2 && event[4]==2);
    assert(!run(STILL_OFF) && sent==2 && ownership==IDLE);
    stock(); set_level(1);
    assert(!run(STILL_READ) && level==7);
    assert(run(STILL_OFF) && !sent); /* never take over someone else's output */
    stock(); ctrl[0]=7; assert(run(STILL_ON) && !sent);
    stock(); ap=4; assert(run(STILL_ON) && !sent);
    stock(); bo[71]=0; assert(run(STILL_ON) && !sent);
    stock(); bo[2]=1; assert(run(STILL_ON) && !sent);
    stock(); bo[61]=1; assert(run(STILL_ON) && !sent);
    stock(); bo[70]=1; assert(run(STILL_ON) && !sent);
    for (unsigned i=1;i<=8;i++) { stock(); fail_at=i; assert(run(STILL_ON) && !sent); }
    for (int i=1;i<=3;i++) { stock(); corrupt=i; assert(run(STILL_ON) && !sent); }
    int races[]={2,61,70,71,-1};
    for (unsigned i=0;i<5;i++) { stock(); race=races[i]; assert(run(STILL_ON) && !sent); }
    stock(); fail_free=1; assert(run(STILL_ON) && !sent);
    stock(); fail_alloc=1; assert(run(STILL_ON) && !sent);
    stock(); fail_send=1; assert(run(STILL_ON) && !sent && ownership==IDLE);
    stock(); block=1; assert(run(STILL_ON) && sent==1 && ownership==WAIT_ON);
    assert(run(STILL_ON) && sent==1);
    assert(run(STILL_OFF) && run(STILL_RESET) && sent==1 && ramfx_still_fan_pending());
    set_level(1); block=0; assert(!run(STILL_OFF) && sent==2 && level==0);
    stock(); fail_at=9; assert(run(STILL_ON) && sent==1 && ownership==WAIT_ON);
    assert(!run(STILL_OFF) && sent==2);
    stock(); assert(!run(STILL_ON)); bo[61]=1; assert(run(STILL_OFF) && sent==1);
    bo[61]=0; block=1; assert(run(STILL_OFF) && sent==2 && ownership==WAIT_OFF);
    assert(run(STILL_ON) && sent==2);
    assert(run(STILL_OFF) && run(STILL_RESET) && sent==2);
    set_level(0); assert(!run(STILL_OFF) && !ramfx_still_fan_pending() && sent==2);
    stock(); assert(!run(STILL_ON)); assert(!run(STILL_RESET) && sent==2 && level==0);
    assert(!ramfx_still_fan(1,STILL_RESET,&level) && level==-1);
    stock(); assert(!run(STILL_ON)); set_level(0); /* Sony reclaimed output */
    assert(!run(STILL_RESET) && sent==1 && !ramfx_still_fan_pending());
    stock(); assert(!run(STILL_ON)); fail_send=1;
    assert(run(STILL_RESET) && sent==1 && ramfx_still_fan_pending());
    stock(); assert(!atomic_flag_test_and_set(&busy));
    assert(ramfx_still_fan(1,STILL_ON,&level) && level==-1 && !sent);
    atomic_flag_clear(&busy);
    assert(ramfx_still_fan(1,(enum still_fan_op)-1,&level));
    puts("Still Fan: OK");
}
