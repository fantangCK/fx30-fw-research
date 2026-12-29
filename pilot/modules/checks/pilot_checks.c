#define _GNU_SOURCE
#include "pilot_ui.h"
#include "../common/cp_uipc_tx.h"
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
PILOT_DECLARE_MODULE_MODEL();

/* Check only the on-disk FX30 command table, never issue CP requests on the UI thread. */
static int panel_table(int fd)
{
    static const struct { off_t offset; const char *name; } rows[]={
        {0xc43efc,"N3VDF26VdfDisplayCmdSetMonitorLutE"},
        {0xc44004,"N3VDF26VdfDisplayCmdSetPanelColorE"},
        {0xc44030,"N3VDF30VdfDisplayCmdSetPanelColorModeE"},
        {0xc4405c,"N3VDF37VdfDisplayCmdSetPanelColorTemperatureE"},
    };
    for (size_t i=0;i<sizeof rows/sizeof rows[0];++i) {
        uint32_t row[11];
        char label[64];
        size_t n=strlen(rows[i].name)+1;
        if (pread(fd,row,sizeof row,rows[i].offset-0x108000)!=sizeof row ||
            row[5]!=0x65a34b || row[7]!=0x65a30b || row[1]<0x108000 ||
            n>sizeof label || pread(fd,label,n,row[1]-0x108000)!=(ssize_t)n ||
            memcmp(label,rows[i].name,n)) return 0;
    }
    return 1;
}
static void lcd(PilotUiOption *o,void *unused)
{
    (void)unused;
    int fd=open("/cp/cpapp-b.bin",O_RDONLY|O_CLOEXEC);
    if (fd<0) { o->action_text="No CP image"; return; }
    o->action_text=panel_table(fd) ? "Table found" : "Mismatch";
    close(fd);
}
#include <stdio.h>
#include <stdlib.h>
static const PilotLogApi *pilot_log;

