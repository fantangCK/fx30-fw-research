/* Explicit on-camera diagnostic. This never asks for a role, opens a block
 * node, mounts storage or grants a recording lease. The UI owns all labels. */
#include <pthread.h>
#include <time.h>

enum UsbSsdTest {
    SSD_TEST_IDLE, SSD_TEST_RUNNING, SSD_TEST_NO_HOST, SSD_TEST_UNVERIFIED,
    SSD_TEST_SOURCE, SSD_TEST_DISK, SSD_TEST_KERNEL, SSD_TEST_CHANGED,
    SSD_TEST_BUSY, SSD_TEST_NO_FILE, SSD_TEST_BAD_FILE, SSD_TEST_FILE
};
static atomic_int test_state;
static UsbSsdStatus test_target; /* published by pthread_create, immutable until result */

/* Native partition scanning can complete reads without a POSIX mount.
 * These are cumulative block counters, NOT a file or exFAT test. */
static int usbssd_test_blocks(const UsbSsdStatus *s)
{
    if (s->changed || s->vbus!=1 || s->host_state!=USBSSD_HOST_OBSERVED || !s->bus_ok ||
        !s->roots || !s->devices || s->storage_if!=1 || !s->path_ok || !s->device_ino ||
        !s->interface_ino || !s->block_ino || !s->disk_trans[0] || !s->disk_sectors ||
        (s->disk_state!=USBSSD_DISK_PRESENT && s->disk_state!=USBSSD_DISK_MOUNTED))
        return SSD_TEST_SOURCE;
    char path[512],line[512];
    snprintf(path,sizeof path,"%s/sys/class/block/%s",g_usbssd_root,s->disk_name);
    if (sysfs_inode(path)!=s->block_ino) return SSD_TEST_CHANGED;
    if (!attribute(path,"stat",line,sizeof line)) return SSD_TEST_DISK;
    if (sysfs_inode(path)!=s->block_ino) return SSD_TEST_CHANGED;
    uint64_t v[17]; unsigned n=0;
    char *next=line,*part;
    while ((part=strsep(&next," \t"))) {
        if (!*part) continue;
        if (n>=17 || !decimal(part,&v[n])) return SSD_TEST_DISK;
        ++n;
    }
    return (n==11 || n==15 || n==17) && v[0] && v[2] ? SSD_TEST_KERNEL : SSD_TEST_DISK;
}

static int usbssd_test_capture(void)
{
    UsbSsdStatus s,end;
    Cache a={0}; Arbitration x={0};
    usbssd_pass(&s);
    if (s.changed || s.host_state!=USBSSD_HOST_OBSERVED || usbssd_port_read(&a,&x) ||
        !usbssd_ps1008_power(&a) || usbssd_arb_busy(&a,&x) || x.host!=2 ||
        x.used!=1 || x.count[2]!=1) return SSD_TEST_UNVERIFIED;
    int result=usbssd_test_blocks(&s);
    usbssd_pass(&end);
    usbssd_reconcile(&s,&end);
    return end.changed ? SSD_TEST_CHANGED : result;
}

static int usbssd_test_mount(const UsbSsdStatus *s)
{
    return !s->changed && s->host_state==USBSSD_HOST_ON && s->vbus==1 &&
           usbssd_host_udc_ok(s->udc) && s->bus_ok && s->roots && s->devices==1 && !s->raw_veto &&
           s->storage_if==1 && s->path_ok && s->interface_ino && s->device_ino &&
           s->block_ino && s->disk_sectors && s->disk_trans[0] && s->disk_speed[0] &&
           s->disk_state==USBSSD_DISK_MOUNTED && !s->subtree && !s->fsys_letter &&
           s->mount_id && s->mount_dev[0] && s->disk_mount[0]=='/' && s->disk_mount[1] &&
           !strchr(s->disk_mount,'\\') && usbssd_fs_magic(s->fs);
}

/* Only a pre-existing, unambiguous Linux exFAT/ext4 mount. Pin the marker
 * with O_PATH first so even a FIFO, symlink or device cannot be read. */
static int usbssd_marker_read(const UsbSsdStatus *s)
{
    SsdReply service;
    if (!usbssd_test_mount(s) || usbssd_ap_veto() || usbssd_raw_node(s->disk_name) ||
        usbssd_query(&service)!=-ENOENT) return SSD_TEST_BUSY;
    int rc=SSD_TEST_CHANGED, file=-1, pin=-1;
    char path[640], dev[32];
    snprintf(path,sizeof path,"%s%s",g_usbssd_root,s->disk_mount);
    int dir=open(path,O_RDONLY|O_CLOEXEC|O_DIRECTORY|O_NOFOLLOW|O_NONBLOCK);
    if (dir<0) return rc;
    struct stat st,ref; struct statfs fs;
    if (fd_mount_id(dir)!=s->mount_id || syscall(SYS_fstat,dir,&st) || !S_ISDIR(st.st_mode) ||
        USBSSD_FSTATFS(dir,&fs) || fs.f_type!=usbssd_fs_magic(s->fs) || !fs.f_blocks) goto done;
    snprintf(dev,sizeof dev,"%u:%u",major(st.st_dev),minor(st.st_dev));
    if (strcmp(dev,s->mount_dev)) goto done;
    pin=openat(dir,"PILOTRD.BIN",O_PATH|O_NOFOLLOW|O_CLOEXEC);
    if (pin<0) { rc=errno==ENOENT ? SSD_TEST_NO_FILE : SSD_TEST_BAD_FILE; goto done; }
    rc=SSD_TEST_BAD_FILE;
    if (syscall(SYS_fstat,pin,&ref) || ref.st_dev!=st.st_dev || !S_ISREG(ref.st_mode) ||
        ref.st_nlink!=1 || ref.st_size!=4096 || fd_mount_id(pin)!=s->mount_id) goto done;
    snprintf(path,sizeof path,"/proc/self/fd/%d",pin);
    file=open(path,O_RDONLY|O_NOATIME|O_NONBLOCK|O_CLOEXEC);
    if (file<0 || syscall(SYS_fstat,file,&st) || st.st_dev!=ref.st_dev || st.st_ino!=ref.st_ino ||
        fd_mount_id(file)!=s->mount_id || st.st_size!=4096) goto done;
    unsigned char data[4096];
    if (pread(file,data,sizeof data,0)!=sizeof data) goto done;
    for (unsigned i=0;i<sizeof data;i++) if (data[i]!=(unsigned char)(i*17+31)) goto done;
    if (syscall(SYS_fstat,file,&st) || st.st_size!=4096 || st.st_nlink!=1 ||
        st.st_mtim.tv_sec!=ref.st_mtim.tv_sec || st.st_mtim.tv_nsec!=ref.st_mtim.tv_nsec) goto done;
    UsbSsdStatus end;
    usbssd_sample(&end);
    rc=memcmp(s,&end,sizeof end) || usbssd_ap_veto() || usbssd_raw_node(s->disk_name) ||
       usbssd_query(&service)!=-ENOENT ? SSD_TEST_CHANGED : SSD_TEST_FILE;
done:
    if (file>=0) close(file);
    if (pin>=0) close(pin);
    close(dir);
    return rc;
}

