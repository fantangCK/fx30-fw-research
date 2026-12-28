#pragma once
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>
struct heat_sample { uint32_t cmd, id; uint16_t fields[4]; };
_Static_assert(sizeof(struct heat_sample)==16,"UPM GET layout");
/* FX30 6.01 libfan.so +0x39b4 and upm.ko +0x24ef0. Sync GET retains ownership. */
static int heat_get(unsigned id,struct heat_sample *out)
{
    const uint32_t route=0x809208d0;
    int (*alloc)(uint32_t,void **,unsigned,int)=dlsym(RTLD_DEFAULT,"osal_valloc_msg_wait");
    int (*send_sync)(uint32_t,void *)=dlsym(RTLD_DEFAULT,"osal_snd_sync_msg");
    int (*release)(uint32_t,void *)=dlsym(RTLD_DEFAULT,"osal_free_msg");
    if (!alloc || !send_sync || !release || id>=19 || !out) return 0;
    void *msg=NULL;
    struct heat_sample req={0x920111,id,{65535,65535,65535,65535}};
    if (alloc(route,&msg,sizeof req,1) || !msg) return 0;
    memcpy(msg,&req,sizeof req);
    int ok=send_sync(route,msg)==0;
    if (ok) memcpy(out,msg,sizeof req);
    return !release(route,msg) && ok && out->cmd==req.cmd && out->id==id;
}
