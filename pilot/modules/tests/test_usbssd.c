#define USBSSD_FIXTURE 1
#define _GNU_SOURCE
#include <unistd.h>
#include <errno.h>
static int fault, calls, syncs;
static ssize_t fixture_write(int fd, const void *buf, size_t len)
{
    ++calls;
    if (fault == 7) return write(fd, buf, len);
    if (fault == 1 && calls == 1) { errno = EINTR; return -1; }
    if (fault == 2 && calls > 1) { errno = ENOSPC; return -1; }
    if (fault == 3) return 0;
    return write(fd, buf, len > 2 ? 2 : len);
}
static int fixture_sync(int fd)
{
    if (fault == 4 || (fault == 5 && ++syncs == 2) || (fault == 6 && ++syncs == 3)) { errno = EIO; return -1; }
    return fsync(fd);
}
#include <sys/vfs.h>
static unsigned fs_read_count, fs_bad;
static long fixture_magic = 0xef53;
static int fixture_fs(int fd, struct statfs *fs)
{
    ++fs_read_count;
    if (!fixture_magic || fstatfs(fd,fs)) return -1;
    fs->f_type = fixture_magic;
    if (fs_bad == 1) fs->f_flags |= 1; /* ST_RDONLY */
    if (fs_bad == 2) fs->f_blocks = 0;
    if (fs_bad == 3) fs->f_bsize = 0;
    if (fs_bad == 4) fs->f_bavail = 0;
    if (fs_bad == 5) fs->f_bavail = fs->f_bfree + 1;
    if (fs_bad == 6) fs->f_bfree = fs->f_blocks + 1;
    if (fs_bad == 7) fs->f_frsize = 0;
    if (fs_bad == 8) fs->f_bavail = fs->f_bfree = fs->f_blocks = (unsigned long)-1;
    if (fs_bad == 9) { fs->f_bavail = 1; fs->f_frsize = 512; }
    return 0;
}
#define USBSSD_FSTATFS fixture_fs
#define USBSSD_WRITE fixture_write
#define USBSSD_SYNC fixture_sync
#include "../usbssd/usbssd_port_cache.inc"
static Cache fixture_port;
static Arbitration fixture_arb;
static int fixture_port_rc=-2;
static int fixture_port_read(Cache *a,Arbitration *x)
{
    (void)usbssd_port_read;
    *a=fixture_port;
    *x=fixture_arb;
    return fixture_port_rc;
}
#define usbssd_port_read fixture_port_read
#include "../usbssd/pilot_usbssd.c"
#undef usbssd_port_read
#include "../../tools/usbssd_power_probe.c"
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>

static void put(const char *path, const char *s)
{
    FILE *f = fopen(path, "w");
    assert(f && fputs(s, f) >= 0 && !fclose(f));
}
static void mkdirs(const char *path)
{
    char tmp[512];
    snprintf(tmp, sizeof tmp, "%s", path);
    for (char *p = tmp + 1; *p; ++p) {
        if (*p == '/') {
            *p = 0;
            mkdir(tmp, 0700);
            *p = '/';
        }
    }
    mkdir(tmp, 0700);
}
static void linkto(const char *target, const char *path)
{
    unlink(path);
    assert(!symlink(target, path));
}