static long long usbssd_test_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_BOOTTIME,&ts)) return -1;
    return (long long)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

/* Observe exactly one stock Host window. No recorder callbacks, Sony
 * commands, hotplug actions, or filesystem I/O on this path. */
static int usbssd_watch(void)
{
    long long begin=usbssd_test_ms(),entered=-1;
    int result=SSD_TEST_NO_HOST;
    for (int i=0;i<240;i++) {
        long long now=usbssd_test_ms();
        if (begin<0 || now<begin) return SSD_TEST_UNVERIFIED;
        if (now-begin>=60000 || (entered>=0 && now-entered>=10000)) break;
        int h=usbctl_extcon_state(NULL,0);
        if (h==USBSSD_EXTCON_BOTH || h==USBSSD_HOST_ON) {
            if (entered<0) entered=now;
            /* Allow enumeration before the expensive cache and USB samples. */
            if (now-entered>=500 && i%4==0) {
                int v=usbssd_test_capture();
                if (v==SSD_TEST_KERNEL) return v;
                if (v==SSD_TEST_CHANGED) return v;
                if (v>result) result=v;
            }
        } else if (h==USBSSD_HOST_PROBE_FAIL) return SSD_TEST_UNVERIFIED;
        else if (entered>=0) break;
        usleep(250000);
    }
    return entered>=0 && result==SSD_TEST_NO_HOST ? SSD_TEST_UNVERIFIED : result;
}

static void *usbssd_test_worker(void *unused)
{
    (void)unused;
    int result=SSD_TEST_BUSY;
    if (test_target.disk_state!=USBSSD_DISK_MOUNTED) result=usbssd_watch();
    else { /* caller transferred the diagnostic lock to this worker */
        UsbSsdStatus current;
        usbssd_sample(&current);
        if (memcmp(&current,&test_target,sizeof current)) result=SSD_TEST_CHANGED;
        else if (!photo_attached()) result=usbssd_marker_read(&current);
        atomic_store(&test_state,result);
        atomic_flag_clear(&g_busy);
        return NULL;
    }
    atomic_store(&test_state,result);
    return NULL;
}

static const char *usbssd_test_click(const UsbSsdStatus *s,int absent,int clear)
{
    static const char *const text[]={
        "Test 60s", "Test running", "Last: No Host", "Last: Unverified",
        "Last: Source only", "Last: Disk seen", "Last: Kernel reads",
        "Changed; retest", "Test busy", "Need PILOTRD.BIN", "File read failed", "Last: File OK 4096 B"
    };
    if (atomic_load(&test_state)==SSD_TEST_RUNNING) return "Test running";
    if (atomic_flag_test_and_set(&g_busy)) return "Busy";
    int state=atomic_load(&test_state);
    const char *label=NULL;
    if (state!=SSD_TEST_IDLE) {
        label=text[state];
        if (state!=SSD_TEST_RUNNING) atomic_store(&test_state,SSD_TEST_IDLE);
    } else if (absent && !photo_attached() && (usbssd_test_mount(s) ||
        (clear && !s->changed && s->host_state==USBSSD_HOST_GADGET && s->udc==UDC_IDLE &&
         s->vbus==0 && s->bus_ok && !s->roots && !s->devices && !s->storage_if &&
         s->disk_state==USBSSD_DISK_NONE && s->parent_control==USB_CTRL_AUTO &&
         s->controller_control==USB_CTRL_AUTO))) {
        memcpy(&test_target,s,sizeof test_target);
        atomic_store(&test_state,SSD_TEST_RUNNING);
        pthread_attr_t attr;
        pthread_t tid;
        int err=pthread_attr_init(&attr);
        if (!err) {
            err=pthread_attr_setstacksize(&attr,128*1024);
            if (!err) err=pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
            if (!err) err=pthread_create(&tid,&attr,usbssd_test_worker,NULL);
            pthread_attr_destroy(&attr);
        }
        if (err) atomic_store(&test_state,SSD_TEST_IDLE);
        if (!err && s->disk_state==USBSSD_DISK_MOUNTED) return "Reading test file";
        label=err ? "Test unavailable" : "Watch USB 60s";
    }
    atomic_flag_clear(&g_busy);
    return label;
}
