/* Only compare the in-image Fsys table; never follow a target process pointer. */
static void test_fsys(void)
{
    uint64_t a[64]={0}, b[64]={0};
    const uint64_t drive=0x12345000;
    for (int i=0;i<4;i++) {
        char disk[]="sda", dev[16]; disk[2]+=i;
        snprintf(dev,sizeof dev,"8:%d",16*i);
        assert(usbssd_fsys_index(disk,dev)==26+i);
        assert(usbssd_fsys_index(disk,"8:1")==-1);
        assert(usbssd_fsys_slot(a,b,26+i)==0);
        a[i]=b[i]=drive; /* letter visible before reverse publication */
        assert(usbssd_fsys_slot(a,b,26+i)<0);
        a[26+11]=b[26+11]=drive; /* unrelated SD is fully paired */
        assert(usbssd_fsys_slot(a,b,26+i)==0);
        memset(a,0,sizeof a); memset(b,0,sizeof b);
        a[26+26+i]=drive;
        assert(usbssd_fsys_slot(a,b,26+i)<0);
        memcpy(b,a,sizeof b);
        assert(usbssd_fsys_slot(a,b,26+i)<0);
        a[i]=b[i]=drive;
        assert(usbssd_fsys_slot(a,b,26+i)=='A'+i);
        a[25]=b[25]=drive;
        assert(usbssd_fsys_slot(a,b,26+i)<0);
        a[25]=b[25]=0;
        a[63]=b[63]=drive;
        assert(usbssd_fsys_slot(a,b,26+i)<0);
        memset(a,0,sizeof a); memset(b,0,sizeof b);
    }
    assert(usbssd_fsys_index("sda1","8:0")==-1 && usbssd_fsys_index("sde","8:64")==-1);
    assert(usbssd_fsys_slot(a,b,-1)<0 && usbssd_fsys_slot(a,b,30)<0);
    const char *path=getenv("PILOT_TEST_FSYS");
    if (!path) return;
    FILE *f=fopen(path,"rb"); assert(f);
    unsigned char *mem=calloc(1,0x15a000); assert(mem);
    assert(fread(mem,1,0xa114f,f)==0xa114f);
    assert(!fseek(f,0xa1ca8,SEEK_SET));
    assert(fread(mem+0xb1ca8,1,0x49d8,f)==0x49d8 && !fclose(f));
    ElfW(Phdr) *ph=(ElfW(Phdr)*)(mem+sizeof(ElfW(Ehdr)));
    struct dl_phdr_info info={.dlpi_addr=(uintptr_t)mem,.dlpi_phdr=ph,.dlpi_phnum=6,
                              .dlpi_name="/usr/lib/libInfraFsys.so"};
    UsbSsdFsysView v={.id=26};
    usbssd_fsys_cb(&info,sizeof info,&v);
    assert(v.seen && v.letter<0); /* missing relocation */
    uint64_t got=(uintptr_t)mem+0x12e720;
    memcpy(mem+0xb3fa8,&got,8);
    memcpy(mem+0x12e720+22*8,&drive,8);
    memcpy(mem+0x12e720+52*8,&drive,8);
    v=(UsbSsdFsysView){.id=26};
    usbssd_fsys_cb(&info,sizeof info,&v); assert(v.letter=='W');
    usbssd_fsys_cb(&info,sizeof info,&v); assert(v.letter<0);
    mem[0x316ec]^=1;
    v=(UsbSsdFsysView){.id=26};
    usbssd_fsys_cb(&info,sizeof info,&v); assert(v.letter<0);
    mem[0x316ec]^=1;
    ph[1].p_memsz=0x100;
    v=(UsbSsdFsysView){.id=26};
    usbssd_fsys_cb(&info,sizeof info,&v); assert(v.letter<0);
    free(mem);
}
