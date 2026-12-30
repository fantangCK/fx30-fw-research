/* Passive diagnostics do not arm a disk. Raw slot takeover and the optional
 * POSIX photo copy are mutually exclusive and use different volume gates. */
static const char *usbssd_host_text(const UsbSsdStatus *s)
{
    switch (s->host_state) {
    case USBSSD_HOST_OBSERVED: return "Host observed";
    case USBSSD_HOST_ON: return "Host";
    case USBSSD_HOST_OFF: return "Host off";
    case USBSSD_HOST_GADGET: return "Gadget";
    default: return s->host_error[0] ? s->host_error : "Role unknown";
    }
}

/* FX30 can stay active for seconds after both controls return to auto.
 * Keep the policy visible separately from the runtime clock states. */
static const char *usbssd_pm_policy(const UsbSsdStatus *s)
{
    if (!s->parent_control || !s->controller_control) return "?";
    if (s->parent_control != s->controller_control) return "Mix";
    return s->parent_control == USB_CTRL_AUTO ? "Auto" : "On";
}

/* System Diagnostics uses the same reconciled sample as Video Settings.
 * A root hub alone never substitutes for a valid extcon role. */
static const char *usbssd_host_summary(const UsbSsdStatus *s, char *text, size_t cap)
{
    switch (s->host_state) {
    case USBSSD_HOST_GADGET:
    case USBSSD_HOST_OFF:
        snprintf(text, cap, "%s %c/%c %s P1:%c", s->host_state == USBSSD_HOST_GADGET ? "Dev" : "Off",
                 usbssd_pm_letter(s->parent_pm), usbssd_pm_letter(s->controller_pm),
                 usbssd_pm_policy(s), s->vbus < 0 ? '?' : s->vbus ? '1' : '0');
        return text;
    case USBSSD_HOST_OBSERVED: return "Host A/A Auto/On P1:1";
    case USBSSD_HOST_ON:
        if (!s->bus_ok) return "Bus unknown";
        return s->roots ? "Root hub active" : "Host, no hub";
    default: return usbssd_host_text(s);
    }
}

static const char *usbssd_disk_text(const UsbSsdStatus *s)
{
    switch (s->disk_state) {
    case USBSSD_DISK_NONE:
        return s->host_state == USBSSD_HOST_ON && s->bus_ok && s->storage_if ?
               "MSC, no block" : "No USB disk";
    case USBSSD_DISK_NO_CAPACITY: return "No capacity";
    /* Native PrFILE2 volumes need not appear in Linux mountinfo. */
    case USBSSD_DISK_PRESENT: return "Disk found";
    case USBSSD_DISK_MOUNTED: return s->read_only ? "Mounted RO" : "Mounted RW";
    case USBSSD_DISK_AMBIGUOUS: return "Multiple disks/mounts";
    default: return "Disk probe failed";
    }
}

static const char *usbssd_blocker(const UsbSsdStatus *s)
{
    if (s->host_state == USBSSD_HOST_OBSERVED) return "Host in use";
    if (s->host_state == USBSSD_HOST_PROBE_FAIL) return usbssd_host_text(s);
    /* A confirmed empty port on FX30 also reports configured/full-speed.
     * Show the controller state separately; it cannot identify a peer. */
    if (s->host_state != USBSSD_HOST_ON)
        return s->udc == UDC_MISSING ? usbssd_host_text(s) : "No host role";
    if (!usbssd_host_udc_ok(s->udc)) return s->udc == UDC_UNKNOWN ? "UDC unknown" : "Role conflict";
    if (s->vbus < 0) return "VBUS unknown";
    if (!s->vbus) return "VBUS low";
    if (!s->bus_ok) return "Bus unknown";
    if (!s->roots) return "No root hub";
    if (!s->devices) return "Root hubs only";
    if (!s->storage_if) return "No storage IF";
    if (!s->disk_name[0]) return usbssd_disk_text(s);
    if (!s->path_ok) return "Path mismatch";
    if (!s->disk_trans[0]) return "Driver unknown";
    if (!s->disk_speed[0]) return "Speed unknown";
    if (s->fsys_letter) return s->fsys_letter>0 ? "Fsys in use" : "Fsys unknown";
    if (s->raw_veto) return s->raw_veto > 0 ? "Raw node open" : "Node check failed";
    if (s->read_only) return "Read-only";
    if (s->disk_state == USBSSD_DISK_MOUNTED) return "Mounted elsewhere";
    if (s->disk_state != USBSSD_DISK_PRESENT) return usbssd_disk_text(s);
    if (s->storage_if!=1) return "Multiple storage IF";
    if (!s->queue_kb || !s->requests) return "Queue unknown";
    return "Volume unverified";
}

