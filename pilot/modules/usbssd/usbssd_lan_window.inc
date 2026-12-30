/* One stock LAN session. No retries after loss of disk identity or Host. */
typedef struct {
    long long start,last,entered,stable;
    LanView prev;
    int have;
    const char *reason;
} LanWindow;

static const char *lan_reason(const LanView *v)
{
    const char *gate=lan_gate(v);
    if (!strcmp(gate,"no_source")) return "Host: PWR unverified";
    if (!strcmp(gate,"arb_busy")) return "PWR: Host busy";
    if (!strcmp(gate,"not_lan")) return "PWR: Not idle LAN";
    if (!strcmp(gate,"no_ps1008")) return ps1008_disk(&v->usb) ? "PS1008: Check parts" :
        v->usb.block_ino ? "PWR: Disk mismatch" : "PWR: No disk";
    if (!strcmp(gate,"native_unknown")) return "2P: Owner unknown";
    if (!strcmp(gate,"native_busy")) return "2P: Native busy";
    if (!strcmp(gate,"disk_busy")) return "2P: Disk busy";
    return "2P: Not stable";
}

/* NULL means keep waiting. Only the explicit 'read' decision authorizes
 * calling read_once, which rechecks all permissions and the deadline. */
static const char *lan_step(LanWindow *w,long long now,int role,const LanView *v)
{
    if (now<w->last || now-w->last>1500) return "Clock gap; stopped";
    w->last=now;
    if (w->entered<0) {
        if (now-w->start>=90000) return "Last: No Host";
        if (role==USBSSD_HOST_GADGET) return NULL;
        if (role!=USBSSD_EXTCON_BOTH) return "Unexpected USB role";
        w->entered=now;
    }
    if (role!=USBSSD_EXTCON_BOTH) return "Host ended early";
    long long age=now-w->entered;
    if (age>=15000) return w->reason ? w->reason : "Host: No sample";
    if (!v) {
        if (w->have && w->prev.usb.block_ino) return "Disk sample lost";
        w->have=0;
        return NULL;
    }
    if (!v->stby) return "Need movie standby";
    const UsbSsdStatus *p=&w->prev.usb,*s=&v->usb;
    if (w->have && p->block_ino && (p->block_ino!=s->block_ino ||
        p->device_ino!=s->device_ino || p->interface_ino!=s->interface_ino)) return "Disk changed";
    if (!w->have || memcmp(&w->prev,v,sizeof *v)) w->stable=now;
    w->prev=*v; w->have=1;
    w->reason=lan_reason(v);
    if (age>=5000 && now-w->stable>=1000 && !strcmp(lan_gate(v),"ready")) return "read";
    return NULL;
}

static const char *lan_result(const char *code)
{
    if (!strcmp(code,"exfat_ok")) return "PS1008 2P exFAT OK";
    if (!strcmp(code,"gpt_only")) return "GPT OK; FS failed";
    if (!strcmp(code,"read_rejected")) return io_error ? "2P: Read error" : "2P: GPT rejected";
    if (!strcmp(code,"owner_veto")) return "2P: Owner veto";
    if (!strcmp(code,"no_node")) return "2P: No /dev/sda";
    if (!strcmp(code,"bad_node")) return "2P: Wrong node";
    if (!strcmp(code,"open_denied")) return "2P: Open denied";
    if (!strcmp(code,"expired")) return "2P: Time expired";
    return "2P: State changed";
}
