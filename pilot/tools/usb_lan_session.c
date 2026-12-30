/* FX30 6.01 temporary SDB MOD, not a startup module or a LAN client.
 * Stock UI owns every role and power transition. trial/observe never open
 * a disk. ps1008-ro is an explicit single read of metadata, not a lease. */
#define _GNU_SOURCE
#include "../modules/sdb-fx30/sdb_debug_mod.h"
#include "../modules/usbssd/usbssd_port_cache.inc"
#include "../modules/usbssd/usbssd_ap.inc"
#include "../modules/usbssd/usbssd_power.inc"
#include "../modules/usbssd/usbssd_usb.inc"
#include "../modules/usbssd/usbssd_fsys.inc"
#include "../modules/usbssd/usbssd_storage.inc"
#include "../modules/usbssd/usbssd_proto.h"
#include <sys/syscall.h>
#include <sys/stat.h>
#include <stdatomic.h>
#include <pthread.h>
#include <time.h>

#include "../modules/usbssd/usbssd_lan_read.inc"
static atomic_int done,published;

#define EXPORTED __attribute__((visibility("default")))
enum { MAX_ROWS=32 };
static char rows[MAX_ROWS][320];
static pthread_t thread;
static int started,trial,read_enabled;
static const PilotApi *sdk;

/* Only publish complete rows. No raw sectors, serials, paths or names. */
static void report(const LanView *v,const char *result)
{
    int i=atomic_load(&published);
    if (i>=MAX_ROWS) return;
    const UsbSsdStatus *s=&v->usb;
    const uint32_t *a=v->ap.value;
    int n=snprintf(rows[i],sizeof rows[i],"%lld ap=%u/%u/%u/%u/%u/%u stby=%d host=%u mgr=%u "
        "P1=%d PM=%c%c type=%u data=%u power=%u mv=%u ma=%u disk=%d geo=%d quiet=%d fsys=%d "
        "hs=%d gate=%s read=%s sectors=%u req=%u err=%d\n",tick(),a[0],a[1],a[2],a[3],a[4],a[5],v->stby,v->arb.host,
        v->arb.used,s->vbus,usbssd_pm_letter(s->parent_pm),usbssd_pm_letter(s->controller_pm),
        v->port.type,v->port.data,v->port.power,v->port.mv,v->port.ma,s->disk_state,v->geometry,
        v->quiet,!!s->fsys_letter,v->storage.state,lan_gate(v),result,sectors_read,requests,io_error);
    if (n>0 && (size_t)n<sizeof rows[i]) atomic_store(&published,i+1);
}

/* Preserve the cause of an unattempted read even if teardown subsequently
 * loses samples or removes the disk. An expired window cannot rearm. */
static const char *window_status(const char *result,long long age,int exiting)
{
    if (strcmp(result,"armed")) return result;
    if (exiting) return "host_exit";
    return age>15000 ? "expired" : result;
}

static void *watch(void *unused)
{
    (void)unused;
    long long start=tick(),entered=-1,settled=-1,exit_at=-1;
    LanView prev={0}; int have=0;
    uint64_t block=0,device=0,interface=0;
    const char *result=read_enabled?"armed":"off";
    /* Poll only extcon until the user starts stock LAN. Capture one window,
     * even if Wi-Fi is suspended; never carry a pending read across replug. */
    for (int i=0;i<2400 && !atomic_load(&stop);i++) {
        long long now=tick();
        if (start<0 || now<start || now-start>=(trial?1800:480000) ||
            (entered>=0 && now-entered>=90000) || (exit_at>=0 && now-exit_at>9000)) break;
        int role=usbctl_extcon_state(NULL,0);
        if (role==USBSSD_EXTCON_BOTH) {
            if (trial || exit_at>=0) break;
            if (entered<0) entered=now;
        } else if (entered>=0 && exit_at<0) exit_at=now;
        else if (entered<0 && role!=USBSSD_HOST_GADGET) break;
        if (entered>=0 || !i || (trial && i==4)) {
            const char *prior=result;
            if (entered>=0) result=window_status(result,now-entered,exit_at>=0);
            LanView v;
            if (sample(sdk,&v)) {
                if (block && (block!=v.usb.block_ino || device!=v.usb.device_ino ||
                              interface!=v.usb.interface_ino) && !strcmp(result,"armed"))
                    result="disk_changed";
                if (!block && v.usb.block_ino) {
                    block=v.usb.block_ino; device=v.usb.device_ino; interface=v.usb.interface_ino;
                }
                int same=have && !memcmp(&prev,&v,sizeof v);
                if (!same) settled=now;
                if (!same || trial || prior!=result) report(&v,result);
                if (!v.stby || atomic_load(&published)>=MAX_ROWS-2) break;
                if (read_enabled && !strcmp(result,"armed") && same && entered>=0 && exit_at<0 &&
                    now-entered>=5000 && now-entered<=15000 && now-settled>=1000 &&
                    !strcmp(lan_gate(&v),"ready")) {
                    result=read_once(sdk,&v,entered+15000);
                    report(&v,result);
                }
                if (exit_at>=0 && !idle_check(&v) && v.usb.parent_pm==USB_PM_SUSPENDED &&
                    v.usb.controller_pm==USB_PM_SUSPENDED) break;
                prev=v; have=1;
            } else {
                if (block && !strcmp(result,"armed")) result="sample_lost";
                have=0; settled=-1;
            }
        }
        usleep(200000);
    }
    atomic_store(&done,1);
    return NULL;
}

EXPORTED int sdb_mod_init(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    if (started || !api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api ||
        !api->memory_read || !arg || !out || cap<32 ||
        (strcmp(arg,"trial") && strcmp(arg,"observe") && strcmp(arg,"ps1008-ro"))) return -1;
    LanView v;
    if (!sample(api,&v)) return -2;
    int veto=idle_check(&v);
    if (veto) return veto;
    trial=!strcmp(arg,"trial"); read_enabled=!strcmp(arg,"ps1008-ro"); sdk=api;
    atomic_store(&stop,0); atomic_store(&done,0); atomic_store(&published,0);
    requests=sectors_read=0; io_error=partition_ok=0;
    pthread_attr_t attr;
    if (pthread_attr_init(&attr)) return -3;
    int rc=pthread_attr_setstacksize(&attr,128*1024);
    if (!rc) rc=pthread_create(&thread,&attr,watch,NULL);
    pthread_attr_destroy(&attr);
    if (rc) return -4;
    started=1;
    snprintf(out,cap,"%s started",arg);
    return 0;
}

EXPORTED int sdb_mod_call(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    if (!started || api!=sdk || !arg || strcmp(arg,"read") || !out || !cap) return -1;
    int finished=atomic_load(&done),count=atomic_load(&published);
    int n=snprintf(out,cap,"lan done=%d rows=%d\n",finished,count);
    if (n<0 || (size_t)n>=cap) return -2;
    size_t pos=n;
    for (int i=0;i<count;i++) {
        size_t len=strlen(rows[i]);
        if (len>=cap-pos) return -2;
        memcpy(out+pos,rows[i],len+1); pos+=len;
    }
    return 0;
}

EXPORTED int sdb_mod_deinit(const PilotApi *api,char *out,size_t cap)
{
    (void)api;
    if (started) {
        atomic_store(&stop,1);
        if (pthread_join(thread,NULL)) return -1;
        started=0; sdk=NULL;
    }
    if (out && cap) snprintf(out,cap,"stopped");
    return 0;
}
