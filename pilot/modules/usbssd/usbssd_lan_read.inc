/* FX30 6.01: single-shot, read-only PS1008 window. Shared by the optional
 * on-camera diagnostic build and the standalone SDB MOD. Neither starts LAN.
 * One worker per module; do not run both diagnostics together. */
#pragma once
#include "../precapture/movie_input.h"
#include "usbssd_host_storage.inc"
#include <time.h>
#include <sys/syscall.h>
#include <sys/stat.h>

static atomic_int stop;
static long long tick(void)
{
    struct timespec t;
    return clock_gettime(CLOCK_BOOTTIME,&t) ? -1 : (long long)t.tv_sec*1000+t.tv_nsec/1000000;
}

typedef struct {
    UsbApState ap;
    UsbSsdStatus usb;
    Cache port;
    Arbitration arb;
    HostStorageView storage;
    int stby,geometry,quiet;
} LanView;

static int quiet_stat(const char *line)
{
    uint64_t v[17]={0}; unsigned n=0;
    while (*line) {
        line+=strspn(line," \t");
        if (!*line) break;
        size_t len=strcspn(line," \t"); char word[24];
        if (n==17 || len>=sizeof word) return 0;
        memcpy(word,line,len); word[len]=0;
        if (!decimal(word,&v[n++])) return 0;
        line+=len;
    }
    return (n==11 || n==15 || n==17) && v[0] && v[2] && !v[4] && !v[6] && !v[8] && !v[11] && !v[13];
}

/* SCSI model/vendor fields can be padded with ASCII spaces. */
static int scsi_equal(const char *s,const char *expected)
{
    size_t n=strlen(expected);
    return !strncmp(s,expected,n) && !s[n+strspn(s+n," ")];
}

static int ps1008_disk(const UsbSsdStatus *s)
{
    return !(s->disk_state!=USBSSD_DISK_PRESENT || !s->path_ok || s->devices!=1 || s->storage_if!=1 ||
        !s->block_ino || !s->device_ino || !s->interface_ino || strcmp(s->disk_name,"sda") ||
        strcmp(s->interface,"2-1:1.0") || strcmp(s->disk_trans,"usb-storage") ||
        !scsi_equal(s->disk_vendor,"Fanxiang") || !scsi_equal(s->disk_model,"PS1008") ||
        s->disk_sectors!=2000409264);
}

static const char *lan_gate(const LanView *v)
{
    const UsbSsdStatus *s=&v->usb;
    const Cache *p=&v->port; const Arbitration *x=&v->arb;
    const uint32_t *a=v->ap.value;
    if (!v->stby) return "rec_unknown_or_busy";
    if (s->changed || s->host_state!=USBSSD_HOST_OBSERVED || s->vbus!=1 || !s->bus_ok ||
        !s->roots || !usbssd_ps1008_power(p)) return "no_source";
    if (usbssd_arb_busy(p,x) || x->host!=2 || x->used!=1 || x->count[2]!=1) return "arb_busy";
    /* On the measured stock "connection failed" screen the AP tuple is
     * 0/0/0/0/0/0 while Host/Source remain active.  This is the LAN
     * resource window, not proof of a network link.  Reject any live,
     * stopping, malformed or tether tuple; accept only the observed idle
     * network tuple so media validation is not coupled to link success. */
    if (a[0] || a[1] || a[2] || a[3] || a[4] || a[5]) return "not_lan";
    if (!ps1008_disk(s) || !v->geometry) return "no_ps1008";
    if (v->storage.state==HS_BUSY) return "native_busy";
    if (v->storage.state!=HS_ABSENT && v->storage.state!=HS_EMPTY) return "native_unknown";
    if (s->fsys_letter || s->raw_veto || !v->quiet) return "disk_busy";
    return "ready";
}

/* A deadline bounds issuing further requests, not a blocked kernel I/O. */
static long long deadline;
static unsigned requests, sectors_read;
static int io_error,partition_ok;
#ifdef USB_LAN_FIXTURE
static int fixture_role;
#endif
static int host_present(void)
{
#ifdef USB_LAN_FIXTURE
    return fixture_role==USBSSD_EXTCON_BOTH;
#else
    return usbctl_extcon_state(NULL,0)==USBSSD_EXTCON_BOTH;
#endif
}
static inline ssize_t limited_read(int fd,void *p,size_t len,off_t off)
{
    long long now=tick();
    if (len!=512 || off<0 || off%512 || requests>=224 || now<0 || now>=deadline ||
        atomic_load(&stop) || !host_present()) {
        io_error=errno=ECANCELED; return -1;
    }
    ++requests;
    ssize_t n=pread(fd,p,len,off);
    if (n!=512) {
        if (n>=0 || errno!=EINTR) io_error=n<0?errno:EIO;
        return n;
    }
    ++sectors_read;
    if (!off && ((unsigned char *)p)[450]!=0xee) { errno=EINVAL; return -1; }
    return n;
}
#define USBSSD_EXFAT_PREAD limited_read
#include "usbssd_exfat.h"
#undef USBSSD_EXFAT_PREAD
static int metadata_ok(int fd,uint64_t total,uint64_t length)
{
    UsbSsdVolume vol;
    return usbssd_exfat_checked(fd,total,&vol,32768,length,&partition_ok);
}

static int exact(const char *base,const char *leaf,const char *expected)
{
    char line[64];
    return attribute(base,leaf,line,sizeof line) && !strcmp(line,expected);
}

