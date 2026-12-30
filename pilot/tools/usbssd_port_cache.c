/* FX30 6.01, one-shot SDB diagnostic of the native USB power event cache.
 * Does not instantiate the singleton, call Sony methods, open USB devices,
 * take a resource, or report a policy/lease. No caller-selected addresses. */
#define _GNU_SOURCE
#include "../modules/sdb-fx30/sdb_debug_mod.h"
#include "../modules/usbssd/usbssd_port_cache.inc"
#include "../modules/usbssd/usbssd_fsys_table.inc"
#include "../modules/usbssd/usbssd_ap.inc"

/* Fsys ID -> letter for all 38 rows, including the per-partition rows.
 * No pointers leave the probe. A dash is not a physical absence test. */
static int port_routes(const uint64_t table[64],char letters[39])
{
    memset(letters,'-',38);
    letters[38]=0;
    for (unsigned i=0;i<64;i++) {
        if (!table[i]) continue;
        if (table[i]&7) return 0;
        unsigned matches=0;
        for (unsigned j=0;j<64;j++) {
            if (i==j || table[i]!=table[j]) continue;
            if ((i<26)==(j<26) || ++matches>1) return 0;
            if (i<26) letters[j-26]=(char)('A'+i);
        }
        if (matches!=1) return 0;
    }
    return 1;
}

typedef struct { int seen,ok; char letters[39]; } PortRoutes;
static int route_cb(struct dl_phdr_info *info,size_t size,void *arg)
{
    (void)size;
    if (!info->dlpi_name || (strcmp(info->dlpi_name,"/usr/lib/libInfraFsys.so") &&
        strcmp(info->dlpi_name,"libInfraFsys.so"))) return 0;
    PortRoutes *r=arg;
    if (r->seen++) return 1;
    uint64_t copy[2][64];
    r->ok=usbssd_fsys_table(info,copy) && !memcmp(copy[0],copy[1],sizeof copy[0]) &&
          port_routes(copy[0],r->letters);
    return 0;
}

__attribute__((visibility("default")))
int sdb_probe_main(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    int ap=arg && !strcmp(arg,"ap"),routes=arg && !strcmp(arg,"routes");
    if (!out || !cap || (arg && *arg && !routes && !ap)) return -1;
    UsbApState first,last;
    if (ap && (!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api ||
               !usbssd_ap_sample(api->memory_read,&first))) return -31;
    PortRoutes before={0},after={0};
    if (routes) dl_iterate_phdr(route_cb,&before);
    Cache a;
    Arbitration x;
    int rc=usbssd_port_read(&a,&x);
    if (rc) return rc;
    int n=snprintf(out,cap,"cache_only fd=%d accessor=%d vbus=%u:%u/%u:%u type=%u data=%u power=%u mv=%u ma=%u"
        " comm=%u suspend_cap=%u cfg=%x start=%x host=%x pending=%lu pause=%u suspend=%u mgr96=%u fifo=%u lifo=%u",
        a.fd,!!a.accessor,a.bus[0],a.valid[0],a.bus[1],a.valid[1],a.type,a.data,a.power,a.mv,a.ma,
        a.comm_capable,a.suspend_supported,x.config,x.start,x.host,x.pending,x.pause,x.suspending,x.used,x.count[0],x.count[1]);
    if (n<0 || (size_t)n>=cap) return -5;
    if (ap) {
        if (!usbssd_ap_sample(api->memory_read,&last) || memcmp(&first,&last,sizeof first)) {
            out[0]=0; return -32;
        }
        const uint32_t *v=last.value;
        int extra=snprintf(out+n,cap-n," ap_run=%u func=%u lan=%u tether=%u stop=%u/%u ap_veto=%d",
            v[0],v[1],v[2],v[3],v[4],v[5],usbssd_ap_block(&last)!=NULL);
        if (extra<0 || (size_t)extra>=cap-n) { out[0]=0; return -5; }
    }
    if (routes) {
        dl_iterate_phdr(route_cb,&after);
        if (before.seen!=1 || after.seen!=1 || !before.ok || !after.ok ||
            strcmp(before.letters,after.letters)) return -30;
        int extra=snprintf(out+n,cap-n," fsys=%s",after.letters);
        if (extra<0 || (size_t)extra>=cap-n) return -5;
    }
    return 0;
}
