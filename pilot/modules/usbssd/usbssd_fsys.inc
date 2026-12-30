/* FX30 6.01, see fsys-drive-evidence.md. Observe ONLY the loaded object's
 * fixed tables, under the loader callback. No dlopen, function call into Fsys,
 * pointer chasing, volume access or inference of write permission. */
#include "usbssd_fsys_table.inc"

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
    uint64_t copy[2][64];
    if (!usbssd_fsys_table(info,copy)) return 0;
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
