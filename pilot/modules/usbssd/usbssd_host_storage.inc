/* FX30 6.01: an additional veto for the read-only LAN diagnostics. Never
 * construct HostStorage, call its methods or follow the stored filename. */
#pragma once
#include <link.h>

enum { HS_UNKNOWN, HS_ABSENT, HS_EMPTY, HS_BUSY };
typedef struct {
    uintptr_t base,object;
    int state;
} HostStorageView;

static int storage_image(struct dl_phdr_info *info,size_t size,void *ctx)
{
    (void)size;
    uintptr_t *base=ctx;
    if (!info->dlpi_name || !strstr(info->dlpi_name,"libInfraUsbHostStorage.so")) return 0;
    const ElfW(Phdr) *p=info->dlpi_phdr;
    if (*base || strcmp(info->dlpi_name,"/usr/lib/libInfraUsbHostStorage.so") ||
        !pointer_ok(info->dlpi_addr) || !p || info->dlpi_phnum!=6 ||
        p[0].p_type!=PT_LOAD || p[0].p_flags!=(PF_R|PF_X) || p[0].p_vaddr || p[0].p_offset ||
        p[0].p_filesz!=0x5dba || p[0].p_memsz!=0x5dba ||
        p[1].p_type!=PT_LOAD || p[1].p_flags!=(PF_R|PF_W) || p[1].p_vaddr!=0x16b60 ||
        p[1].p_offset!=0x6b60 || p[1].p_filesz!=0x7d0 || p[1].p_memsz!=0x818) return 1;
    *base=info->dlpi_addr;
    return 0;
}

static int storage_code(int fd,uintptr_t base)
{
    static const Guard guard[]={
        {0x48fc,0xf0000093},{0x4900,0x910da260},{0x490c,0xf0000094},
        {0x491c,0xd2802a00},{0x4930,0xf901ba95},{0x4938,0xf941ba80},
        {0x47fc,0x91022278},{0x4808,0x97fffa72},{0x3918,0x91022000},{0x3924,0x91022000},
        {0x4d44,0xf947d400},{0x4d48,0x91004000},{0x4d4c,0xf9000260},
        {0x4ea0,0x3940c000},{0x4ea8,0x3940c400},{0x4e50,0x3900c003},
        {0x4e94,0x3900c01f},{0x4f10,0x3900c660},{0x4f1c,0x3900c41f}
    };
    return CHECK_CODE(fd,base,guard)==1;
}

static int storage_flags(int fd,uintptr_t base,uintptr_t *object)
{
    uintptr_t cell[2],tag;
    unsigned char flags[2];
    if (!copy_self(fd,cell,base+0x17368,sizeof cell) || cell[0]!=1 || !pointer_ok(cell[1]) ||
        !copy_self(fd,&tag,cell[1]+0x88,sizeof tag) || tag!=base+0x16b98 ||
        !copy_self(fd,flags,cell[1]+0xb8,sizeof flags) || flags[0]>1 || flags[1]>1) return HS_UNKNOWN;
    *object=cell[1];
    /* Delete clears valid but not necessarily opened. Both must be zero. */
    return flags[0] || flags[1] ? HS_BUSY : HS_EMPTY;
}

static void storage_view(HostStorageView *v)
{
    uintptr_t end=0,object=0;
    *v=(HostStorageView){0};
    if (dl_iterate_phdr(storage_image,&v->base)) return;
    if (!v->base) v->state=HS_ABSENT;
    else {
        int fd=open("/proc/self/mem",O_RDONLY|O_CLOEXEC);
        if (fd<0) return;
        if (storage_code(fd,v->base)) {
            int first=storage_flags(fd,v->base,&v->object);
            if (first==storage_flags(fd,v->base,&object) && object==v->object) v->state=first;
        }
        close(fd);
    }
    if (dl_iterate_phdr(storage_image,&end) || end!=v->base) v->state=HS_UNKNOWN;
}
