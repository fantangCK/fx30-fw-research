/* Every outcome blocks recording. RW is a mount flag, not write permission
 * or proof that the camera has selected this disk as recording media. */
static const char *usbssd_host_text(const UsbSsdStatus *s)
{
    switch (s->host_state) {
    case USBSSD_HOST_ON: return "Host";
    case USBSSD_HOST_OFF: return "Host off";
    case USBSSD_HOST_GADGET: return "Gadget";
    default: return s->host_error[0] ? s->host_error : "Role unknown";
    }
}

static const char *usbssd_disk_text(const UsbSsdStatus *s)
{
    switch (s->disk_state) {
    case USBSSD_DISK_NONE: return "No USB disk";
    case USBSSD_DISK_PRESENT: return "No direct mount";
    case USBSSD_DISK_MOUNTED: return s->read_only ? "Mounted RO" : "Mounted RW";
    case USBSSD_DISK_AMBIGUOUS: return "Multiple disks/mounts";
    default: return "Disk probe failed";
    }
}

static const char *usbssd_blocker(const UsbSsdStatus *s)
{
    if (s->host_state != USBSSD_HOST_ON) return usbssd_host_text(s);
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
    if (s->read_only) return "Read-only";
    if (s->disk_state != USBSSD_DISK_MOUNTED) return usbssd_disk_text(s);
    if (s->subtree) return "Subtree mount";
    if (!s->queue_kb) return "Queue unknown";
    return "Target unverified";
}

static void usbssd_refresh(PilotUiOption *o, void *unused);
static PilotUiOption usbssd_options[] = {
    {.label = "USB SSD Record", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Blocked", .on_change = usbssd_refresh},
    {.label = "USB SSD Status", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Disk", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Transport", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
#if PILOT_USBSSD_HOST_LAB
    {.label = "USB SSD Host Mode", .kind = PILOT_UI_OPT_BOOL, .on_change = usbssd_host_toggle},
    {.label = "USB SSD Apply LAB", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Once", .on_change = usbssd_apply},
#endif
    {.label = "USB SSD VBUS", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Bus", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
    {.label = "USB SSD Preflight", .kind = PILOT_UI_OPT_ACTION,
     .action_text = "Read", .on_change = usbssd_refresh},
};

static void usbssd_refresh(PilotUiOption *o, void *unused)
{
    (void)unused;
    UsbSsdStatus s;
    usbssd_sample(&s);
    enum { count = sizeof usbssd_options / sizeof *usbssd_options, extra = count - 3 };
    static char row[count][224];
    snprintf(row[0], sizeof row[0], "Blocked: %s", usbssd_blocker(&s));
    snprintf(row[1], sizeof row[1], "%s / %s %s", usbssd_host_text(&s),
             usbssd_disk_text(&s), s.disk_name);
#if PILOT_USBSSD_HOST_LAB
    if (s.host_state != USBSSD_HOST_ON) atomic_store(&g_owned, 0);
    int result = atomic_load(&g_result);
    /* The device menu truncates to 24 characters; put failures first. */
    if (result) snprintf(row[1], sizeof row[1], "LAB rc=%d %s", result, usbssd_host_text(&s));
#endif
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
    snprintf(row[extra], sizeof row[0], "PORT1=%s", s.vbus < 0 ? "?" : s.vbus ? "1" : "0");
    if (s.bus_ok)
        snprintf(row[extra+1], sizeof row[0], "Root%d Dev%d MSC%d", s.roots, s.devices, s.storage_if);
    else strcpy(row[extra+1], "Bus unknown");
    if (!s.bus_ok || !s.path_ok) snprintf(row[extra+2], sizeof row[0], "%s", usbssd_blocker(&s));
    else if (s.subtree) strcpy(row[extra+2], "Subtree mount");
    else if (s.disk_state == USBSSD_DISK_MOUNTED && s.queue_kb)
        snprintf(row[extra+2], sizeof row[0], "%s %s Q%uK N%u", s.fs,
                 s.read_only ? "RO" : "RW", s.queue_kb, s.requests);
    else if (s.disk_state == USBSSD_DISK_MOUNTED)
        snprintf(row[extra+2], sizeof row[0], "%s %s Queue ?", s.fs, s.read_only ? "RO" : "RW");
    else snprintf(row[extra+2], sizeof row[0], "%s", usbssd_disk_text(&s));
    for (int i = 0; i < count; ++i) {
        if (i >= 4 && i < extra) continue;
        usbssd_options[i].action_text = row[i];
        if (o && o->label && !strcmp(o->label, usbssd_options[i].label)) o->action_text = row[i];
    }
}
