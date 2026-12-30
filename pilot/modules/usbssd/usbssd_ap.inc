/* Stock FX30 6.01 appFw model, see role-evidence.md#ap-host. This is a
 * veto only. Never invoke model getters, launch network services, or treat
 * the absence of an AP owner as a Type-C lease. */
#pragma once
#include "pilot.h"
#include <link.h>
#include <stdint.h>
#include <string.h>

typedef struct {
    uint32_t id,desc,cell,width,getter,words[5];
} UsbApField;
static const UsbApField usb_ap_fields[]={
    {0x247,0x4a4d038,0x8230768,4,0x2931e80,{0xf002c760,0x91150000,0x91404000,0x9108a000,0xd65f03c0}},
    {0x1380,0x4a69d00,0x8761908,4,0x294eb30,{0xd002c680,0x91150000,0x91550400,0x910f2000,0xd65f03c0}},
    {0xba1,0x4a5b818,0x8345434,4,0x2940658,{0x9002c700,0x91150000,0x91449000,0x913bd000,0xd65f03c0}},
    {0xba2,0x4a5b840,0x8345448,4,0x2940680,{0x9002c700,0x91150000,0x91449000,0x913c2000,0xd65f03c0}},
    {0x1384,0x4a69da0,0x876193a,1,0x294ebd0,{0xd002c680,0x91150000,0x91550400,0x910fe800,0xd65f03c0}},
    {0x1385,0x4a69dc8,0x8761940,1,0x294ebf8,{0xd002c680,0x91150000,0x91550400,0x91100000,0xd65f03c0}}
};
enum { USB_AP_FIELDS=sizeof usb_ap_fields/sizeof usb_ap_fields[0] };
typedef struct { uint32_t value[USB_AP_FIELDS]; } UsbApState;
typedef PilotStatus (*UsbApReader)(uintptr_t,void *,size_t);

static int usb_ap_image(struct dl_phdr_info *info,size_t size,void *arg)
{
    (void)size;
    if (!info->dlpi_name || (strcmp(info->dlpi_name,"/usr/lib/appFw.so") &&
        strcmp(info->dlpi_name,"appFw.so"))) return 0;
    uintptr_t *base=arg;
    const ElfW(Phdr) *p=info->dlpi_phdr;
    if (*base || !info->dlpi_addr || info->dlpi_addr>UINTPTR_MAX-0x9dd0000 || !p ||
        info->dlpi_phnum!=6 || p[0].p_type!=PT_LOAD || p[0].p_flags!=(PF_R|PF_X) ||
        p[0].p_vaddr || p[0].p_offset || p[0].p_filesz!=p[0].p_memsz ||
        /* Pilot extends PT_LOAD[0] for the loader island (FX30 patch.json). */
        (p[0].p_filesz!=0x3d1392d && p[0].p_filesz!=0x3d13cb0) ||
        p[1].p_type!=PT_LOAD || p[1].p_flags!=(PF_R|PF_W) || p[1].p_vaddr!=0x3d23d38 ||
        p[1].p_offset!=0x3d13d38 || p[1].p_filesz!=0xe4aa00 || p[1].p_memsz!=0x60a5cc0) {
        *base=0; return 1;
    }
    *base=info->dlpi_addr;
    return 0;
}

static int usbssd_ap_sample(UsbApReader read_ap,UsbApState *out)
{
    if (!read_ap) return 0;
#ifdef USBSSD_FIXTURE
    uintptr_t base=0x10000000;
#else
    uintptr_t base=0;
    dl_iterate_phdr(usb_ap_image,&base);
    if (!base) return 0;
#endif
    UsbApState a[2]={0};
    for (unsigned i=0;i<USB_AP_FIELDS;i++) {
        const UsbApField *f=&usb_ap_fields[i];
        uint32_t code[5]; uint64_t desc[5];
        uint64_t id_kind=f->id | (f->width==1 ? UINT64_C(2)<<32 : 0);
        if (read_ap(base+f->getter,code,sizeof code) || memcmp(code,f->words,sizeof code) ||
            read_ap(base+f->desc,desc,sizeof desc) || desc[0]!=id_kind ||
            desc[3]!=f->cell-0x8220540 || desc[4]!=f->width) return 0;
    }
    for (unsigned pass=0;pass<2;pass++) for (unsigned i=0;i<USB_AP_FIELDS;i++) {
        unsigned k=pass ? USB_AP_FIELDS-1-i : i;
        const UsbApField *f=&usb_ap_fields[k];
        if (read_ap(base+f->cell,&a[pass].value[k],f->width)) return 0;
    }
    if (memcmp(a,a+1,sizeof a[0])) return 0;
    *out=a[0];
    return 1;
}

static const char *usbssd_ap_block(const UsbApState *s)
{
    const uint32_t *v=s->value;
    /* scr7236_0016: RUNNING=0, NOT_RUNNING=1. Selection alone is not activity. */
    static const char *const lan[]={NULL,"AP LAN starting","AP LAN connecting","AP LAN connected"};
    static const char *const tether[]={NULL,"AP tether starting","AP tether connecting","AP tether connected"};
    if (v[0]>1 || v[1]>2 || v[2]>3 || v[3]>3 || v[4]>1 || v[5]>1 || (v[2] && v[3]))
        return "AP USB unknown";
    if (v[4]) return "AP LAN stopping";
    if (v[5]) return "AP tether stopping";
    if (v[2]) return lan[v[2]];
    if (v[3]) return tether[v[3]];
    if (!v[0]) return v[1]==0 ? "AP USB-LAN active" : v[1]==1 ? "AP tether active" : "AP Host busy";
    return v[1]!=2 ? "AP USB selected" : NULL;
}
