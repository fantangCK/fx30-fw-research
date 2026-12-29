#define USBSSD_CFG_MAGIC   0x55534253u /* "USBS" */
#define USBSSD_CFG_VERSION 1u

/* Persisted preference (api->file namespace, binary blob). */
typedef struct {
    uint32_t magic;
    uint32_t version;
    uint32_t enabled;      /* nonzero: desired role; never applied at boot */
    uint32_t host_arg;     /* argument forwarded to UsbIfWrapper::StartHost */
    uint32_t reserved[4];
} UsbSsdConfig;

/* USB host control via stock libUsbControl.so UsbIfWrapper FSM.
 * All access is through dlopen/dlsym so the module stays loadable even when
 * the USB subsystem is absent (e.g. QEMU without the camera USB model). */
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* Mangled names (Itanium C++ ABI), verified against FX30 6.01 libUsbControl.so:
 *   UsbIfWrapper::GetInstance()      -> _ZN12UsbIfWrapper11GetInstanceEv
 *   UsbIfWrapper::StartHost(int)     -> _ZN12UsbIfWrapper9StartHostEi
 *   UsbIfWrapper::StopHost()         -> _ZN12UsbIfWrapper8StopHostEv
 * Member functions take `this` as the implicit first argument. */
typedef void *(*UsbIfGetInstanceFn)(void);
typedef int (*UsbIfStartHostFn)(void *self, int arg);
typedef int (*UsbIfStopHostFn)(void *self);

static void *usbctl_handle;
static UsbIfGetInstanceFn p_get_instance;
static UsbIfStartHostFn p_start_host;
static UsbIfStopHostFn p_stop_host;

