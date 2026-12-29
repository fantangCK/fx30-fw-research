#define USBSSD_FIXTURE 1
#include "../usbssd/pilot_usbssd.c"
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

#if PILOT_USBSSD_HOST_LAB
static UsbSsdConfig saved = { USBSSD_CFG_MAGIC, 1, 1, 0, {0} };
static int writes, fail_write, starts, stops, start_rc;
static PilotStatus read_cfg(const PilotFileApi *f, const char *name, void *data,
                            size_t cap, size_t *len)
{
    (void)f;
    assert(!strcmp(name, "usbssd.bin") && cap >= sizeof saved);
    memcpy(data, &saved, sizeof saved);
    *len = sizeof saved;
    return PILOT_STATUS_OK;
}
static PilotStatus write_cfg(const PilotFileApi *f, const char *name, const void *data, size_t len)
{
    (void)f;
    assert(!strcmp(name, "usbssd.bin") && len == sizeof saved);
    ++writes;
    if (fail_write) return PILOT_STATUS_INVALID_ARGUMENT;
    memcpy(&saved, data, len);
    return PILOT_STATUS_OK;
}
#define ROLE "sys/class/extcon/extcon0/state"
#define OFF "USB_HOST=0\nUSB=0\n"
#define ON "USB_HOST=1\nUSB=0\n"
static void *instance(void) { return &saved; }
static int start(void *self, int arg)
{
    assert(self == &saved && !arg);
    ++starts;
    if (!start_rc) put(ROLE, ON);
    return start_rc;
}
static int stop(void *self)
{
    assert(self == &saved);
    ++stops;
    put(ROLE, OFF);
    return 0;
}
static void test_lab(void)
{
    PilotFileApi files = {.struct_size = sizeof files, .read_bytes = read_cfg, .write_bytes = write_cfg};
    PilotApi api = {.file = &files};
    mkdirs("sys/bus/usb/devices");
    usbctl_handle = &saved;
    p_get_instance = instance;
    p_start_host = start;
    p_stop_host = stop;
    usbssd_load_config(&api);
    assert(g_cfg.enabled && !writes && !starts && !stops);
    put(ROLE, "USB_HOST=0\nUSB=1\n");
    assert(usbssd_apply_once() != 0 && !starts);
    put(ROLE, OFF);
    start_rc = -5;
    assert(usbssd_apply_once() == -5 && starts == 1 && !g_owned);
    put(ROLE, ON);
    assert(usbssd_save_config(0) && !saved.enabled && writes == 1);
    assert(usbssd_apply_once() != 0 && !stops); /* stock host */
    fail_write = 1;
    assert(!usbssd_save_config(1) && !g_cfg.enabled);
    fail_write = 0;
    assert(usbssd_save_config(1));
    put(ROLE, OFF);
    start_rc = 0;
    assert(!usbssd_apply_once() && g_owned && starts == 2);
    assert(usbssd_save_config(0));
    linkto("../../devices/usb1/1-1/block/sdc", "sys/class/block/sdc");
    assert(usbssd_apply_once() != 0 && !stops);
    unlink("sys/class/block/sdc");
    assert(!usbssd_apply_once() && !g_owned && stops == 1);
    saved.version++;
    usbssd_load_config(&api);
    assert(!usbssd_save_config(1) && usbssd_apply_once() != 0);
}
#endif

int main(void)
{
    char tmp[] = "/tmp/pilot-usbssd.XXXXXX";
    int cwd = open(".", O_RDONLY | O_DIRECTORY);
    assert(cwd >= 0 && mkdtemp(tmp) && !chdir(tmp));
    snprintf(g_usbssd_root, sizeof g_usbssd_root, "%s", tmp);

    for (size_t i = 0; i < 4; ++i) assert(usbssd_options[i].kind == PILOT_UI_OPT_ACTION);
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
    assert(usbctl_extcon_state(det, sizeof det) == USBSSD_HOST_PROBE_FAIL);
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
    put(FUSB, HIGH HIGH);
    assert(usbssd_vbus() == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT1]=10\n");
    assert(usbssd_vbus() == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT1]=1");
    assert(usbssd_vbus() == -1);
    put(FUSB, "vbus[USB_OTG_VBUS_PORT2]=1\nvbus[USB_OTG_VBUS_PORT1]= 0\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "VBUS low"));
    put(FUSB, HIGH);
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Bus unknown"));
    mkdirs(BUS);
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "No root hub"));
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
    assert(!strcmp(usbssd_blocker(&st), "Queue unknown"));
    mkdirs(DISK "/queue");
    put(DISK "/queue/max_sectors_kb", "1024\n");
    put(DISK "/queue/nr_requests", "0\n");
    usbssd_sample(&st);
    assert(!st.queue_kb);
    put(DISK "/queue/nr_requests", "128\n");
    usbssd_sample(&st);
    assert(!strcmp(usbssd_blocker(&st), "Target unverified"));
    usbssd_refresh(NULL, NULL);
    size_t base = sizeof usbssd_options / sizeof *usbssd_options - 3;
    const char *extra[] = {"USB SSD VBUS", "USB SSD Bus", "USB SSD Preflight"};
    for (int i = 0; i < 3; ++i) {
        PilotUiOption copy = usbssd_options[base+i];
        assert(copy.kind == PILOT_UI_OPT_ACTION && !strcmp(copy.label, extra[i]));
        copy.action_text = NULL;
        copy.on_change(&copy, NULL);
        assert(copy.action_text && !strncmp(usbssd_options[0].action_text, "Blocked", 7));
    }
    assert(!strcmp(usbssd_options[base].action_text, "PORT1=1"));
    assert(!strcmp(usbssd_options[base+1].action_text, "Root1 Dev2 MSC1"));
    assert(!strcmp(usbssd_options[base+2].action_text, "ext4 RW Q1024K N128"));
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
    assert(!strcmp(usbssd_blocker(&st), "Subtree mount"));
    put(MI, "36 1 8:17 / /mnt/usb ro - ext4 /dev/sdaa1 rw\n");
    usbssd_sample(&st);
    assert(st.read_only && !strcmp(usbssd_blocker(&st), "Read-only"));
    put(MI, "36 1 8:17 / /mnt/usb rw - ext4 /dev/sdaa1 ro\n");
    assert(usbssd_probe_disk(&st) == USBSSD_DISK_MOUNTED && st.read_only);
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
    const char *labels[] = {"USB SSD Record", "USB SSD Status", "USB SSD Disk", "USB SSD Transport"};
    for (int i = 0; i < 4; ++i) {
        assert(!strcmp(usbssd_options[i].label, labels[i]));
        usbssd_options[i].on_change(&usbssd_options[i], NULL);
        assert(!strncmp(usbssd_options[0].action_text, "Blocked", 7));
    }
#if PILOT_USBSSD_HOST_LAB
    unlink(BUS "/2-1.3:1.0");
    unlink(BUS "/2-1.3");
    unlink(BUS "/2-1");
    test_lab();
#else
    assert(sizeof usbssd_options / sizeof usbssd_options[0] == 7);
#endif
    assert(!fchdir(cwd));
    close(cwd);
    char cmd[128];
    snprintf(cmd, sizeof cmd, "rm -rf -- %s", tmp);
    assert(system(cmd) == 0);
    puts("usbssd read-only diagnostics: OK");
    return 0;
}