static void usbssd_refresh(PilotUiOption *o, void *unused);
static void photo_toggle(PilotUiOption *, void *);
static int photo_attached(void);
static void usbssd_command(PilotUiOption *, void *);
static PilotUiOption usbssd_options[] = {
    {.label = "USB SSD Record", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "OFF", .on_change = usbssd_command},
    {.label = "USB SSD Status", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Disk", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Transport", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD VBUS", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Bus", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Preflight", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB Host Status", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Check", .on_change = usbssd_refresh},
    {.label = "USB Disk Status", .kind = PILOT_UI_OPT_ACTION,
#if PILOT_USBSSD_LAN_RO
     .action_text = "PS1008 RO Test", .on_change = usbssd_refresh},
#else
     .action_text = "Read / Watch", .on_change = usbssd_refresh},
#endif
    {.label = "USB SSD Photo", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "No photo source", .on_change = photo_toggle},
    {.label = "USB SSD Slot", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Check slot", .on_change = usbssd_command},
    {.label = "USB SSD Eject", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Check", .on_change = usbssd_command},
};
enum { PHOTO_ROW=9, SLOT_ROW=10, EJECT_ROW=11 };

static void usbssd_render(const SsdReply *r)
{
    usbssd_options[0].action_text=usbssd_phase_text(r);
    usbssd_options[SLOT_ROW].action_text=r->slot==1 ? "Slot 1" : "Slot 2";
    usbssd_options[EJECT_ROW].action_text=r->phase==SSD_EJECTED ? "Ejected" :
        r->phase==SSD_DRAIN ? "Ejecting" : r->recording_busy || r->open_count ? "Busy" :
        r->phase==SSD_OFF ? "OFF" : "Eject";
}

static void usbssd_command(PilotUiOption *o,void *unused)
{
    (void)unused;
    if (!o || !o->label) return;
    int i=!strcmp(o->label,"USB SSD Record") ? 0 : !strcmp(o->label,"USB SSD Slot") ? SLOT_ROW :
          !strcmp(o->label,"USB SSD Eject") ? EJECT_ROW : -1;
    if (i<0) return;
    if (atomic_flag_test_and_set(&g_busy)) { o->action_text="Busy"; return; }
    SsdReply before={0}, after={0};
    const char *error=NULL;
    int rc=usbssd_query(&before);
    if (rc) {
        usbssd_options[0].action_text=rc==-ENOENT ? "OFF: No SSD daemon" : "Check SSD daemon";
        usbssd_options[SLOT_ROW].action_text="Unknown";
        usbssd_options[EJECT_ROW].action_text="Not confirmed";
    } else {
        usbssd_render(&before);
        int idle=before.phase==SSD_OFF || before.phase==SSD_EJECTED;
        if (before.recording_busy || before.open_count || photo_attached()) error="Busy";
        else if (before.phase==SSD_RECOVERY || before.phase==SSD_SUSPENDED || before.phase==SSD_DRAIN)
            error=usbssd_phase_text(&before);
        else if (i==SLOT_ROW && !idle) error="Turn SSD off first";
        else if (i==EJECT_ROW && idle) error=usbssd_options[EJECT_ROW].action_text;
        /* Only enabling may be vetoed. Never block disable or eject. */
#if PILOT_USBSSD_LAN_RO
        else if (i==0 && idle) error="RO test only";
#else
        else if (i==0 && idle) error=usbssd_ap_veto();
#endif
        if (!error) {
            unsigned op=i==SLOT_ROW ? (before.slot==1 ? SSD_SLOT2 : SSD_SLOT1) :
                        i==EJECT_ROW ? SSD_EJECT : idle ? SSD_ENABLE : SSD_DISABLE;
            SsdRequest q={SSD_PROTOCOL,op,before.epoch,before.generation};
            /* Never replay an unacknowledged mutation. Re-query on next action. */
            if (usbssd_exchange(&q,&after) || !ssd_reply_valid(&q,&after)) {
                usbssd_options[0].action_text="State unknown";
                error="Check SSD state";
            } else {
                usbssd_render(&after);
                if (after.result) error=after.result==-EBUSY ? "Busy" : "Request rejected";
            }
        }
    }
    o->action_text=error ? error : usbssd_options[i].action_text;
    atomic_flag_clear(&g_busy);
}

#if PILOT_USBSSD_LAN_RO
#include "usbssd_lan_read.inc"
#include "usbssd_lan_menu.inc"
#else
#include "usbssd_test.inc"
#endif

/* The event cache can veto a quiet-looking device port, never authorize a
 * transition. In particular, power=2 alone is not proof of Source. */
static const char *usbssd_port_summary(const UsbSsdStatus *s,const Cache *a,
                                      const Arbitration *x,char *text,size_t cap)
{
    if (s->changed || s->vbus<0) return NULL;
    /* Exact stock FX30 / PS1008 observation, not a general PD decoder.
     * Beets supplies constants for type 7; this is NOT a PD contract. */
    int source=usbssd_ps1008_power(a);
    int busy=usbssd_arb_busy(a,x);
    if (s->host_state==USBSSD_HOST_OBSERVED) {
        if (source && s->vbus==1 && !busy && x->host==2 && x->used==1 && x->count[2]==1)
            snprintf(text,cap,"Source (non-PD)");
        return NULL; /* preserve Host in use or an independent service result */
    }
    if (s->host_state!=USBSSD_HOST_GADGET && s->host_state!=USBSSD_HOST_OFF) return NULL;
    if (busy || x->host || x->used || x->count[2]) {
        snprintf(text,cap,"USB busy P1:%d",s->vbus);
        return "USB busy";
    }
    if (source) {
        snprintf(text,cap,"Source cache P1:%d",s->vbus);
        return "Power not cleared";
    }
    if (s->vbus==1 && usbssd_sink_cache(a)) {
        snprintf(text,cap,"Sink %umV %umA",a->mv,a->ma);
        return "External power";
    }
    if (s->vbus==1 && usbssd_power_cache_clear(a)) {
        snprintf(text,cap,"P1 high: no role");
        return "Check USB cable";
    }
    if (s->vbus || !usbssd_power_cache_clear(a)) {
        snprintf(text,cap,"Power unclear P1:%d",s->vbus);
        return "Power unverified";
    }
    if (s->udc!=UDC_IDLE) return NULL;
    const char *veto=usbssd_ap_veto();
    if (veto) snprintf(text,cap,"%s",veto);
    return veto ? veto : "No port lease";
}

static void usbssd_refresh(PilotUiOption *o, void *unused)
{
    (void)unused;
#if PILOT_USBSSD_LAN_RO
    if (o && o->label && !strcmp(o->label,"USB Disk Status")) {
        o->action_text=usbssd_options[PHOTO_ROW-1].action_text=lan_click();
        return;
    }
#endif
    UsbSsdStatus s,first;
    Cache cache={0};
    Arbitration arb={0};
    usbssd_pass(&first);
    /* Explicit diagnostics only. Bracket the double cache read with the
     * usual two USB passes; do not sample from boot, photo or REC paths. */
    int test=o && o->label && !strcmp(o->label,"USB Disk Status");
    int have_cache=o && o->label && (test || !strcmp(o->label,"USB Host Status") ||
        !strcmp(o->label,"USB SSD Preflight")) && !first.changed &&
        (first.host_state==USBSSD_HOST_GADGET || first.host_state==USBSSD_HOST_OFF ||
         first.host_state==USBSSD_HOST_OBSERVED) &&
        !usbssd_port_read(&cache,&arb);
    usbssd_pass(&s);
    usbssd_reconcile(&first,&s);
    enum { count = PHOTO_ROW, extra = count - 5 };
    static char row[count][224];
    /* Among the diagnostics, only Preflight scans proc fd links. */
    if (o && o->label && !strcmp(o->label,"USB SSD Preflight") &&
        s.host_state == USBSSD_HOST_ON && s.path_ok && s.disk_name[0])
        s.raw_veto = usbssd_raw_node(s.disk_name);
    SsdReply service={0};
    int rc=usbssd_query(&service);
    /* A late READY reply cannot override a disconnect or device swap
     * independently observed in the UI's two-pass USB sample. */
    if (!rc && service.media_online && (s.changed ||
        (s.host_state!=USBSSD_HOST_ON && s.host_state!=USBSSD_HOST_OBSERVED) ||
        s.vbus!=1 || !s.path_ok || !s.bus_ok || s.storage_if!=1 || s.read_only ||
        s.disk_state!=USBSSD_DISK_PRESENT || service.disk.device!=s.device_ino ||
        service.disk.interface!=s.interface_ino || service.disk.block!=s.block_ino ||
        service.disk.sectors!=s.disk_sectors)) rc=-ESTALE;
    if (!rc) usbssd_render(&service);
    else {
        usbssd_options[SLOT_ROW].action_text="Unknown";
        usbssd_options[EJECT_ROW].action_text="Not confirmed";
    }
    snprintf(row[0], sizeof row[0], "%s", !rc ? usbssd_phase_text(&service) :
             rc==-ENOENT ? "OFF: No SSD daemon" : "Check SSD daemon");
    snprintf(row[1], sizeof row[1], "%s / %s %s", usbssd_host_text(&s),
             usbssd_disk_text(&s), s.disk_name);
    if (s.disk_name[0]) {
        snprintf(row[2], sizeof row[2], "%llu.%llu GiB %s %s",
                 (unsigned long long)(s.disk_sectors / 2097152),
                 (unsigned long long)(s.disk_sectors % 2097152 * 10 / 2097152),
                 s.disk_vendor, s.disk_model[0] ? s.disk_model : s.disk_name);
        snprintf(row[3], sizeof row[3], "%s %s Mb/s %s", s.disk_trans[0] ? s.disk_trans : "?",
                 s.disk_speed[0] ? s.disk_speed : "?", s.disk_mount);
    } else {
        for (int i = 2; i < 4; ++i)
            snprintf(row[i], sizeof row[i], "%s", usbssd_disk_text(&s));
    }
    if (!s.disk_name[0] && !s.changed && s.host_state != USBSSD_HOST_ON) {
        static const char *const state[] = {"UDC absent", "UDC unknown", "UDC idle",
                                             "UDC attached", "UDC configured", "UDC suspended"};
        const char *pm = "";
        if (s.parent_pm != USB_PM_UNKNOWN && s.controller_pm != USB_PM_UNKNOWN)
            pm = s.parent_pm != s.controller_pm ? " / PM mixed" :
                 s.controller_pm == USB_PM_SUSPENDED ? " / PM susp" : " / PM on";
        snprintf(row[3], sizeof row[3], "%s%s", state[s.udc], pm);
    }
    snprintf(row[extra], sizeof row[0], "PORT1=%s", s.vbus < 0 ? "?" : s.vbus ? "1" : "0");
    if (s.bus_ok)
        snprintf(row[extra+1], sizeof row[0], "Root%d Dev%d MSC%d", s.roots, s.devices, s.storage_if);
    else strcpy(row[extra+1], "Bus unknown");
    if (!rc && service.media_online) strcpy(row[extra+2],"Native exFAT online");
    else if (s.host_state == USBSSD_HOST_GADGET || s.host_state == USBSSD_HOST_OFF)
        snprintf(row[extra+2], sizeof row[0], "%s", usbssd_power_blocker(&s));
    else if (s.host_state != USBSSD_HOST_ON || !usbssd_host_udc_ok(s.udc) || !s.bus_ok || !s.path_ok)
        snprintf(row[extra+2], sizeof row[0], "%s", usbssd_blocker(&s));
    else if (s.fsys_letter>0)
        snprintf(row[extra+2], sizeof row[0], "Fsys %c: in use", s.fsys_letter);
    else if (s.fsys_letter<0) strcpy(row[extra+2], "Fsys unknown");
    else if (s.raw_veto) strcpy(row[extra+2], s.raw_veto > 0 ? "Raw node open; blocked" : "Node check failed");
    else if (s.subtree) strcpy(row[extra+2], "Subtree mount");
    else if (s.disk_state == USBSSD_DISK_MOUNTED && !usbssd_fs_magic(s.fs))
        snprintf(row[extra+2], sizeof row[0], "Unsupported FS: %.8s", s.fs);
    else if (s.disk_state == USBSSD_DISK_MOUNTED && s.queue_kb)
        snprintf(row[extra+2], sizeof row[0], "%s %s Q%uK N%u", s.fs,
                 s.read_only ? "RO" : "RW", s.queue_kb, s.requests);
    else if (s.disk_state == USBSSD_DISK_MOUNTED)
        snprintf(row[extra+2], sizeof row[0], "%s %s Queue ?", s.fs, s.read_only ? "RO" : "RW");
    else snprintf(row[extra+2], sizeof row[0], "%s", usbssd_blocker(&s));
    char summary[32];
    snprintf(row[extra+3], sizeof row[0], "%s", usbssd_host_summary(&s, summary, sizeof summary));
    if (have_cache) {
        const char *block=usbssd_port_summary(&s,&cache,&arb,row[extra+3],sizeof row[0]);
        if (block) snprintf(row[extra+2],sizeof row[0],"%s",block);
    }
#if !PILOT_USBSSD_LAN_RO
    snprintf(row[extra+4], sizeof row[0], "%s", s.changed ? "Changed; rescan" :
             s.disk_state == USBSSD_DISK_PRESENT ? "Disk found" : usbssd_disk_text(&s));
    if (test) {
        int clear=have_cache && usbssd_power_cache_clear(&cache) && !usbssd_arb_busy(&cache,&arb) &&
                  !arb.host && !arb.used && !arb.count[2];
        const char *label=usbssd_test_click(&s,rc==-ENOENT,clear);
        if (label) snprintf(row[extra+4],sizeof row[0],"%s",label);
    }
#endif
    for (int i = 0; i < count; ++i) {
#if PILOT_USBSSD_LAN_RO
        if (i==PHOTO_ROW-1) continue; /* Preserve the LAN test label. */
#endif
        usbssd_options[i].action_text = row[i];
        if (o && o->label && !strcmp(o->label, usbssd_options[i].label)) o->action_text = row[i];
    }
}