static int usbctl_load(void)
{
    if (usbctl_handle)
        return p_get_instance && p_start_host && p_stop_host;
    /* RTLD_NOLOAD only: the UsbIfWrapper singleton is only meaningful when
     * the camera's own USB stack already loaded libUsbControl.so. Pulling
     * in a fresh copy would create a second, uninitialized FSM that cannot
     * own VBUS/CC — refuse rather than risk a rogue controller. */
    usbctl_handle = dlopen("libUsbControl.so", RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
    if (!usbctl_handle)
        usbctl_handle = dlopen("/usr/lib/libUsbControl.so",
                               RTLD_NOW | RTLD_LOCAL | RTLD_NOLOAD);
    if (!usbctl_handle)
        return 0;
    p_get_instance = (UsbIfGetInstanceFn)dlsym(usbctl_handle,
        "_ZN12UsbIfWrapper11GetInstanceEv");
    p_start_host = (UsbIfStartHostFn)dlsym(usbctl_handle,
        "_ZN12UsbIfWrapper9StartHostEi");
    p_stop_host = (UsbIfStopHostFn)dlsym(usbctl_handle,
        "_ZN12UsbIfWrapper8StopHostEv");
    return p_get_instance && p_start_host && p_stop_host;
}

/* Returns 0 on success, nonzero on failure. Fills *out with the raw
 * doSyncStartStop return value when available. */
static int usbctl_start_host(int arg, int *out)
{
    *out = -1;
    if (!usbctl_load())
        return -1;
    void *inst = p_get_instance();
    if (!inst)
        return -2;
    int rc = p_start_host(inst, arg);
    *out = rc;
    return rc;
}

static int usbctl_stop_host(int *out)
{
    *out = -1;
    if (!usbctl_load())
        return -1;
    void *inst = p_get_instance();
    if (!inst)
        return -2;
    int rc = p_stop_host(inst);
    *out = rc;
    return rc;
}



#include <pthread.h>
#include <stdatomic.h>
#define SSD_CFG_NAME "usbssd.bin"
_Static_assert(sizeof(UsbSsdConfig) == 32, "v1 config ABI");
static const PilotFileApi *g_file;
static UsbSsdConfig g_cfg;
static int g_valid;
static atomic_int g_owned;
static atomic_flag g_busy = ATOMIC_FLAG_INIT;
static atomic_int g_result;

/* Never replace an unreadable or foreign preference with defaults. */
static int read_preference(UsbSsdConfig *c)
{
    size_t len = 0;
    if (!g_file || g_file->struct_size < sizeof *g_file || !g_file->read_bytes) return 0;
    PilotStatus rc = g_file->read_bytes(g_file, SSD_CFG_NAME, c, sizeof *c, &len);
    if (rc == PILOT_STATUS_NOT_FOUND) {
        *c = (UsbSsdConfig){USBSSD_CFG_MAGIC, USBSSD_CFG_VERSION, 0, 0, {0}};
        return 1;
    }
    return rc == PILOT_STATUS_OK && len == sizeof *c && c->magic == USBSSD_CFG_MAGIC &&
           c->version == USBSSD_CFG_VERSION && c->enabled <= 1 && c->host_arg == 0;
}

static void usbssd_load_config(const PilotApi *api)
{
    g_file = api->file;
    g_valid = read_preference(&g_cfg);
}

static int usbssd_save_config(int enabled)
{
    UsbSsdConfig c, verify;
    if (!g_valid || !g_file->write_bytes || !read_preference(&c) ||
        memcmp(&c, &g_cfg, sizeof c)) return 0;
    c.enabled = !!enabled;
    if (g_file->write_bytes(g_file, SSD_CFG_NAME, &c, sizeof c) != PILOT_STATUS_OK ||
        !read_preference(&verify) || memcmp(&verify, &c, sizeof c)) return 0;
    g_cfg = c;
    return 1;
}

/* A non-storage peripheral must not be disconnected either. Root hubs only. */
static int usbssd_bus_idle(void)
{
    char path[448];
    snprintf(path, sizeof path, "%s/sys/bus/usb/devices", g_usbssd_root);
    DIR *dir = opendir(path);
    if (!dir) return 0;
    struct dirent *e;
    while (errno = 0, (e = readdir(dir))) {
        const char *p = e->d_name;
        if (!strcmp(p, ".") || !strcmp(p, "..")) continue;
        if (!strncmp(p, "usb", 3) && p[3] && !p[3+strspn(p+3, "0123456789")]) continue;
        size_t n = strspn(p, "0123456789");
        if (n && !strcmp(p+n, "-0:1.0")) continue;
        closedir(dir);
        return 0;
    }
    int ok = !errno;
    closedir(dir);
    return ok;
}

enum { LAB_CONFIG = -1001, LAB_ROLE = -1002, LAB_BUSY = -1003, LAB_VERIFY = -1004 };
static int usbssd_apply_once(void)
{
    UsbSsdConfig current;
    if (!g_valid || !read_preference(&current) || memcmp(&current, &g_cfg, sizeof current))
        return LAB_CONFIG;
    UsbSsdStatus s;
    usbssd_sample(&s);
    int want = g_cfg.enabled;
    if (s.host_state != USBSSD_HOST_ON) g_owned = 0;
    if (want ? s.host_state != USBSSD_HOST_OFF : (s.host_state != USBSSD_HOST_ON || !g_owned))
        return LAB_ROLE;
    if (s.disk_state != USBSSD_DISK_NONE || !s.bus_ok || s.devices || !usbssd_bus_idle())
        return LAB_BUSY;
    if (usbctl_extcon_state(NULL, 0) != s.host_state) {
        g_owned = 0;
        return LAB_ROLE;
    }
    int raw;
    int rc = want ? usbctl_start_host((int)g_cfg.host_arg, &raw) : usbctl_stop_host(&raw);
    g_owned = 0;
    if (rc) return rc;
    if (usbctl_extcon_state(NULL, 0) != (want ? USBSSD_HOST_ON : USBSSD_HOST_OFF))
        return LAB_VERIFY;
    g_owned = want;
    return 0;
}

/* One explicit request, no retries, no gadget escalation, no replay. */
static void *usbssd_thread_main(void *unused)
{
    (void)unused;
    atomic_store(&g_result, usbssd_apply_once());
    atomic_flag_clear(&g_busy);
    return NULL;
}

static void usbssd_host_toggle(PilotUiOption *o, void *unused)
{
    (void)unused;
    if (atomic_flag_test_and_set(&g_busy)) { o->value = !o->value; return; }
    if (!usbssd_save_config(o->value)) {
        o->value = g_cfg.enabled == 1;
        atomic_store(&g_result, LAB_CONFIG);
    } else atomic_store(&g_result, 0);
    atomic_flag_clear(&g_busy);
}

static void usbssd_apply(PilotUiOption *o, void *unused)
{
    (void)unused;
    if (atomic_flag_test_and_set(&g_busy)) return;
    pthread_t th;
    int rc = pthread_create(&th, NULL, usbssd_thread_main, NULL);
    if (rc) {
        atomic_store(&g_result, rc);
        atomic_flag_clear(&g_busy);
        o->action_text = "Worker failed";
    } else {
        pthread_detach(th);
        o->action_text = "See Status";
    }
}