#define UDC "sys/class/udc/f10c0000.usb"
#define STATE UDC "/state"
#include "test_usbssd_fsys.inc"
static void confirm_photo(PilotUiOption *o)
{
    unsigned reads=fs_read_count;
    o->on_change(o,NULL);
    assert(!strcmp(o->action_text,"Press to enable"));
    o->on_change(o,NULL);
    assert(!strcmp(o->action_text,"Photo copy on"));
    assert(reads==fs_read_count);
}
static void test_photo(int dir, const UsbSsdTarget *target)
{
    PilotUiOption *o=&usbssd_options[PHOTO_ROW];
    assert(!strcmp(o->label,"USB SSD Photo") && o->kind==PILOT_UI_OPT_ACTION);
    o->on_change(o,NULL);
    assert(!strcmp(o->action_text,"No photo source"));
    UsbSsdTarget wrong=*target; wrong.dir_ino++;
    assert(!pilot_usbssd_photo_attach_v1(dir,&wrong));
    uint64_t id=pilot_usbssd_photo_attach_v1(dir,target);
    assert(id && !pilot_usbssd_photo_attach_v1(dir,target));
    const unsigned char jpg[]={255,216,255,224,0,2,255,217};
    const unsigned char arw[]={'I','I',42,0,8,0,0,0,0,0};
    const unsigned char hif[]={0,0,0,16,'f','t','y','p','h','e','i','c',0,0,0,0};
    assert(pilot_usbssd_photo_save_v1(id,"DSC00001.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    confirm_photo(o);
    assert(pilot_usbssd_photo_save_v1(id+1,"DSC00001.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    assert(pilot_usbssd_photo_save_v1(id,"../BAD.JPG",jpg,sizeof jpg)==USBSSD_INVALID);
    assert(pilot_usbssd_photo_save_v1(id,"BAD.MP4",jpg,sizeof jpg)==USBSSD_INVALID);
    assert(pilot_usbssd_photo_save_v1(id,"BAD.JPG",jpg,sizeof jpg-1)==USBSSD_INVALID);
    assert(pilot_usbssd_photo_save_v1(id,"BAD.ARW",jpg,sizeof jpg)==USBSSD_INVALID);
    assert(!atomic_flag_test_and_set(&g_busy));
    assert(pilot_usbssd_photo_save_v1(id,"DSC00001.JPG",jpg,sizeof jpg)==USBSSD_BUSY);
    atomic_flag_clear(&g_busy);
    assert(pilot_usbssd_photo_save_v1(id,"DSC00001.JPG",jpg,sizeof jpg)==USBSSD_WRITTEN);
    assert(pilot_usbssd_photo_save_v1(id,"DSC00001.ARW",arw,sizeof arw)==USBSSD_WRITTEN);
    assert(pilot_usbssd_photo_save_v1(id,"DSC00002.HIF",hif,sizeof hif)==USBSSD_WRITTEN);
    assert(access("out/DSC00001.JPG.part",F_OK));
    usbssd_refresh(NULL,NULL); assert(!strcmp(o->action_text,"Photo copy on"));
    size_t large_size=16u*1024*1024+23;
    unsigned char *large=calloc(1,large_size); assert(large);
    memcpy(large,arw,sizeof arw); large[large_size-1]=123;
    calls=0; fault=7;
    assert(pilot_usbssd_photo_save_v1(id,"LARGE.ARW",large,large_size)==USBSSD_WRITTEN);
    assert(calls==2); fault=0;
    int check=open("out/LARGE.ARW",O_RDONLY); unsigned char buf[8192]; assert(check>=0);
    for(size_t off=0;off<large_size;) {
        ssize_t n=read(check,buf,sizeof buf);
        assert(n>0 && (size_t)n<=large_size-off && !memcmp(buf,large+off,n)); off+=n;
    }
    assert(!read(check,buf,1)); close(check); free(large);
    o->on_change(o,NULL); assert(!strcmp(o->action_text,"Photo copy off"));
    assert(pilot_usbssd_photo_save_v1(id,"OFF.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    o->on_change(o,NULL);
    unsigned char other[sizeof jpg]; memcpy(other,jpg,sizeof other); other[3]++;
    assert(pilot_usbssd_photo_save_v1(id,"DSC00001.JPG",other,sizeof other)==USBSSD_IO);
    int fd=open("out/DSC00001.JPG",O_RDONLY);
    assert(fd>=0 && read(fd,other,sizeof other)==sizeof jpg && !memcmp(other,jpg,sizeof jpg)); close(fd);
    assert(pilot_usbssd_photo_save_v1(id,"NEXT.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    assert(pilot_usbssd_photo_detach_v1(id));
    uint64_t next=pilot_usbssd_photo_attach_v1(dir,target);
    assert(next && next!=id && !pilot_usbssd_photo_detach_v1(id));
    confirm_photo(o);
    assert(pilot_usbssd_photo_save_v1(id,"STALE.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=0\n");
    assert(pilot_usbssd_photo_save_v1(next,"LOST.JPG",jpg,sizeof jpg)==USBSSD_TARGET);
    assert(access("out/LOST.JPG.part",F_OK) && access("out/LOST.JPG",F_OK));
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\n");
    assert(pilot_usbssd_photo_save_v1(next,"LOST.JPG",jpg,sizeof jpg)==USBSSD_DISABLED);
    assert(pilot_usbssd_photo_detach_v1(next));
    for(fault=2;fault<=6;fault++) {
        char name[24],path[32]; snprintf(name,sizeof name,"FAIL%d.JPG",fault);
        snprintf(path,sizeof path,"out/%s",name);
        calls=syncs=0;
        id=pilot_usbssd_photo_attach_v1(dir,target); assert(id); confirm_photo(o);
        int rc=pilot_usbssd_photo_save_v1(id,name,jpg,sizeof jpg);
        if(fault==6) assert(rc==USBSSD_UNCERTAIN && !access(path,F_OK));
        else assert(rc==USBSSD_IO && access(path,F_OK));
        o->on_change(o,NULL); assert(!strcmp(o->action_text,"Check SSD files"));
        assert(pilot_usbssd_photo_detach_v1(id));
    }
    fault=0;
}
static uint32_t ap_values[6]={1,2,0,0,0,0};
static void test_writer(void)
{
    /* Bind a real temporary directory fd to a simulated USB partition. */
    mkdirs("out");
    int dir = open("out", O_RDONLY|O_DIRECTORY), other = open(".", O_RDONLY|O_DIRECTORY);
    assert(dir >= 0 && other >= 0);
    struct stat st;
    assert(!fstat(dir, &st));
    uint64_t mid = fd_mount_id(dir);
    assert(mid);
    char dev[48], mi[192];
    snprintf(dev, sizeof dev, "%u:%u\n", major(st.st_dev), minor(st.st_dev));
    put("sys/class/block/sdaa/sdaa1/dev", dev);
    snprintf(mi, sizeof mi, "%llu 1 %u:%u / /out rw - ext4 /dev/sdaa1 rw\n",
             (unsigned long long)mid, major(st.st_dev), minor(st.st_dev));
    put("proc/self/mountinfo", mi);
    UsbSsdTarget target;
    UsbSsdTarget rejected;
    assert(!pilot_usbssd_target_v1(dir,&rejected)); /* missing owner view */
    mkdirs("proc/self/fd");
    linkto("/dev/sda1", "proc/self/fd/1");
    linkto("/dev/sdaab", "proc/self/fd/2");
    linkto("/dev/nflasha2", "proc/self/fd/3");
    /* Read test: one fixed, non-user file only on an already mounted
     * USB directory. No synthetic result from mountinfo or the block stat. */
    UsbSsdStatus probe;
    usbssd_sample(&probe);
    unsigned char marker[4096];
    for (unsigned i=0;i<sizeof marker;i++) marker[i]=(unsigned char)(i*17+31);
    int testfd=openat(dir,"PILOTRD.BIN",O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(testfd>=0 && write(testfd,marker,sizeof marker)==sizeof marker);
    assert(!close(testfd));
    assert(probe.devices>1 && usbssd_marker_read(&probe)==SSD_TEST_BUSY);
    /* Simulate a single device. A click starts one worker, never a read
     * on the UI thread. Consume the result exactly once. */
    assert(!unlink("sys/bus/usb/devices/2-1"));
    usbssd_sample(&probe); assert(probe.devices==1);
    ap_values[5]=1; assert(usbssd_marker_read(&probe)==SSD_TEST_BUSY); ap_values[5]=0;
    assert(usbssd_marker_read(&probe)==SSD_TEST_FILE);
    probe.raw_veto=-1; assert(!usbssd_test_click(&probe,1,1)); probe.raw_veto=0;
    assert(!usbssd_test_click(&probe,0,1));
    assert(!strcmp(usbssd_test_click(&probe,1,1),"Reading test file"));
    for (int i=0;i<200 && atomic_load(&test_state)==SSD_TEST_RUNNING;i++) usleep(10000);
    assert(atomic_load(&test_state)==SSD_TEST_FILE);
    assert(!strcmp(usbssd_test_click(&probe,1,1),"Last: File OK 4096 B"));
    assert(atomic_load(&test_state)==SSD_TEST_IDLE);
    ++probe.mount_id; assert(usbssd_marker_read(&probe)==SSD_TEST_CHANGED); --probe.mount_id;
    probe.fsys_letter='A'; assert(usbssd_marker_read(&probe)==SSD_TEST_BUSY); probe.fsys_letter=0;
    probe.host_state=USBSSD_HOST_OBSERVED; assert(usbssd_marker_read(&probe)==SSD_TEST_BUSY);
    probe.host_state=USBSSD_HOST_ON;
    testfd=openat(dir,"PILOTRD.BIN",O_WRONLY); assert(testfd>=0);
    assert(pwrite(testfd,"!",1,4095)==1 && !close(testfd));
    assert(usbssd_marker_read(&probe)==SSD_TEST_BAD_FILE);
    assert(!unlinkat(dir,"PILOTRD.BIN",0));
    assert(usbssd_marker_read(&probe)==SSD_TEST_NO_FILE);
    assert(!symlinkat("/dev/null",dir,"PILOTRD.BIN"));
    assert(usbssd_marker_read(&probe)==SSD_TEST_BAD_FILE);
    assert(!unlinkat(dir,"PILOTRD.BIN",0));
    linkto("../../../devices/platform/usb2/2-1", "sys/bus/usb/devices/2-1");
    usbssd_sample(&probe);
    assert(pilot_usbssd_target_v1(dir, &target));
    for (int busy=-1;busy<=1;busy+=2) {
        fixture_fsys=busy<0?-1:'W';
        assert(!pilot_usbssd_target_v1(dir,&rejected));
        assert(!pilot_usbssd_photo_attach_v1(dir,&target));
        usbssd_refresh(NULL,NULL);
        assert(!strcmp(usbssd_options[PHOTO_ROW-3].action_text,
                busy<0?"Fsys unknown":"Fsys W: in use"));
    }
    fixture_fsys=0;
    const char *busy_nodes[]={"/dev/sdaa", "/dev/sdaa1", "/dev/sdaa12 (deleted)"};
    for (unsigned i=0; i<3; ++i) {
        linkto(busy_nodes[i], "proc/self/fd/4");
        assert(!pilot_usbssd_target_v1(dir,&rejected));
        assert(!pilot_usbssd_photo_attach_v1(dir,&target));
    }
    assert(!unlink("proc/self/fd/4"));
    for (fs_bad=1; fs_bad<=8; ++fs_bad) {
        assert(!pilot_usbssd_target_v1(dir,&rejected));
        assert(!rejected.mount_id);
    }
    fs_bad=0;
    fs_bad=9;
    assert(!same_target_space(dir,&target,513));
    fs_bad=0;
    fixture_magic=0;
    assert(!pilot_usbssd_target_v1(dir,&rejected));
    fixture_magic=0x2011bab0;
    assert(!pilot_usbssd_target_v1(dir,&rejected));
    char alt[192];
    snprintf(alt,sizeof alt,"%llu 1 %u:%u / /out rw - exfat /dev/sdaa1 rw\n",
             (unsigned long long)mid,major(st.st_dev),minor(st.st_dev));
    put("proc/self/mountinfo",alt);
    assert(pilot_usbssd_target_v1(dir,&rejected));
    fixture_magic=0xef53;
    snprintf(alt,sizeof alt,"%llu 1 %u:%u / /out rw - fuseblk /dev/sdaa1 rw\n",
             (unsigned long long)mid,major(st.st_dev),minor(st.st_dev));
    put("proc/self/mountinfo",alt);
    assert(!pilot_usbssd_target_v1(dir,&rejected));
    assert(!pilot_usbssd_photo_attach_v1(dir,&target));
    put("proc/self/mountinfo",mi);
    mkdirs(UDC);
    put(STATE, "configured\n");
    UsbSsdTarget conflict;
    assert(!pilot_usbssd_target_v1(dir, &conflict));
    put(STATE, "not attached\nconfigured\n");
    assert(!pilot_usbssd_target_v1(dir, &conflict));
    put(STATE, "not attached\n");
    assert(pilot_usbssd_target_v1(dir, &conflict));
    unlink(STATE); assert(!rmdir(UDC)); /* UDC can disappear in host mode */
    UsbSsdTarget wrong=target;
    ++wrong.mount_id;
    assert(!pilot_usbssd_photo_attach_v1(dir,&wrong));
    assert(!pilot_usbssd_photo_attach_v1(other,&target));
    put("proc/self/mountinfo", "36 1 8:17 / /out rw - ext4 /dev/sdaa1 rw\n");
    assert(!pilot_usbssd_target_v1(dir, &wrong) && !wrong.mount_id);
    put("proc/self/mountinfo", mi);
    char changed[192];
    snprintf(changed, sizeof changed, "%llu 1 %u:%u / /out rw - ext4 /dev/sdaa1 rw\n",
             (unsigned long long)mid + 1, major(st.st_dev), minor(st.st_dev));
    put("proc/self/mountinfo", changed);
    assert(!pilot_usbssd_target_v1(dir, &wrong)); /* same dev, different mount */
    put("proc/self/mountinfo", mi);
    put("sys/class/block/sdaa/sdaa1/dev", "8:16\n"); /* aliases whole disk */
    assert(!pilot_usbssd_target_v1(dir, &wrong));
    put("sys/class/block/sdaa/sdaa1/dev", dev);
    int path = open("out", O_PATH|O_DIRECTORY);
    assert(path >= 0 && !pilot_usbssd_target_v1(path, &wrong));
    close(path);
    test_photo(dir,&target);
    close(dir);
    close(other);
}

/* SDK fixture: exercise the real descriptor, instruction and width checks. */
static int ap_fault,ap_samples;
static PilotStatus ap_fixture_read(uintptr_t addr,void *out,size_t n)
{
    assert(addr>=0x10000000);
    uintptr_t off=addr-0x10000000;
    for (unsigned i=0;i<6;i++) {
        const UsbApField *f=&usb_ap_fields[i];
        if (off==f->getter) {
            assert(n==20); memcpy(out,f->words,n);
            if (ap_fault==1 && i==1) ((unsigned char *)out)[2]^=1;
            return PILOT_STATUS_OK;
        }
        if (off==f->desc) {
            uint64_t desc[]={f->id | ((uint64_t)(f->width==1?2:0)<<32),1,0,f->cell-0x8220540,f->width};
            if (ap_fault==2 && i==5) desc[4]=4;
            if (ap_fault==3 && i==0) desc[3]++;
            assert(n==sizeof desc); memcpy(out,desc,n); return PILOT_STATUS_OK;
        }
        if (off==f->cell) {
            if (ap_fault==4 && i==4) return PILOT_STATUS_DISABLED;
            assert(n==f->width);
            memcpy(out,ap_values+i,n);
            if (i==0 && ++ap_samples%2==0 && ap_fault==5) *(uint32_t *)out=0;
            return PILOT_STATUS_OK;
        }
    }
    assert(0); return PILOT_STATUS_DISABLED;
}
static void test_ap_image(void)
{
    ElfW(Phdr) ph[6]={
        {.p_type=PT_LOAD,.p_flags=PF_R|PF_X,.p_filesz=0x3d1392d,.p_memsz=0x3d1392d},
        {.p_type=PT_LOAD,.p_flags=PF_R|PF_W,.p_vaddr=0x3d23d38,.p_offset=0x3d13d38,
         .p_filesz=0xe4aa00,.p_memsz=0x60a5cc0}};
    const char *file=getenv("PILOT_TEST_USB_APPFW");
    if (file) {
        int fd=open(file,O_RDONLY); assert(fd>=0);
        assert(pread(fd,ph,sizeof ph,64)==sizeof ph);
        for (unsigned i=0;i<USB_AP_FIELDS;i++) {
            const UsbApField *f=&usb_ap_fields[i];
            uint32_t code[5]; uint64_t desc[5];
            assert(pread(fd,code,sizeof code,f->getter)==sizeof code && !memcmp(code,f->words,sizeof code));
            assert(pread(fd,desc,sizeof desc,f->desc-0x10000)==sizeof desc);
            assert(desc[0]==(f->id | ((uint64_t)(f->width==1?2:0)<<32)) &&
                   desc[3]+0x8220540==f->cell && desc[4]==f->width);
        }
        /* Stock enum records contain numeric value, NUL-inclusive length and string pointer. */
        const char *state[]={"OFF","STARTING","CONNECTING","CONNECTED"};
        for (int net=0;net<2;net++) for (unsigned i=0;i<4;i++) {
            uint32_t row[4]; char want[72],got[72];
            int n=snprintf(want,sizeof want,"USB_%s_FUNCTION_INTERNAL_STATE_%s",
                           net ? "TETHERING" : "LAN",state[i]);
            assert(n>0 && n<(int)sizeof want);
            assert(pread(fd,row,16,(net ? 0x41adb48 : 0x41a4808)+16*i)==16);
            assert(row[0]==i && row[1]==(unsigned)n+1 && !row[3]);
            assert(pread(fd,got,row[1],row[2])==n+1 && !memcmp(got,want,row[1]));
        }
        close(fd);
    }
    struct dl_phdr_info info={.dlpi_addr=0x10000000,.dlpi_name="/usr/lib/appFw.so",.dlpi_phdr=ph,.dlpi_phnum=6};
    uintptr_t base=0;
    assert(!usb_ap_image(&info,sizeof info,&base) && base==info.dlpi_addr);
    assert(usb_ap_image(&info,sizeof info,&base) && !base); /* duplicate mapping */
    /* A device snapshot can already have the extended Pilot load segment. */
    ph[0].p_memsz=0x3d1392d;
    ph[0].p_filesz=0x3d13cb0;
    assert(usb_ap_image(&info,sizeof info,&base) && !base); /* mixed Pilot header */
    ph[0].p_memsz=ph[0].p_filesz;
    assert(!usb_ap_image(&info,sizeof info,&base) && base==info.dlpi_addr);
    base=0; ph[1].p_memsz--;
    assert(usb_ap_image(&info,sizeof info,&base) && !base);
}
static void test_ap(void)
{
    test_ap_image();
    assert(usbssd_ap_veto());
    usb_ap_reader=ap_fixture_read;
    assert(!usbssd_ap_veto());
    for (ap_fault=1;ap_fault<=5;ap_fault++) assert(!strcmp(usbssd_ap_veto(),"AP USB unknown"));
    ap_fault=0;
    for (int i=0;i<6;i++) {
        unsigned save=ap_values[i]; ap_values[i]=255; assert(usbssd_ap_veto()); ap_values[i]=save;
    }
    ap_values[2]=1; assert(!strcmp(usbssd_ap_veto(),"AP LAN starting"));
    ap_values[2]=2; assert(!strcmp(usbssd_ap_veto(),"AP LAN connecting"));
    ap_values[2]=3; assert(!strcmp(usbssd_ap_veto(),"AP LAN connected"));
    ap_values[2]=0; ap_values[3]=2; assert(!strcmp(usbssd_ap_veto(),"AP tether connecting"));
    ap_values[3]=0; ap_values[1]=0; assert(!strcmp(usbssd_ap_veto(),"AP USB selected"));
    ap_values[0]=0; ap_values[1]=0; assert(!strcmp(usbssd_ap_veto(),"AP USB-LAN active"));
    ap_values[1]=1; assert(!strcmp(usbssd_ap_veto(),"AP tether active"));
    ap_values[0]=1; ap_values[1]=2; ap_values[4]=1;
    assert(!strcmp(usbssd_ap_veto(),"AP LAN stopping")); ap_values[4]=0;
    ap_values[5]=1; assert(!strcmp(usbssd_ap_veto(),"AP tether stopping")); ap_values[5]=0;
    assert(!usbssd_ap_veto());
}

static SsdReply fake_reply;
static int commands;
static int fake_daemon(const SsdRequest *q,SsdReply *r)
{
    *r=fake_reply;
    r->op=q->op;
    if (q->op!=SSD_QUERY) {
        ++commands;
        assert(q->generation==r->generation && q->epoch==r->epoch);
        ++r->generation;
        if (q->op==SSD_ENABLE) r->phase=SSD_WAIT_CC;
        else if (q->op==SSD_SLOT2) r->slot=2;
        else if (q->op==SSD_EJECT) { r->phase=SSD_DRAIN; r->media_online=0; }
        else assert(0);
        fake_reply=*r;
    }
    return 0;
}
static void test_slot_client(void)
{
    PilotUiOption rec=usbssd_options[0],slot=usbssd_options[SLOT_ROW],eject=usbssd_options[EJECT_ROW];
    assert(!strcmp(slot.label,"USB SSD Slot") && !strcmp(eject.label,"USB SSD Eject"));
    rec.on_change(&rec,NULL);
    assert(!strcmp(rec.action_text,"OFF: No SSD daemon"));
    fixture_exchange=fake_daemon;
    fake_reply=(SsdReply){.protocol=SSD_PROTOCOL,.epoch=9,.generation=1,.slot=1};
    slot.on_change(&slot,NULL);
    assert(!strcmp(slot.action_text,"Slot 2") && commands==1);
    ap_values[0]=0; ap_values[1]=0;
    rec.on_change(&rec,NULL);
    assert(!strcmp(rec.action_text,"AP USB-LAN active") && commands==1);
    ap_values[0]=1; ap_values[1]=2; ap_fault=2;
    rec.on_change(&rec,NULL);
    assert(!strcmp(rec.action_text,"AP USB unknown") && commands==1);
    ap_fault=0;
    rec.on_change(&rec,NULL);
    assert(!strcmp(rec.action_text,"Waiting for SSD") && commands==2 && usbssd_slot_reserved());
    slot.on_change(&slot,NULL);
    assert(!strcmp(slot.action_text,"Turn SSD off first") && commands==2);
    fake_reply.phase=SSD_READY; /* unconfirmed READY cannot authorize a write */
    rec.on_change(&rec,NULL);
    assert(!strcmp(rec.action_text,"Check SSD daemon") && commands==2);
    fake_reply.media_online=fake_reply.recording_busy=1;
    fake_reply.disk=(SsdIdentity){1,2,3,4096};
    eject.on_change(&eject,NULL);
    assert(!strcmp(eject.action_text,"Busy") && commands==2);
    fake_reply.recording_busy=0; ap_fault=2; /* AP uncertainty must never block teardown. */
    eject.on_change(&eject,NULL); ap_fault=0;
    assert(!strcmp(eject.action_text,"Ejecting") && commands==3);
    fixture_exchange=NULL;
}

int main(void)
{
    test_ap();
    char tmp[] = "/tmp/pilot-usbssd.XXXXXX";
    int cwd = open(".", O_RDONLY | O_DIRECTORY);
    assert(cwd >= 0 && mkdtemp(tmp) && !chdir(tmp));
    snprintf(g_usbssd_root, sizeof g_usbssd_root, "%s", tmp);

    test_fsys();
    const size_t base=4;
    assert(sizeof usbssd_options / sizeof *usbssd_options == 12);
    for (size_t i=0;i<12;i++) assert(usbssd_options[i].kind==PILOT_UI_OPT_ACTION);
    test_slot_client();
    PilotUiOption *host = &usbssd_options[base+3], *disk = &usbssd_options[base+4];
    /* extcon fixture */
    mkdirs("sys/class/extcon/extcon0");
    put("sys/class/extcon/extcon0/name", "soc:fusb_otg\n");
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=0\n");
    mkdirs("proc/self");

    UsbSsdStatus st;
    char det[128];

    /* extcon role decoding */
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_OFF);
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_ON);
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=1\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_GADGET);
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=1\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_EXTCON_BOTH);
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=0\n");
    put("sys/class/extcon/extcon0/name", "other\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_PROBE_FAIL);
    put("sys/class/extcon/extcon0/name", "soc:fusb_otg\n");

    put("sys/class/extcon/extcon0/state", "USB_HOST=1\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_PROBE_FAIL);
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\nUSB=0\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_PROBE_FAIL);
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\n");
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_ON && !det[0]);
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    mkdirs("sys/class/block");
    linkto("../../devices/nonusb2/block/sdb", "sys/class/block/sdb");
    linkto("../../devices/usb2/2-1/block/sda/sda1", "sys/class/block/sda1");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_NONE);

#define USB "sys/devices/platform/usb2/2-1/2-1.3"
#define IFACE USB "/2-1.3:1.0"
#define DISK IFACE "/host0/target0:0:0/0:0:0:0/block/sdaa"
#define CLASS "sys/class/block/sdaa"
#define MI "proc/self/mountinfo"
#define RW "36 1 8:17 / /mnt/usb rw,relatime - ext4 /dev/sdaa1 rw\n"
    mkdirs(DISK "/device");
    linkto("../../devices/platform/usb2/2-1/2-1.3/2-1.3:1.0/host0/target0:0:0/0:0:0:0/block/sdaa", CLASS);
    put(DISK "/device/vendor", "Sony\n");
    put(DISK "/device/model", "SL-BG1\n");
    put(DISK "/dev", "8:16\n");
    put(DISK "/size", "1953525168\n");
    put(DISK "/ro", "0\n");
    linkto("../../bus/scsi/drivers/sd", DISK "/device/driver");
    linkto("../../bus/usb/drivers/usb-storage", IFACE "/driver");
    put(USB "/speed", "5000\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL); /* missing mountinfo */
    put(MI, "1 2 8:170 / / rw - ext4 /dev/sdaa1 rw\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PRESENT);
    assert(!strcmp(st.disk_name, "sdaa") && !strcmp(st.disk_vendor, "Sony"));
    assert(!strcmp(st.disk_model, "SL-BG1") && st.disk_sectors == 1953525168ULL);
    assert(!strcmp(st.disk_trans, "usb-storage") && !strcmp(st.disk_speed, "5000"));
    put(MI, "36 1 8:16 / /mnt/usb rw - ext4 /dev/sdaa rw\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_MOUNTED);
    mkdirs(DISK "/sdaa1");
    put(DISK "/sdaa1/dev", "8:17\n");
    put(DISK "/sdaa1/partition", "1\n");
    put(DISK "/sdaa1/ro", "0\n");
    linkto("../../bus/usb/drivers/uas", IFACE "/driver");
    put(MI, RW);
    usbssd_sample(&st);
    assert(st.disk_state == USBSSD_DISK_MOUNTED && !strcmp(st.disk_mount, "/mnt/usb"));
    assert(!strcmp(st.disk_trans, "uas") && !st.read_only);
    assert(!strcmp(usbssd_blocker(&st), "VBUS unknown"));
#define FUSB "proc/udm/fusb"
#define HIGH "readouts:\n  vbus[USB_OTG_VBUS_PORT1] =1\nextcon drd=1(host=1)\n"
#define BUS "sys/bus/usb/devices"
    mkdirs("proc/udm");
    /* FX30 6.01 prints a latched sample followed by the controller readout. */
#define LATCH "  internal latch:\n    usb_id=1\n    vbus[USB_OTG_VBUS_PORT0]  =0\n    vbus[USB_OTG_VBUS_PORT1]  =1\n"
    put(FUSB, "USB Controller Driver Ver : 20180626\n" LATCH
              "  readouts:\n    usb_id=1\n    vbus[USB_OTG_VBUS_PORT0]  =0\n"
              "    vbus[USB_OTG_VBUS_PORT1]  =1\nextcon drd=0(host=1)\n");
    assert(usbssd_vbus(NULL) == 1);
    put(FUSB, LATCH);
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, LATCH "readouts:\nvbus[USB_OTG_VBUS_PORT1]=0\n");
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, LATCH LATCH HIGH);
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, LATCH HIGH "vbus[USB_OTG_VBUS_PORT1]=1\n");
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, "  internal latch:\n" HIGH);
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, HIGH HIGH);
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT1]=10\n");
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT1]=1");
    assert(usbssd_vbus(NULL) == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT2]=1\nvbus[USB_OTG_VBUS_PORT1]= 0\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "VBUS low"));
    put(FUSB, HIGH);
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Bus unknown"));
    mkdirs(BUS);
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "No root hub"));
    host->on_change(host, NULL);
    assert(!strcmp(host->action_text, "Host, no hub"));
    assert(!strcmp(disk->action_text, "Mounted RW"));
    linkto("../../../devices/platform/usb2", BUS "/usb2");
    mkdirs(BUS "/2-0:1.0");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Root hubs only"));
    linkto("../../../devices/platform/usb2/2-1", BUS "/2-1");
    linkto("../../../devices/platform/usb2/2-1/2-1.3", BUS "/2-1.3");
    linkto("../../../devices/platform/usb2/2-1/2-1.3/2-1.3:1.0", BUS "/2-1.3:1.0");
    put(IFACE "/bInterfaceClass", "03\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "No storage IF"));
    put(IFACE "/bInterfaceClass", "08\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Mounted elsewhere"));
    mkdirs(DISK "/queue");
    put(DISK "/queue/max_sectors_kb", "1024\n");
    put(DISK "/queue/nr_requests", "0\n");
    usbssd_sample(&st);
    assert(!st.queue_kb);
    put(DISK "/queue/nr_requests", "128\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Mounted elsewhere"));
    put(MI, "36 1 252:130 / /setting rw - vfat /dev/nflasha2 rw\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Volume unverified"));
    fixture_exchange=fake_daemon;
    fake_reply=(SsdReply){.protocol=SSD_PROTOCOL,.epoch=42,.generation=9,.slot=2,
        .phase=SSD_READY,.media_online=1,
        .disk={st.device_ino,st.interface_ino,st.block_ino,st.disk_sectors}};
    usbssd_refresh(NULL,NULL);
    assert(!strcmp(usbssd_options[0].action_text,"ON: Slot 2"));
    ++fake_reply.disk.block;
    usbssd_refresh(NULL,NULL);
    assert(!strcmp(usbssd_options[0].action_text,"Check SSD daemon"));
    fixture_exchange=NULL;
    assert(!usbssd_storage_candidate(&st));
    put(MI, "36 1 8:17 / /mnt/usb rw - fuseblk /dev/sdaa1 rw\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Mounted elsewhere"));
    put(MI, RW);
    test_writer();
    put(DISK "/sdaa1/dev", "8:17\n");
    put(MI, RW);
    usbssd_refresh(NULL, NULL);
    const char *extra[] = {"USB SSD VBUS", "USB SSD Bus", "USB SSD Preflight",
                           "USB Host Status", "USB Disk Status"};
    for (int i = 0; i < 5; ++i) {
        PilotUiOption copy = usbssd_options[base+i];
        assert(copy.kind == PILOT_UI_OPT_ACTION && !strcmp(copy.label, extra[i]));
        copy.action_text = NULL;
        copy.on_change(&copy, NULL);
        assert(copy.action_text && !strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    }
    assert(!strcmp(usbssd_options[base].action_text, "PORT1=1"));
    assert(!strcmp(usbssd_options[base+1].action_text, "Root1 Dev2 MSC1"));
    assert(!strcmp(usbssd_options[base+2].action_text, "ext4 RW Q1024K N128"));
    assert(!strcmp(host->action_text, "Root hub active"));
    assert(!strcmp(disk->action_text, "Mounted RW"));
    put(DISK "/size", "0\n");
    disk->on_change(disk, NULL);
    assert(!strcmp(disk->action_text, "No capacity"));
    assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    put(DISK "/size", "1953525168\n");
    UsbSsdStatus first;
    usbssd_pass(&first);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT1]=0\n");
    usbssd_pass(&st);
    usbssd_reconcile(&first, &st);
    assert(st.changed && !st.disk_name[0] && st.vbus < 0 && !st.bus_ok);
    assert(!strcmp(usbssd_blocker(&st), "Changed; rescan"));
    put(FUSB, HIGH);
    linkto("missing", BUS "/2-7");
    usbssd_sample(&st);
    assert(!st.bus_ok && st.disk_state == USBSSD_DISK_MOUNTED);
    unlink(BUS "/2-7");
    unlink(IFACE "/driver");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Driver unknown"));
    linkto("../../bus/usb/drivers/usb-storage", IFACE "/driver");
    put(USB "/speed", "480x\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Speed unknown"));
    put(USB "/speed", "480\n");
    usbssd_pass(&st);
    usbssd_reconcile(&first, &st);
    assert(st.changed && !st.disk_mount[0]);
    linkto("../../../devices/platform/usb2/2-1", BUS "/2-1.3");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Path mismatch"));
    linkto("../../../devices/platform/usb2/2-1/2-1.3", BUS "/2-1.3");
    put(MI, "36 1 8:17 /sub /mnt/usb rw - ext4 /dev/sdaa1 rw\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Mounted elsewhere"));
    put(MI, "36 1 8:17 / /mnt/usb ro - ext4 /dev/sdaa1 rw\n");
    usbssd_sample(&st);
    assert(st.read_only && !strcmp(usbssd_blocker(&st), "Read-only"));
    put(MI, "36 1 8:17 / /mnt/usb rw - ext4 /dev/sdaa1 ro\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_MOUNTED && st.read_only);
    put(MI, "36 1 8:17 / /mnt/usb rw,ro - ext4 /dev/sdaa1 rw\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(MI, "36 1 8:17 / /mnt/usb rw shared:1 - ext4 /dev/sdaa1 rw,,nosuid\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(MI, "36 1 8:17 / /mnt/usb rw shared:1 - ext4 /dev/sdaa1 rw\n");
    put(DISK "/sdaa1/ro", "1\n");
    disk->on_change(disk, NULL);
    assert(!strcmp(disk->action_text, "Mounted RO"));
    assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    assert(!unlink(DISK "/sdaa1/ro"));
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(DISK "/sdaa1/ro", "0\n");
    put(DISK "/dev", "invalid\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(DISK "/dev", "8:16\n");
    put(MI, RW RW);
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_AMBIGUOUS);
    put(MI, "36 1 8:17 / /mnt/usb rw");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(MI, RW);
    put(DISK "/ro", "1\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_MOUNTED && st.read_only);
    put(DISK "/ro", "0\n");
    put(DISK "/size", "18446744073709551616\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(DISK "/size", "123bad\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_PROBE_FAIL);
    put(DISK "/size", "123\n");
    linkto("../../devices/platform/usb1/1-1/block/sdc", "sys/class/block/sdc");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_AMBIGUOUS && !st.disk_name[0]);
    unlink("sys/class/block/sdc");
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=1\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Gadget"));
    unlink("sys/class/extcon/extcon0/state");
    usbssd_sample(&st);
    assert(st.host_state == USBSSD_HOST_PROBE_FAIL && st.host_error[0]);
    unlink(CLASS);
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_NONE && !st.disk_name[0] && !st.disk_mount[0]);
    host->on_change(host, NULL);
    assert(!strcmp(host->action_text, "extcon state unreadable"));
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\n");
    disk->on_change(disk, NULL);
    assert(!strcmp(disk->action_text, "MSC, no block"));
    assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=0\n");
    host->on_change(host, NULL);
    assert(!strcmp(host->action_text, "Off ?/? ? P1:1"));
    /* E61 report: gadget and no disk. Do not infer VBUS or start a source. */
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=1\n");
    unlink(FUSB);
    usbssd_sample(&st);
    assert(st.host_state == USBSSD_HOST_GADGET && st.disk_state == USBSSD_DISK_NONE && st.vbus < 0);
    assert(!strcmp(usbssd_blocker(&st), "Gadget"));
    mkdirs(UDC);
    /* Confirmed empty FX30 port also reports configured with PORT1 high. */
    put(FUSB, LATCH "readouts:\nvbus[USB_OTG_VBUS_PORT1]=1\n");
    put(STATE, "configured\n");
    usbssd_sample(&st);
    assert(st.vbus == 1 && !strcmp(usbssd_blocker(&st), "No host role"));
    usbssd_refresh(NULL, NULL);
    assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    assert(!strcmp(usbssd_options[3].action_text, "UDC configured"));
    assert(!strcmp(host->action_text, "Dev ?/? ? P1:1"));
    assert(!strcmp(disk->action_text, "No USB disk"));
    put(STATE, "not attached\n");
    UsbSsdStatus other;
    usbssd_pass(&other); usbssd_reconcile(&st, &other);
    assert(other.changed);
    /* Same boot, E61 connected: extcon is unchanged, but the device side
     * disconnected. Neither low PORT1 nor UDC idle proves an empty port. */
#define PM_PARENT "sys/devices/platform/soc/f1080000.usbs"
#define PM_CHILD PM_PARENT "/f10c0000.usb"
    put(FUSB, "internal latch:\nvbus[USB_OTG_VBUS_PORT1]=0\n"
              "readouts:\nvbus[USB_OTG_VBUS_PORT1]=0\nextcon drd=0(host=1)\n");
    mkdirs(PM_PARENT "/power"); mkdirs(PM_CHILD "/power");
    put(PM_PARENT "/power/runtime_status", "suspended\n");
    put(PM_CHILD "/power/runtime_status", "suspended\n");
    usbssd_sample(&st);
    assert(st.host_state == USBSSD_HOST_GADGET && st.udc == UDC_IDLE && !st.vbus);
    usbssd_refresh(NULL, NULL);
    assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    assert(!strcmp(usbssd_options[3].action_text, "UDC idle / PM susp"));
    assert(!strcmp(host->action_text,"Dev S/S ? P1:0"));
    assert(!strcmp(usbssd_options[base+2].action_text,"PM unknown"));
    char report[256];
    assert(!sdb_probe_main(NULL,"",report,sizeof report));
    assert(strstr(report,"parent=?/S") && strstr(report,"block=PM unknown"));
    assert(sdb_probe_main(NULL,"write",report,sizeof report)<0);
    assert(sdb_probe_main(NULL,NULL,report,8)<0);
    put(PM_PARENT "/power/control", "auto\n");
    put(PM_CHILD "/power/control", "on\n");
    usbssd_pass(&other); usbssd_reconcile(&st, &other);
    assert(other.changed && other.vbus==-1);
    usbssd_sample(&st);
    assert(st.parent_control==USB_CTRL_AUTO && st.controller_control==USB_CTRL_ON);
    host->on_change(host,NULL);
    assert(!strcmp(host->action_text,"Dev S/S Mix P1:0"));
    assert(!sdb_probe_main(NULL,NULL,report,sizeof report));
    assert(strstr(report,"parent=auto/S child=on/S") && strstr(report,"block=PM asleep"));
    put(PM_CHILD "/power/control", "on\nauto\n");
    usbssd_sample(&st); assert(st.controller_control==USB_CTRL_UNKNOWN);
    put(PM_CHILD "/power/control", "auto\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "No host role"));
    put(PM_CHILD "/power/runtime_status", "active\n");
    usbssd_pass(&other); usbssd_reconcile(&st, &other);
    assert(other.changed);
    usbssd_refresh(NULL, NULL);
    assert(!strcmp(usbssd_options[3].action_text, "UDC idle / PM mixed"));
    put(PM_CHILD "/power/runtime_status", "suspended\n");
    put(FUSB, LATCH "readouts:\nvbus[USB_OTG_VBUS_PORT1]=1\n");
    host->on_change(host,NULL);
    assert(!strcmp(host->action_text,"Dev S/S Auto P1:1"));
    assert(!strcmp(usbssd_options[base+2].action_text,"PORT1 high"));
    assert(!sdb_probe_main(NULL,NULL,report,sizeof report));
    assert(strstr(report,"block=PORT1 high") && !strstr(report,"READY"));
    /* A live FX30 on external power can have idle UDC and sleeping PM.
     * Refresh the visible menu copy, never reuse an earlier contract. */
    PilotUiOption host_copy=*host;
    fixture_port=(Cache){.valid={0,1},.bus={0,2},.type=6,.power=1,.data=1,.mv=9000,.ma=3000};
    fixture_port_rc=0;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Sink 9000mV 3000mA"));
    assert(!strcmp(usbssd_options[base+2].action_text,"External power"));
    assert(!strcmp(usbssd_options[0].action_text,"OFF: No SSD daemon"));
    fixture_port.data=2;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Power unclear P1:1"));
    fixture_port.data=1;
    fixture_port_rc=-4;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Dev S/S Auto P1:1"));
    fixture_port_rc=0;
    fixture_port.valid[1]=0;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Power unclear P1:1"));
    fixture_port.valid[1]=1;
    fixture_port.power=2;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Power unclear P1:1"));
    fixture_port=(Cache){0};
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"P1 high: no role"));
    assert(!strcmp(usbssd_options[base+2].action_text,"Check USB cable"));
    fixture_port=(Cache){.valid={0,1},.bus={0,2},.type=6,.power=1,.data=1,.mv=9000,.ma=3000};
    put(FUSB,"vbus[USB_OTG_VBUS_PORT1]=0\n");
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Power unclear P1:0"));
    /* FX30: the Host request and mgr96 clear before the Source event. */
    const Cache ps1008={.valid={1,0},.bus={1,0},.type=7,.data=2,.power=2,.mv=5000,.ma=900};
    fixture_port=ps1008;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Source cache P1:0"));
    assert(!strcmp(usbssd_options[base+2].action_text,"Power not cleared"));
    assert(!strcmp(usbssd_options[0].action_text,"OFF: No SSD daemon"));
    fixture_port=(Cache){0};
    fixture_arb.count[0]=1;
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"USB busy P1:0"));
    fixture_arb=(Arbitration){0};
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Dev S/S Auto P1:0"));
    assert(!strcmp(usbssd_options[base+2].action_text,"No port lease"));
    ap_values[4]=1; host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"AP LAN stopping"));
    ap_values[4]=0;
    fixture_port_rc=-2;

    put(PM_PARENT "/power/runtime_status", "active\n");
    put(PM_CHILD "/power/runtime_status", "active\n");
    put(FUSB,"vbus[USB_OTG_VBUS_PORT1]=0\n");
    usbssd_refresh(NULL,NULL);
    assert(!strcmp(host->action_text,"Dev A/A Auto P1:0"));
    put(PM_PARENT "/power/control", "on\n"); put(PM_CHILD "/power/control", "on\n");
    host->on_change(host,NULL);
    assert(!strcmp(host->action_text,"Dev A/A On P1:0"));
    put(PM_PARENT "/power/control", "auto\n"); put(PM_CHILD "/power/control", "auto\n");
    assert(!strcmp(usbssd_options[base+2].action_text,"No host role"));
    assert(!strcmp(usbssd_options[0].action_text,"OFF: No SSD daemon"));
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=0\n");
    usbssd_sample(&st);
    assert(st.parent_pm==USB_PM_ACTIVE && st.controller_control==USB_CTRL_AUTO);
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=1\n");
    /* PS1008 over stock USB-LAN: USB remains asserted while DRD is Host.
     * Never turn that observation into permission to export photos. */
    put("sys/class/extcon/extcon0/state", "USB_HOST=1\nUSB=1\n");
    put(PM_CHILD "/power/control", "on\n");
    put(FUSB,LATCH HIGH);
    usbssd_sample(&st); assert(st.host_state==USBSSD_HOST_PROBE_FAIL); /* UDC still present */
    assert(!unlink(STATE) && !rmdir(UDC));
    usbssd_sample(&st);
    assert(st.host_state==USBSSD_HOST_OBSERVED && !st.changed && st.roots && st.vbus==1);
    assert(!usbssd_storage_candidate(&st));
    host->on_change(host,NULL);
    assert(!strcmp(host->action_text,"Host A/A Auto/On P1:1"));
    assert(!strcmp(usbssd_options[base+2].action_text,"Host in use"));
    assert(!strcmp(usbssd_options[0].action_text,"OFF: No SSD daemon"));
    /* Reconnect the synthetic disk, still on the stock Host path. */
    linkto("../../devices/platform/usb2/2-1/2-1.3/2-1.3:1.0/host0/target0:0:0/0:0:0:0/block/sdaa", CLASS);
    put(DISK "/size", "2000409264\n");
    put(MI, "1 2 8:170 / / rw - ext4 /dev/sdaa1 rw\n");
    put(DISK "/stat", "   4 0 512 0 0 0 0 0 0 0 0\n");
    usbssd_sample(&st);
    assert(usbssd_test_blocks(&st)==SSD_TEST_KERNEL);
    ++st.block_ino; assert(usbssd_test_blocks(&st)!=SSD_TEST_KERNEL); --st.block_ino;
    put(DISK "/stat", "0 0 0 0 0 0 0 0 0 0 0\n");
    assert(usbssd_test_blocks(&st)==SSD_TEST_DISK);
    put(DISK "/stat", "1 0 400 junk\n");
    assert(usbssd_test_blocks(&st)!=SSD_TEST_KERNEL);
    put(DISK "/stat", "4 0 512 0 0 0 0 0 0 0 0\n");
    fixture_port_rc=0;
    fixture_port=ps1008;
    fixture_arb=(Arbitration){.host=2,.used=1,.count={0,0,1}};
    host_copy.on_change(&host_copy,NULL);
    assert(!strcmp(host_copy.action_text,"Source (non-PD)"));
    assert(!strcmp(usbssd_options[base+2].action_text,"Host in use"));
    assert(!strcmp(usbssd_options[0].action_text,"OFF: No SSD daemon"));
    assert(usbssd_test_capture()==SSD_TEST_KERNEL);
    /* Idle click, followed immediately by the captured dual-role state. */
    UsbSsdStatus idle_port={.host_state=USBSSD_HOST_GADGET,.udc=UDC_IDLE,.bus_ok=1,
        .parent_control=USB_CTRL_AUTO,.controller_control=USB_CTRL_AUTO};
    assert(!usbssd_test_click(&idle_port,1,0));
    assert(!strcmp(usbssd_test_click(&idle_port,1,1),"Watch USB 60s"));
    assert(!strcmp(usbssd_test_click(&idle_port,1,1),"Test running"));
    for (int i=0;i<350 && atomic_load(&test_state)==SSD_TEST_RUNNING;i++) usleep(10000);
    assert(atomic_load(&test_state)==SSD_TEST_KERNEL);
    assert(!strcmp(usbssd_test_click(&st,1,0),"Last: Kernel reads"));
    assert(atomic_load(&test_state)==SSD_TEST_IDLE);
    fixture_port.power=1;
    assert(usbssd_test_capture()!=SSD_TEST_KERNEL);
    fixture_port=ps1008;
    assert(!unlink(CLASS)); usbssd_sample(&st);
    assert(usbssd_test_capture()==SSD_TEST_SOURCE);
    for (int i=0;i<10;i++) {
        fixture_port=ps1008;
        fixture_arb=(Arbitration){.host=2,.used=1,.count={0,0,1}};
        switch (i) {
        case 0: fixture_port.data=1; break;
        case 1: fixture_port.power=1; break;
        case 2: fixture_port.valid[0]=0; break;
        case 3: fixture_port.valid[1]=1; break;
        case 4: fixture_arb.used=0; break;
        case 5: fixture_arb.host=0; break;
        case 6: fixture_arb.pending=1; break;
        case 7: fixture_arb.count[1]=1; break;
        case 8: fixture_port.ma=0; break;
        case 9: fixture_port_rc=-4; break;
        }
        host_copy.on_change(&host_copy,NULL);
        assert(!strcmp(host_copy.action_text,"Host A/A Auto/On P1:1"));
        assert(!strcmp(usbssd_options[base+2].action_text,"Host in use"));
    }
    fixture_arb=(Arbitration){0}; fixture_port=(Cache){0}; fixture_port_rc=-2;
    UsbSsdStatus observed=st;
    put(FUSB,HIGH); usbssd_sample(&st); assert(st.host_state==USBSSD_HOST_PROBE_FAIL);
    put(FUSB,LATCH HIGH "extcon drd=1(host=1)\n"); usbssd_sample(&st);
    assert(st.host_state==USBSSD_HOST_PROBE_FAIL);
    put(FUSB,LATCH "readouts:\nvbus[USB_OTG_VBUS_PORT1]=1\nextcon drd=0(host=1)\n");
    usbssd_sample(&st); assert(st.host_state==USBSSD_HOST_PROBE_FAIL);
    put(FUSB,LATCH HIGH); put(PM_CHILD "/power/control", "auto\n");
    usbssd_sample(&st); assert(st.host_state==USBSSD_HOST_PROBE_FAIL);
    put(PM_CHILD "/power/control", "on\n"); put(PM_CHILD "/power/runtime_status", "resuming\n");
    usbssd_sample(&st); assert(st.host_state==USBSSD_HOST_PROBE_FAIL);
    put(PM_CHILD "/power/runtime_status", "active\n");
    UsbSsdStatus bare={0}; usbssd_power_finish(&bare,usbctl_extcon_state(NULL,0));
    assert(bare.host_state==USBSSD_HOST_PROBE_FAIL); /* no bus evidence */
    put("sys/class/extcon/extcon0/state", "USB_HOST=0\nUSB=1\n");
    usbssd_pass(&st); usbssd_reconcile(&observed,&st); assert(st.changed);
    put(PM_CHILD "/power/control", "auto\n"); mkdirs(UDC); put(STATE,"not attached\n");
    UsbSsdTarget denied;
    int local = open("out", O_RDONLY|O_DIRECTORY);
    assert(local >= 0 && !pilot_usbssd_target_v1(local, &denied));
    close(local);
    const char *labels[] = {"USB SSD Record", "USB SSD Status", "USB SSD Disk", "USB SSD Transport"};
    for (int i = 0; i < 4; ++i) {
        assert(!strcmp(usbssd_options[i].label, labels[i]));
        usbssd_options[i].on_change(&usbssd_options[i], NULL);
        assert(!strcmp(usbssd_options[0].action_text, "OFF: No SSD daemon"));
    }
    assert(!fchdir(cwd));
    close(cwd);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf -- %s", tmp);
    assert(system(cmd) == 0);
    puts("usbssd diagnostics, slot client and photo copy: OK");
    return 0;
}
