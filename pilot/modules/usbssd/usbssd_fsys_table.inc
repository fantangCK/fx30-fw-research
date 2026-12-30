/* FX30 6.01 shared by the slot veto and one-shot diagnostic. Caller must
 * match libInfraFsys.so and hold the loader callback for both passes.
 * Only compare table values, never dereference a published drive handle. */
#pragma once
#include <link.h>
#include <stdint.h>
#include <string.h>

static int usbssd_fsys_table(const struct dl_phdr_info *info,uint64_t copy[2][64])
{
    uintptr_t base=info->dlpi_addr;
    if (!base || (base & 7) || base>UINTPTR_MAX-0x15a000 || !info->dlpi_phdr || info->dlpi_phnum!=6) return 0;
    const ElfW(Phdr) *p=info->dlpi_phdr;
    if (p[0].p_type!=PT_LOAD || p[0].p_flags!=(PF_R|PF_X) || p[0].p_vaddr ||
        p[0].p_offset || p[0].p_filesz!=0xa114f || p[0].p_memsz!=0xa114f ||
        p[1].p_type!=PT_LOAD || p[1].p_flags!=(PF_R|PF_W) || p[1].p_vaddr!=0xb1ca8 ||
        p[1].p_offset!=0xa1ca8 || p[1].p_filesz!=0x49d8 || p[1].p_memsz!=0xa87c8) return 0;
    static const uint32_t letters[]={0xd2800000,0x52800024,0xf8607ac2,0x1ac02083};
    static const uint32_t reverse[]={0xd0000400,0xf947d400,0x8b330c13,0xf9406a60};
    if (memcmp((const void *)(base+0x3119c),letters,sizeof letters) ||
        memcmp((const void *)(base+0x316e4),reverse,sizeof reverse) ||
        __atomic_load_n((const uint64_t *)(base+0xb3fa8),__ATOMIC_ACQUIRE)!=base+0x12e720) return 0;
    const uint64_t *table=(const uint64_t *)(base+0x12e720);
    for (int pass=0;pass<2;pass++)
        for (int i=0;i<64;i++) copy[pass][i]=__atomic_load_n(table+i,__ATOMIC_ACQUIRE);
    return 1; /* Caller must reconcile the two copies before use. */
}