/* No network requests, credential reads, command interpreter or service startup. */
static const char *wlan_state(const char *path)
{
    char buf[24];
    int fd=open(path,O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if (fd<0) return "unavailable";
    ssize_t n=read(fd,buf,sizeof buf-1);
    close(fd);
    if (n<=0 || memchr(buf,0,n)) return "unknown";
    buf[n]=0;
    if (!strcmp(buf,"up\n")) return "up";
    if (!strcmp(buf,"down\n")) return "down";
    return "unknown";
}
static const char *sdb_report(unsigned files,unsigned symbols,const char *link)
{
    char msg[160];
    int n=snprintf(msg,sizeof msg,
        "SDB_DIAG_V1 included=0 wlan0=%s library=%u supplicant=%u dhcp=%u iw=%u open=%u read=%u write=%u flush=%u",
        link,files&1,(files>>1)&1,(files>>2)&1,(files>>3)&1,
        symbols&1,(symbols>>1)&1,(symbols>>2)&1,(symbols>>3)&1);
    if (n<0 || (size_t)n>=sizeof msg || !pilot_log || !pilot_log->print ||
        pilot_log->print(msg)!=PILOT_STATUS_OK) return "Log failed";
    if (files!=15) return "Missing files";
    if (symbols!=15) return "No Fsys API";
    return "Logged";
}
static void sdb(PilotUiOption *o,void *unused)
{
    (void)unused;
    static const char *paths[]={"/usr/lib/libWlanResource.so","/usr/bin/wpa_supplicant",
                                "/usr/sbin/dhcpcd","/usr/sbin/iw"};
    static const char *names[]={"Fsys_Open","Fsys_Read","Fsys_Write","Fsys_Flush"};
    unsigned files=0,symbols=0;
    for (unsigned i=0;i<4;++i) {
        if (!access(paths[i],i ? X_OK : R_OK)) files|=1u<<i;
        if (dlsym(RTLD_DEFAULT,names[i])) symbols|=1u<<i;
    }
    o->action_text=sdb_report(files,symbols,wlan_state("/sys/class/net/wlan0/operstate"));
}

/* Linux thermal class reports millidegrees Celsius. A zone is not necessarily
 * the imager. Never label it sensor temperature or feed it into fan control. */
static int parse_temp(const char *text, int *mc)
{
    int sign=1,n=0;
    if (*text=='-') { sign=-1; ++text; }
    if (*text<'0' || *text>'9') return 0;
    while (*text>='0' && *text<='9') {
        n=n*10+(*text++-'0');
        if (n>150000) return 0;
    }
    if ((*text && strcmp(text,"\n")) || sign*n < -40000) return 0;
    *mc=sign*n;
    return 1;
}
/* UI callbacks only. Peak is over explicit samples, not a background monitor. */
static int peak_zone=-1,peak_mc;
static void remember_peak(int zone,int mc)
{
    if (peak_zone<0 || mc>peak_mc) { peak_zone=zone; peak_mc=mc; }
}
#include "temperature.inc"
#include "upm_heat.h"
#include "upm_box.h"
/* DEVICE_TEMP_ID_IMAGER and BATT_INFO_1 have a half-degree field.
 * Do not interpret the other channels' raw ADC codes as degrees. */
#include <pthread.h>
static pthread_mutex_t heat_lock=PTHREAD_MUTEX_INITIALIZER;
static int heat_peak=-40001;
static unsigned heat_peak_id;
/* Pilot Canvas NTC curve (Himpq, MIT; canvas_cp_sensors.c). An estimate,
 * not a factory calibration for the FX30 enclosure. */
static int ntc_estimate(unsigned ad,int *c10)
{
    if (ad<100 || ad>940) return 0;
    static const short lut[22] = {
        1312, 1136, 1008, 908, 825, 752, 688, 630,
         576,  525,  476, 429, 383, 338, 292, 245,
         197,  146,   90,  29, -43, -133
    };
    unsigned idx = (ad - 100u) / 40u, rem = (ad - 100u) % 40u;
    *c10 = idx >= 21u ? lut[21]
        : lut[idx] + (lut[idx + 1] - lut[idx]) * (int)rem / 40;
    return 1;
}
static int upm_sample(unsigned id,int *mc)
{
    struct heat_sample s;
    if ((id!=2 && id!=9) || !heat_get(id,&s)) return -1;
    unsigned half=s.fields[1];
    if (!half || half>300) return 0;
    if (id==2) {
        unsigned ad=s.fields[0];
        int ad_c10;
        if (!ntc_estimate(ad,&ad_c10)) return 0;
        if (abs(ad_c10-((int)half*5-200))>100) return 0;
    }
    *mc=(int)half*500-20000;
    return 1;
}
static int upm_temperature(unsigned id,int *mc)
{
    if(pthread_mutex_trylock(&heat_lock)) return -1;
    int rc=upm_sample(id,mc);
    if(rc==1 && *mc>heat_peak) { heat_peak=*mc; heat_peak_id=id; }
    pthread_mutex_unlock(&heat_lock);
    return rc;
}
#include "lv_temp.inc"
static void named_temp(PilotUiOption *o,void *unused)
{
    (void)unused;
    static char labels[2][32];
    int battery=!strcmp(o->label,"Battery Temperature"),mc;
    int rc=upm_temperature(battery ? 9 : 2,&mc);
    if(!strcmp(o->label,"Sensor Status")) {
        o->action_text=rc==1 ? "CMOS temp valid" : rc ? "UPM unavailable" : "CMOS temp invalid";
        return;
    }
    if(rc!=1) { o->action_text=rc ? "Unavailable" : "Invalid reading"; return; }
    snprintf(labels[battery],32,"%s %s%d.%d C",battery ? "BATT" : "CMOS",
             mc<0 ? "-" : "",abs(mc)/1000,abs(mc)%1000/100);
    o->action_text=labels[battery];
}
static void box_temperature_at(PilotUiOption *o,const char *root)
{
    static char label[48];
    int mc;
    if(body_zone(root,&mc)) {
        snprintf(label,sizeof label,"BODY %s%d.%d C",mc<0 ? "-" : "",abs(mc)/1000,abs(mc)%1000/100);
        o->action_text=label;
        return;
    }
    if(pthread_mutex_trylock(&heat_lock)) { o->action_text="Busy"; return; }
    /* FX30 6.01 upm.ko k_upm_dump_heat_info: ID 1 = CAB_TEMP,
     * fields[0] = ad_data. Do not use SET_TEMP (0), IMAGER (2), battery
     * or the A6700 aggregate. dev_temp units are not assumed here. */
    struct heat_sample cab;
    int c10;
    if(heat_get(1,&cab) && ntc_estimate(cab.fields[0],&c10)) {
        pthread_mutex_unlock(&heat_lock);
        snprintf(label,sizeof label,"CAB ~%s%d.%d C",c10<0 ? "-" : "",abs(c10)/10,abs(c10)%10);
        o->action_text=label;
        if(pilot_log && pilot_log->print) {
            char line[96];
            snprintf(line,sizeof line,"UPM_CAB_V1 id=1 ad=%u dev=%u estimate_c10=%d",
                     cab.fields[0],cab.fields[1],c10);
            pilot_log->print(line);
        }
        return;
    }
    uint16_t raw=0; uint32_t tag=0;
    int rc=box_temp_get(&raw,&tag);
    pthread_mutex_unlock(&heat_lock);
    /* Subcommand 28 omits the valid flag and does not specify a Celsius scale. */
    if(rc) o->action_text="Box read error";
    else if(tag!=2 || raw>0x3ff) o->action_text="Invalid reading";
    else if(raw==0x3ff) o->action_text="Not initialized";
    else {
        snprintf(label,sizeof label,"BOX raw %u",raw);
        o->action_text=label;
    }
    if(pilot_log && pilot_log->print) {
        char line[96];
        snprintf(line,sizeof line,"UPM_BOX_V1 rc=%d raw=%04x tag=%u",rc,raw,tag);
        pilot_log->print(line);
    }
}
static void box_temperature(PilotUiOption *o,void *unused)
{
    (void)unused;
    box_temperature_at(o,"/sys/class/thermal");
}
static void upm_temperatures(struct temp_report *r,int pick)
{
    static const struct {unsigned id; const char *tag;} zones[]={{2,"CMOS"},{9,"BATT"}};
    for (unsigned i=0;i<sizeof zones/sizeof *zones;i++) {
        int mc,ok=upm_temperature(zones[i].id,&mc);
        if (ok>0) temp_add(r,zones[i].tag,mc,pick);
        else if (ok<0) r->io++;
        else r->invalid++;
    }
}
static struct temp_report scan;
static int read_zone(const char *root,int i,int *mc)
{
    char path[256],buf[24];
    int len=snprintf(path,sizeof path,"%s/thermal_zone%d/temp",root,i);
    if (len<0 || (size_t)len>=sizeof path) return 0;
    int err=temp_string(path,buf,sizeof buf);
    if (err) { temp_error(&scan,err); return 0; }
    scan.seen++;
    if (!parse_temp(buf,mc)) { scan.invalid++; return 0; }
    return 1;
}
static int next_zone(const char *root,unsigned start,int *zone,int *mc)
{
    for(unsigned n=0;n<64;n++) {
        int i=(start+n)%64;
        if (read_zone(root,i,mc)) {
            *zone=i;
            remember_peak(i,*mc);
            return 1;
        }
    }
    return 0;
}
static int hottest(const char *root,int *zone,int *mc)
{
    int found=0;
    for(int i=0;i<64;i++) {
        int value;
        if (!read_zone(root,i,&value)) continue;
        remember_peak(i,value);
        if (pilot_log && pilot_log->print) {
            char line[80];
            snprintf(line,sizeof line,"THERMAL_V1 zone=%d mc=%d",i,value);
            pilot_log->print(line);
        }
        if (!found || value>*mc) {
            *mc=value; *zone=i; found=1;
        }
    }
    return found;
}
enum { TEMP_MAX, TEMP_NEXT, TEMP_PEAK };
static void temperature(PilotUiOption *o,void *unused)
{
    (void)unused;
    static char labels[3][48],fallback_peak[24];
    static int peak_value;
    static unsigned cursor;
    static int alternate;
    int zone=0,mc=0,kind=TEMP_MAX;
    char tag[24]={0};
    const char *root="/sys/class/thermal";
    scan=(struct temp_report){0};
    if (!strcmp(o->label,"Sampled Peak")) {
        kind=TEMP_PEAK;
        if(pthread_mutex_trylock(&heat_lock)) { o->action_text="Busy"; return; }
        int peak=heat_peak; unsigned id=heat_peak_id;
        pthread_mutex_unlock(&heat_lock);
        if(id && (peak_zone<0 || peak>=peak_mc) && (!*fallback_peak || peak>=peak_value)) {
            snprintf(tag,sizeof tag,"%s",id==2 ? "CMOS" : "BATT"); mc=peak;
        } else if (peak_zone>=0 && (!*fallback_peak || peak_mc>=peak_value)) { zone=peak_zone; mc=peak_mc; }
        else if (*fallback_peak) {
            snprintf(tag,sizeof tag,"%s",fallback_peak);
            mc=peak_value;
        } else { o->action_text="Read temp first"; return; }
    } else {
        int next=!strcmp(o->label,"Next Thermal Zone");
        kind=next ? TEMP_NEXT : TEMP_MAX;
        int ok=next ? next_zone(root,cursor,&zone,&mc) : hottest(root,&zone,&mc);
        if (ok) {
            if (next) cursor=zone+1;
        } else {
            int pick=next ? alternate : -1;
            upm_temperatures(&scan,pick);
            if (!scan.count) temp_class(&scan,"/sys/class/hwmon",0,pick);
            if (!scan.count) temp_class(&scan,"/sys/class/power_supply",1,pick);
            if (pilot_log && pilot_log->print) {
                char line[152];
                snprintf(line,sizeof line,"THERMAL_V2 fallback seen=%u ok=%d missing=%u denied=%u invalid=%u io=%u",
                         scan.seen,scan.count,scan.missing,scan.denied,scan.invalid,scan.io);
                pilot_log->print(line);
            }
            if (!scan.count) {
                o->action_text=temp_reason(&scan);
                (void)pilot_ui_show_text(o->action_text,5000);
                return;
            }
            alternate=(scan.selected+1)%scan.count;
            snprintf(tag,sizeof tag,"%s",scan.tag);
            mc=scan.mc;
            if (!*fallback_peak || scan.max_mc>peak_value) {
                snprintf(fallback_peak,sizeof fallback_peak,"%s",scan.max_tag);
                peak_value=scan.max_mc;
            }
        }
    }
    if (!*tag) snprintf(tag,sizeof tag,"Z%d",zone);
    char *text=labels[kind];
    unsigned tenth=(unsigned)(abs(mc)+50)/100;
    snprintf(text,sizeof labels[0],"%s %s%u.%u C",tag,mc<0 ? "-" : "",tenth/10,tenth%10);
    o->action_text=text;
    (void)pilot_ui_show_text(text,5000);
}

#include "../common/fx30_abi.h"
#include "../common/app_base.h"
#include <stdatomic.h>
static atomic_int last_slot=-1;
static PilotApi read_api;
static const PilotApi *diag_api;

static const char *raw_result(unsigned visible, unsigned mask)
{
    if (visible>1) return "Unknown";
    if (!visible) return "38D / 393";
    return mask==31 ? "387 enabled" : "387 incomplete";
}
/* Only on explicit UI request. Never change recording settings or CP. */
static void raw_slot(PilotUiOption *o,void *unused)
{
    (void)unused;
    static const struct fx_anchor anchors[]={
        {0x1de42d0,0x4e7c6259}, {0x16f0728,0xfb77255b}, {0x295f20c,0xca2d7fdf}
    };
    static const uintptr_t gates[]={0x37e0894,0x440687a,0x43eb05a,0x43eb0f2,0x43eb352};
    uintptr_t base=0;
    last_slot=-1;
    o->action_text="Unknown";
    dl_iterate_phdr(find_app,&base);
    if (!diag_api || !fx_check_anchors(diag_api,base,anchors,3)) return;
    unsigned mask=0;
    for (unsigned i=0;i<5;i++) {
        uint8_t v=0;
        if (diag_api->memory_read(base+gates[i],&v,1)!=PILOT_STATUS_OK || v>1) return;
        mask|=(unsigned)v<<i;
    }
    unsigned visible=((uint32_t (*)(void))(base+anchors[0].off))();
    if (visible<=1) last_slot=(int)(visible*32+mask);
    o->action_text=raw_result(visible,mask);
    /* Same whole-parameter support query as Burst; do not mutate the map. */
    uintptr_t map[2]={0};
    int support=-1;
    unsigned product=((uint32_t (*)(void))(base+anchors[1].off))();
    if (diag_api->memory_read(base+0x8e2bec8,map,sizeof map)==PILOT_STATUS_OK &&
        map[0] && map[1]) {
        typedef uint32_t (*query_fn)(uint32_t,uint32_t,uint32_t);
        support=(int)((query_fn)(base+anchors[2].off))(0x387,product,0);
    }
    if (visible==1 && mask==31) o->action_text=support==0 ? "387 blocked" :
        support==1 ? "387 supported" : "Query unknown";
    char line[128];
    snprintf(line,sizeof line,"RAW_SLOT_V2 visible387=%u mask387=0x%x product=%u support387=%d",
             visible,mask,product,support);
    if (pilot_log && pilot_log->print) pilot_log->print(line);
}
static const char *adc_status_text(int status)
{
    switch (status) {
    case -5: return "Stock: A000 I/O error";
    case 13: return "Burst: Stock";
    case 14: return "Burst: A000!";
    case 23: return "Other drive: Stock";
    case 24: return "Other drive: A000!";
    case -4: return "Recovery required";
    case -2: return "Mixed / foreign";
    case -1: return "CP unavailable";
    case 3: return "Drive: Stock";
    case 4: return "Drive: A000!";
    case 33: return "Stock";
    case 34: return "A000, want Stock";
    case 43: return "Stock, want A000";
    case 44: return "A000";
    default: return "Not active";
    }
}
#include <pthread.h>
#include <stdatomic.h>
#include "../raw/adc14_read.h"

/* Native RAW has no monitor. Sample only on explicit request, never on the UI
 * thread. Give fast reads one short display window; retain slower results. */
enum { ADC_IDLE=0, ADC_BUSY=1 };
static atomic_int probe_result;
static int adc_snapshot(const PilotApi *api)
{
    if (!api || !(api->feature_flags & PILOT_FEATURE_CP_MEMORY) || !api->cp_mem ||
        api->cp_mem->struct_size < offsetof(PilotCpMemApi,write)) return -1;
    return adc_selector_snapshot(api->cp_mem);
}
static void *adc_worker(void *unused)
{
    (void)unused;
    int status=adc_snapshot(diag_api);
    char line[80];
    snprintf(line,sizeof line,"ADC14_RO selector=%d",status);
    if (pilot_log && pilot_log->print) pilot_log->print(line);
    atomic_store(&probe_result,status);
    return NULL;
}
static void adc_status(PilotUiOption *o,void *unused)
{
    (void)unused;
    int (*get)(void)=(int (*)(void))dlsym(RTLD_DEFAULT,"pilot_raw_status_v1");
    int cached=get ? get() : 0;
    int status=atomic_load(&probe_result);
    if (status==ADC_IDLE && cached) { o->action_text=adc_status_text(cached); return; }
    o->action_text="Check again";
    if (status==ADC_IDLE) {
        if (!atomic_compare_exchange_strong(&probe_result,&status,ADC_BUSY)) return;
        pthread_t thread;
        if (pthread_create(&thread,NULL,adc_worker,NULL)) {
            atomic_store(&probe_result,ADC_IDLE);
            o->action_text="Start failed";
            return;
        }
        pthread_detach(thread);
        /* Never join a potentially blocked CP transfer on the menu thread. */
        for (int i=0;i<20 && atomic_load(&probe_result)==ADC_BUSY;++i) usleep(1000);
        status=atomic_load(&probe_result);
    }
    if (status!=ADC_BUSY && status!=ADC_IDLE &&
        atomic_compare_exchange_strong(&probe_result,&status,ADC_IDLE))
        o->action_text=status==3 ? "Stock" : status==4 ? "A000" : adc_status_text(status);
}

/* CP UIPC capability is a runtime property, not inferred from successful DMA reads.
 * This probe only reads the loaded CP image and the on-disk image; it never sends
 * a UIPC message and never writes CP memory. */
static int uipc_file_state(void)
{
    uint8_t window[FX30_CP_UIPC_HOOK_WINDOW_LEN];
    uint8_t handler[FX30_CP_UIPC_HANDLER_LEN];
    int fd=open("/cp/cpapp-b.bin",O_RDONLY|O_CLOEXEC);
    if (fd<0) return FX30_CP_UIPC_READ_ERROR;
    ssize_t hookn=pread(fd,window,sizeof window,FX30_CP_UIPC_HOOK_FILE_WINDOW);
    ssize_t handlern=pread(fd,handler,sizeof handler,FX30_CP_UIPC_HANDLER_FILE_OFF);
    close(fd);
    if (hookn!=(ssize_t)sizeof window || handlern!=(ssize_t)sizeof handler)
        return FX30_CP_UIPC_READ_ERROR;
    return fx30_cp_uipc_classify(window+FX30_CP_UIPC_HOOK_OFF,handler);
}
static const char *uipc_summary(int file,int live)
{
    if (live==FX30_CP_UIPC_READY)
        return file==FX30_CP_UIPC_READY ? "Ready" : "RAM ready";
    if (live==FX30_CP_UIPC_HOOK_ONLY) return "Hook only!";
    if (live==FX30_CP_UIPC_HANDLER_ONLY) return "Handler inactive";
    if (live==FX30_CP_UIPC_STOCK && file==FX30_CP_UIPC_READY) return "RAM stock/file ready";
    if (live==FX30_CP_UIPC_STOCK && file==FX30_CP_UIPC_STOCK) return "Not installed";
    if (live==FX30_CP_UIPC_FOREIGN || file==FX30_CP_UIPC_FOREIGN) return "Foreign/mixed";
    if (live==FX30_CP_UIPC_READ_ERROR) return "CP RAM read failed";
    if (file==FX30_CP_UIPC_READ_ERROR) return "No CP image";
    if (live==FX30_CP_UIPC_STOCK) return "RAM stock";
    return "Unexpected state";
}
static void uipc_status(PilotUiOption *o,void *unused)
{
    (void)unused;
    int file=uipc_file_state();
    int live=FX30_CP_UIPC_READ_ERROR;
    if (diag_api && (diag_api->feature_flags&PILOT_FEATURE_CP_MEMORY) && diag_api->cp_mem)
        live=fx30_cp_uipc_probe_runtime(diag_api->cp_mem);
    char line[128];
    snprintf(line,sizeof line,"CP_UIPC_V1 file=%s runtime=%s",
             fx30_cp_uipc_state_name(file),fx30_cp_uipc_state_name(live));
    if (pilot_log && pilot_log->print) pilot_log->print(line);
    o->action_text=uipc_summary(file,live);
}

/* Explicit transport validation ladder.  The size=0 probe does not select any
 * target write.  The selector echo rewrites the bytes already present, so it
 * exercises the code-patch/cache path without changing ADC14 state.  Both are
 * user-initiated diagnostics; neither runs in the background. */
enum {
    UIPC_JOB_IDLE=0,
    UIPC_JOB_BUSY=1,
    UIPC_PROBE_OK=20,
    UIPC_PROBE_REPLY=21,
    UIPC_PROBE_NOT_READY=-20,
    UIPC_PROBE_NO_CP=-21,
    UIPC_PROBE_NO_OSAL=-22,
    UIPC_PROBE_IO=-23,
    UIPC_ECHO_OK=40,
    UIPC_ECHO_UNCERTAIN=-40,
    UIPC_ECHO_NEED_PROBE=-41,
    UIPC_ECHO_NOT_READY=-42,
    UIPC_ECHO_SELECTOR=-43,
    UIPC_ECHO_IO=-44
};
static atomic_int uipc_probe_result;
static atomic_int uipc_echo_result;
static atomic_int uipc_probe_passed;

static int uipc_transport_ready(void)
{
    if (!diag_api || !(diag_api->feature_flags&PILOT_FEATURE_CP_MEMORY) ||
        !diag_api->cp_mem || diag_api->cp_mem->struct_size < offsetof(PilotCpMemApi,write) ||
        !diag_api->cp_mem->read) return UIPC_PROBE_NO_CP;
    return fx30_cp_uipc_probe_runtime(diag_api->cp_mem)==FX30_CP_UIPC_READY ? 0 : UIPC_PROBE_NOT_READY;
}

static void *uipc_probe_worker(void *unused)
{
    (void)unused;
    int ack=0,result;
    uint32_t res=0,seq=0;
    int ready=uipc_transport_ready();
    if (ready) result=ready;
    else {
        PilotStatus rc=fx30_uipc_probe_v4(diag_api->cp_mem,&ack,&res,&seq);
        if (rc==PILOT_STATUS_UNSUPPORTED && !ack) result=UIPC_PROBE_NO_OSAL;
        else if (!ack) result=UIPC_PROBE_IO;
        else if (rc==PILOT_STATUS_RANGE && res==7) {
            result=UIPC_PROBE_OK;
            atomic_store(&uipc_probe_passed,1);
        } else result=UIPC_PROBE_REPLY;
    }
    char line[128];
    snprintf(line,sizeof line,"CP_UIPC_PROBE_V1 seq=%u ack=%d res=%u result=%d",seq,ack,res,result);
    if (pilot_log && pilot_log->print) pilot_log->print(line);
    atomic_store(&uipc_probe_result,result);
    return NULL;
}

static void *uipc_echo_worker(void *unused)
{
    (void)unused;
    int ack=0,result,state=-1,after=-1;
    uint32_t res=0,seq=0;
    if (!atomic_load(&uipc_probe_passed)) result=UIPC_ECHO_NEED_PROBE;
    else if (uipc_transport_ready()) result=UIPC_ECHO_NOT_READY;
    else {
        state=adc_snapshot(diag_api);
        if (state!=3 && state!=4) result=UIPC_ECHO_SELECTOR;
        else {
            const unsigned char *sel=state==3 ? SEL_STOCK : SEL_A000;
            const unsigned char first[2]={sel[2],sel[3]};
            const unsigned char second[2]={sel[6],sel[7]};
            const struct fx30_uipc_entry entries[]={
                {SEL_ADDR[0]+2,2,first},
                {SEL_ADDR[1]+2,2,second},
            };
            PilotStatus rc=fx30_uipc_send_entries(diag_api->cp_mem,entries,2,&ack,&res,&seq);
            after=adc_snapshot(diag_api);
            if (rc==PILOT_STATUS_OK && ack && !res && after==state) result=UIPC_ECHO_OK;
            else if (!ack) result=UIPC_ECHO_UNCERTAIN;
            else result=UIPC_ECHO_IO;
        }
    }
    char line[160];
    snprintf(line,sizeof line,"CP_UIPC_ECHO_V1 before=%d after=%d seq=%u ack=%d res=%u result=%d",
             state,after,seq,ack,res,result);
    if (pilot_log && pilot_log->print) pilot_log->print(line);
    atomic_store(&uipc_echo_result,result);
    return NULL;
}

static void run_uipc_job(PilotUiOption *o, atomic_int *slot,
                         void *(*worker)(void *), const char *idle_text,
                         const char *(*text)(int))
{
    int status=atomic_load(slot);
    o->action_text=idle_text;
    if (status==UIPC_JOB_IDLE) {
        if (!atomic_compare_exchange_strong(slot,&status,UIPC_JOB_BUSY)) return;
        pthread_t thread;
        if (pthread_create(&thread,NULL,worker,NULL)) {
            atomic_store(slot,UIPC_JOB_IDLE);
            o->action_text="Start failed";
            return;
        }
        pthread_detach(thread);
        for (int i=0;i<40 && atomic_load(slot)==UIPC_JOB_BUSY;++i) usleep(1000);
        status=atomic_load(slot);
    }
    if (status==UIPC_JOB_BUSY) { o->action_text="Checking..."; return; }
    if (status!=UIPC_JOB_IDLE && atomic_compare_exchange_strong(slot,&status,UIPC_JOB_IDLE))
        o->action_text=text(status);
}

static const char *uipc_probe_text(int status)
{
    switch (status) {
    case UIPC_PROBE_OK: return "Probe OK (7)";
    case UIPC_PROBE_REPLY: return "Unexpected reply";
    case UIPC_PROBE_NOT_READY: return "Bridge not ready";
    case UIPC_PROBE_NO_CP: return "CP unavailable";
    case UIPC_PROBE_NO_OSAL: return "No OSAL";
    default: return "No ACK/send fail";
    }
}
static const char *uipc_echo_text(int status)
{
    switch (status) {
    case UIPC_ECHO_OK: return "Echo OK unchanged";
    case UIPC_ECHO_NEED_PROBE: return "Run probe first";
    case UIPC_ECHO_NOT_READY: return "Bridge not ready";
    case UIPC_ECHO_SELECTOR: return "Selector unknown";
    case UIPC_ECHO_UNCERTAIN: return "Uncertain: no ACK";
    default: return "Echo rejected";
    }
}
static void uipc_probe_status(PilotUiOption *o,void *unused)
{
    (void)unused;
    run_uipc_job(o,&uipc_probe_result,uipc_probe_worker,"No target write",uipc_probe_text);
}
static void uipc_echo_status(PilotUiOption *o,void *unused)
{
    (void)unused;
    run_uipc_job(o,&uipc_echo_result,uipc_echo_worker,"Same bytes only",uipc_echo_text);
}
#ifdef FX30_LOG_LINK
#include "log_link.inc"
#endif
static PilotUiOption options[]={
#ifdef FX30_LOG_LINK
    {.label="Wi-Fi Log Start / Stop",.kind=PILOT_UI_OPT_ACTION,.action_text="10 min",.on_change=link_toggle},
    {.label="Wi-Fi Log Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=link_check},
#endif
    {.label="LCD Calibration Table",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=lcd},
    {.label="SDB Diagnostics",.kind=PILOT_UI_OPT_ACTION,.action_text="Log report",.on_change=sdb},
    {.label="Temperature (Highest Zone)",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=temperature},
    {.label="RAW Menu Slot",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=raw_slot},
    {.label="ADC14 Selector Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=adc_status},
    {.label="CP UIPC Bridge",.kind=PILOT_UI_OPT_ACTION,.action_text="Check",.on_change=uipc_status},
    {.label="CP UIPC Probe",.kind=PILOT_UI_OPT_ACTION,.action_text="No target write",.on_change=uipc_probe_status},
    {.label="ADC14 Echo Write Test",.kind=PILOT_UI_OPT_ACTION,.action_text="Same bytes only",.on_change=uipc_echo_status},
    {.label="Next Thermal Zone",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=temperature},
    {.label="Sensor Status",.kind=PILOT_UI_OPT_ACTION,.action_text="UPM check",.on_change=named_temp},
    {.label="Sensor Temperature",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=named_temp},
    {.label="Battery Temperature",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=named_temp},
    {.label="UPM Box Temperature",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=box_temperature},
    {.label="Temperature Display",.kind=PILOT_UI_OPT_ACTION,.action_text="OFF",.on_change=lv_temp_toggle},
    {.label="Sampled Peak",.kind=PILOT_UI_OPT_ACTION,.action_text="Read",.on_change=temperature},
};
__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    read_api.memory_read=api->memory_read;
    read_api.file=api->file;
    read_api.get_module_dir=api->get_module_dir;
    read_api.feature_flags=api->feature_flags;
    read_api.cp_mem=api->cp_mem;
    read_api.struct_size=sizeof read_api;
    read_api.abi_version=api->abi_version;
    diag_api=&read_api;
    pilot_log=api->log;
    return pilot_ui_register_options("pilot_checks.so",options,sizeof options/sizeof options[0]);
}
