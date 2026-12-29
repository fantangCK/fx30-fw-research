/* FX30 6.01, see fsys-drive-evidence.md. Observe ONLY the loaded object's
 * fixed tables, under the loader callback. No dlopen, function call into Fsys,
 * pointer chasing, volume access or inference of write permission. */
#include <link.h>

typedef struct { int id, seen, letter; } UsbSsdFsysView;

static int usbssd_fsys_index(const char *name, const char *dev)
{
    static const char *const nodes[]={"sda","sdb","sdc","sdd"};
    static const char *const ids[]={"8:0","8:16","8:32","8:48"};
    for (int i=0;i<4;i++)
        if (!strcmp(name,nodes[i]) && !strcmp(dev,ids[i])) return 26+i;
    return -1;
}

/* Nonzero (including unknown) vetoes POSIX. Zero means no link observed. */
static int usbssd_fsys_slot(const uint64_t a[64], const uint64_t b[64], int id)
{
    if (id<26 || id>29 || memcmp(a,b,64*sizeof *a)) return -1;
    uint64_t drive=a[26+id];
    if (!drive) {
        /* A letter without its reverse device entry may be this very disk
         * during mount/unmount. Do not infer an unused target in that gap. */
        for (int i=0;i<26;i++) {
            if (!a[i]) continue;
            int matches=0;
            for (int j=26;j<64;j++) matches += a[i]==a[j];
            if (matches!=1 || (a[i] & 7)) return -1;
        }
        return 0;
    }
    if (drive & 7) return -1;
    int letter=-1;
    for (int i=0;i<64;i++) {
        if (a[i]!=drive || i==26+id) continue;
        if (i>=26 || letter!=-1) return -1;
        letter='A'+i;
    }
    return letter;
}

static int usbssd_fsys_cb(struct dl_phdr_info *info,size_t size,void *arg)
{
    (void)size;
    const char *name=info->dlpi_name;
    if (!name || (strcmp(name,"/usr/lib/libInfraFsys.so") && strcmp(name,"libInfraFsys.so"))) return 0;
    UsbSsdFsysView *v=arg;
    v->letter=-1;
    if (v->seen++) return 1;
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
    uint64_t copy[2][64];
    for (int pass=0;pass<2;pass++)
        for (int i=0;i<64;i++) copy[pass][i]=__atomic_load_n(table+i,__ATOMIC_ACQUIRE);
    v->letter=usbssd_fsys_slot(copy[0],copy[1],v->id);
    return 0;
}

#ifdef USBSSD_FIXTURE
/* Only the fixture maps a synthetic Linux device unrelated to the camera. */
static int fixture_fsys;
#endif
static int usbssd_fsys_observe(const char *name,const char *dev)
{
#ifdef USBSSD_FIXTURE
    if (!strcmp(name,"sdaa")) return fixture_fsys;
#endif
    UsbSsdFsysView view={.id=usbssd_fsys_index(name,dev),.letter=-1};
    if (view.id>=0) dl_iterate_phdr(usbssd_fsys_cb,&view);
    return view.letter;
}
