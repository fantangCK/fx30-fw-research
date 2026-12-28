#include "../checks/pilot_checks.c"
#include <assert.h>

static struct heat_sample msg;
static unsigned half=132;
static int fail;
int osal_valloc_msg_wait(uint32_t route,void **out,unsigned size,int timeout)
{
    assert(route==0x809208d0 && size==16 && timeout==1);
    *out=&msg;return 0;
}
int osal_snd_sync_msg(uint32_t route,void *p)
{
    assert(route==0x809208d0 && p==&msg && msg.id==2 && msg.cmd==0x920111);
    msg.fields[0]=514;msg.fields[1]=half;return fail;
}
int osal_free_msg(uint32_t route,void *p){assert(route==0x809208d0 && p==&msg);return 0;}
int main(void)
{
    char text[32]={0};
    assert(lv_temp_read(text) && !strcmp(text,"CMOS 46.0 C"));
    assert(lv_temp_read(text) && !strcmp(text,"CMOS 46.0 C"));
    half=133;assert(lv_temp_read(text) && !strcmp(text,"CMOS 46.5 C"));
    fail=1;assert(!lv_temp_read(text) && !*text);
    PilotUiOption o={0};lv_temp_toggle(&o,NULL);assert(!strcmp(o.action_text,"Unavailable"));
    puts("OK: optional live temperature uses fresh UPM GET and clears failed samples");
}
