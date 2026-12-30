#include <pthread.h>
#include "usbssd_lan_window.inc"

/* The worker publishes literals only. UI consumes one final result before
 * another pair of clicks can arm. g_busy is handed off at pthread_create. */
static _Atomic(const char *) lan_progress;
static const char *lan_pending;
static long long lan_confirm=-1;

static const char *lan_run(void)
{
    static const char *const blocked[]={"Need movie standby","Exit USB-LAN","Host busy",
        "Unplug charger","Check USB power","P1 high: unplug","Need idle USB",
        "Unplug USB disk","Need auto PM"};
    LanView v;
    if (!sample(&lan_api,&v)) return "Precheck failed";
    int rc=idle_check(&v);
    if (rc) return rc<=-10 && rc>=-18 ? blocked[-10-rc] : "USB not idle";
    long long start=tick();
    if (start<0) return "No clock";
    LanWindow w={.start=start,.last=start,.entered=-1};
    requests=sectors_read=0; io_error=partition_ok=0;
    atomic_store(&lan_progress,"Start USB-LAN 90s");
    for (;;) {
        int role=usbctl_extcon_state(NULL,0);
        int valid=role==USBSSD_EXTCON_BOTH && sample(&lan_api,&v);
        const char *decision=lan_step(&w,tick(),role,valid?&v:NULL);
        if (decision) {
            if (strcmp(decision,"read")) return decision;
            atomic_store(&lan_progress,"Reading PS1008");
            return lan_result(read_once(&lan_api,&v,w.entered+15000));
        }
        if (w.entered>=0) atomic_store(&lan_progress,"Host: Checking");
        usleep(200000);
    }
}

static void *lan_worker(void *unused)
{
    (void)unused;
    lan_pending=lan_run();
    atomic_store(&lan_progress,NULL);
    atomic_flag_clear(&g_busy);
    return NULL;
}

static const char *lan_click(void)
{
    const char *label=atomic_load(&lan_progress);
    if (label) return label;
    if (atomic_flag_test_and_set(&g_busy)) return "Busy";
    long long now=tick();
    if (lan_pending) {
        label=lan_pending; lan_pending=NULL;
    } else if (now<0 || !lan_api.memory_read || !(lan_api.feature_flags&PILOT_FEATURE_APPFW_MEMORY)) {
        lan_confirm=-1; label="Need AP reader";
    } else if (lan_confirm<0 || now<lan_confirm || now-lan_confirm>8000) {
        lan_confirm=now; label="PS1008 RO? Again";
    } else {
        lan_confirm=-1;
        SsdReply reply={0};
        if (photo_attached() || usbssd_query(&reply)!=-ENOENT) label="Check SSD owner";
        else {
            pthread_attr_t attr;
            pthread_t tid;
            atomic_store(&lan_progress,"Checking USB");
            int err=pthread_attr_init(&attr);
            if (!err) {
                err=pthread_attr_setstacksize(&attr,128*1024);
                if (!err) err=pthread_attr_setdetachstate(&attr,PTHREAD_CREATE_DETACHED);
                if (!err) err=pthread_create(&tid,&attr,lan_worker,NULL);
                pthread_attr_destroy(&attr);
            }
            if (!err) return "Checking USB";
            atomic_store(&lan_progress,NULL);
            label="Test unavailable";
        }
    }
    atomic_flag_clear(&g_busy);
    return label;
}