static int geometry(void)
{
    const char *disk="/sys/class/block/sda",*dev="/sys/bus/usb/devices/2-1";
    return exact(dev,"idVendor","152d") && exact(dev,"idProduct","0583") &&
           exact(disk,"device/rev","0214") && exact(disk,"dev","8:0") &&
           exact(disk,"queue/logical_block_size","512") &&
           exact(disk,"sda1/dev","8:1") && exact(disk,"sda1/start","34") &&
           exact(disk,"sda1/size","32734") && exact(disk,"sda2/dev","8:2") &&
           exact(disk,"sda2/start","32768") && exact(disk,"sda2/size","2000375808") &&
           !sysfs_inode("/sys/class/block/sda3");
}

static void lan_scan(UsbSsdStatus *s)
{
    int h=usbctl_extcon_state(NULL,0);
    usbssd_probe_disk(s);
    s->bus_ok=usbssd_bus(s);
    usbssd_power_finish(s,h);
}

static int sample(const PilotApi *api,LanView *v)
{
    memset(v,0,sizeof *v);
    uintptr_t base=0; dl_iterate_phdr(usb_ap_image,&base);
    UsbSsdStatus first; UsbApState ap;
    if (!base || !usbssd_ap_sample(api->memory_read,&ap)) return 0;
    lan_scan(&first);
    if (usbssd_port_read(&v->port,&v->arb)) return 0;
    v->stby=fx_movie_input_read(api,base,NULL)==FX_MOVIE_STANDBY;
    if (first.disk_state==USBSSD_DISK_PRESENT && !strcmp(first.disk_name,"sda")) {
        storage_view(&v->storage);
        v->geometry=geometry();
        char line[512];
        v->quiet=attribute("/sys/class/block/sda","stat",line,sizeof line) && quiet_stat(line);
    }
    lan_scan(&v->usb); usbssd_reconcile(&first,&v->usb);
    if (v->usb.changed || !usbssd_ap_sample(api->memory_read,&v->ap) || memcmp(&v->ap,&ap,sizeof ap)) return 0;
    return 1;
}

static int idle_check(const LanView *v)
{
    const UsbSsdStatus *s=&v->usb;
    if (!v->stby) return -10;
    if (usbssd_ap_block(&v->ap)) return -11;
    if (usbssd_arb_busy(&v->port,&v->arb) || v->arb.used || v->arb.host || v->arb.count[2]) return -12;
    if (usbssd_sink_cache(&v->port)) return -13;
    if (!usbssd_power_cache_clear(&v->port)) return -14;
    if (s->vbus==1) return -15;
    if (s->changed || s->host_state!=USBSSD_HOST_GADGET || s->udc!=UDC_IDLE || s->vbus) return -16;
    if (!s->bus_ok || s->roots || s->devices || s->disk_state!=USBSSD_DISK_NONE) return -17;
    if (s->parent_control!=USB_CTRL_AUTO || s->controller_control!=USB_CTRL_AUTO) return -18;
    return 0;
}

static int same_disk(const PilotApi *api,const LanView *before)
{
    LanView end;
    return sample(api,&end) && !strcmp(lan_gate(&end),"ready") &&
           !memcmp(before,&end,sizeof end) && !atomic_load(&stop);
}

static int node_stat(int fd,struct stat *st)
{
    /* Linux dev_t 8:0, whole disk only. No aliases or partition fallback. */
    return fd>=0 && !syscall(SYS_fstat,fd,st) && S_ISBLK(st->st_mode) && st->st_rdev==0x800;
}

static int no_owner(void)
{
    struct stat st;
    return syscall(SYS_newfstatat,AT_FDCWD,SSD_ENDPOINT,&st,AT_SYMLINK_NOFOLLOW)<0 &&
           errno==ENOENT && !usbssd_raw_node("sda");
}

static const char *read_once(const PilotApi *api,const LanView *v,long long window_end)
{
    if (strcmp(lan_gate(v),"ready") || !same_disk(api,v)) return "veto";
    if (!no_owner()) return "owner_veto";
    long long now=tick();
    if (now<0 || now>=window_end) return "expired";
    int pin=open("/dev/sda",O_PATH|O_NOFOLLOW|O_CLOEXEC);
    struct stat a,b;
    if (pin<0) { io_error=errno; return "no_node"; }
    if (!node_stat(pin,&a)) { close(pin); return "bad_node"; }
    char path[64]; snprintf(path,sizeof path,"/proc/self/fd/%d",pin);
    int fd=open(path,O_RDONLY|O_EXCL|O_NONBLOCK|O_CLOEXEC);
    if (fd<0) io_error=errno;
    int match=node_stat(fd,&b) && a.st_dev==b.st_dev && a.st_ino==b.st_ino;
    close(pin);
    if (fd<0) return "open_denied";
    const char *result="changed";
    if (match && same_disk(api,v)) {
        long long start=tick(); deadline=start+2000;
        if (deadline>window_end) deadline=window_end;
        int ok=start>=now && start<deadline && metadata_ok(fd,v->usb.disk_sectors,2000375808);
        long long finish=tick();
        if (start>=now && finish>=start && finish<deadline && same_disk(api,v))
            result=ok?"exfat_ok":partition_ok?"gpt_only":"read_rejected";
    }
    if (close(fd) || !no_owner() || !same_disk(api,v)) return "changed";
    return result;
}
