#pragma once
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>
/* FX30 6.01 upm.ko route 0x8092026f (k_upm_init_senser -> k_upm_apicb_senser
 * -> upm_cb_senser -> AdjustCodeRes). Request: u16@0==0x0101, subcmd u8@38
 * (1..45, high nibble != 0xf). Reply: byte0=8, byte1=1 ok / 0x80..0x81 error,
 * u32@24 payload tag, payload@28. subcmd 28 = upm_senser_box_temperature:
 * u16@28 = g_rsrc+199 raw box temperature (0x3ff = unset sentinel), s8@29 is
 * the high byte of the same u16. Validity flag lives at g_rsrc+198 and is not
 * returned. Same osal triple as upm_heat.h. */
struct box_msg {
    uint8_t magic[2];        /* 0..1   request 0x01,0x01 */
    uint8_t pad1[22];        /* 2..23  */
    uint32_t tag;            /* 24..27 reply payload tag (2 for box temp) */
    uint8_t payload[20];     /* 28..47 payload; raw u16 @ payload[0..1] */
};
_Static_assert(sizeof(struct box_msg)==48,"UPM box message layout");
enum { BOX_SUBCMD_TEMPERATURE=28 };
static int box_temp_get(uint16_t *raw,uint32_t *tag)
{
    const uint32_t route=0x8092026f;
    int (*alloc)(uint32_t,void **,unsigned,int)=dlsym(RTLD_DEFAULT,"osal_valloc_msg_wait");
    int (*send_sync)(uint32_t,void *)=dlsym(RTLD_DEFAULT,"osal_snd_sync_msg");
    int (*release)(uint32_t,void *)=dlsym(RTLD_DEFAULT,"osal_free_msg");
    if (!alloc || !send_sync || !release || !raw) return -1;
    struct box_msg req;
    memset(&req,0,sizeof req);
    req.magic[0]=1; req.magic[1]=1;
    req.payload[10]=BOX_SUBCMD_TEMPERATURE; /* absolute byte 38 */
    void *msg=NULL;
    if (alloc(route,&msg,sizeof req,1) || !msg) return -2;
    memcpy(msg,&req,sizeof req);
    int rc=send_sync(route,msg)==0 ? 0 : -3;
    if (!rc) {
        const struct box_msg *r=msg;
        if (r->magic[1]!=1 || r->magic[0]!=8) rc=-4;
        else {
            *raw=(uint16_t)(r->payload[0] | ((uint16_t)r->payload[1]<<8));
            if (tag) *tag=r->tag;
        }
    }
    if (release(route,msg)) return -5;
    return rc;
}
