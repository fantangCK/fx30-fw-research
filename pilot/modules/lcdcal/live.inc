// SPDX-License-Identifier: GPL-3.0-only
/* FX30 6.01 lab only. One explicit request, one worker, no automatic replay.
 * Never hold the modified source for the duration of the visual comparison. */
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <unistd.h>

#define LIVE_MATRIX (0x1d69ee8u+0x54d4u)
#define LIVE_PENDING 0x1d9a3e0u
static PilotStatus (*cp_patch)(uint64_t,const void *,const void *,size_t);
typedef struct {
    uintptr_t base;
    int64_t armed;
    unsigned (*frames)(void);
    int (*menu)(void);
    Calibration original;
    uint8_t aux[21];
    int params[PARAMS],probe;
} LiveJob;
enum { TRIAL_STILL,PROBE_STILL,PROBE_MOVIE,PROBE_PHOTO };
static LiveJob live_job;
/* Published only when the worker releases live_busy. UI owns all menu text. */
static Simulation live_sample;
static uint32_t live_sid;
static atomic_int live_busy,live_cancel,live_status;
static int64_t live_checked=-1; /* Protected by live_busy: one probe per attempt. */
enum { LV_OFF,LV_WAIT,LV_OBSERVED,LV_NO_VIEW,LV_REJECT,LV_REQUEST,LV_DONE,
       LV_STOPPED,LV_LOCKED,LV_NO_BASE,LV_UNAVAILABLE,LV_RED_ONLY,LV_PROBE_FIRST,LV_SAVE_FIRST,
       LV_MOVIE,LV_PHOTO,LV_WAIT_MOVIE,LV_WAIT_PHOTO,LV_WRONG_TOP };
static const char *const live_labels[]={"Off","Exit to still LV","Still LV seen","View not seen",
    "Source rejected","Refresh sent","Stock requested","Trial stopped","Locked: check LCD",
    "Need LCD base","Lab unavailable","Red only: 1-6","Check LV first","Save first",
    "Movie LV seen","Single photo seen","Exit to movie LV","Open one photo","Top layer mismatch"};
#ifndef LIVE_NOW
static int64_t live_ms(void)
{
    struct timespec t;
    return clock_gettime(CLOCK_BOOTTIME,&t)?-1:(int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
#define LIVE_NOW() live_ms()
#define LIVE_SLEEP(ms) usleep((ms)*1000u)
#endif
/* FX30 6.01 stock AP. Match the full typed descriptor (id,kind), not
 * just a model address. The three output descriptors are in lcd_standby. */
static const struct { uint32_t desc,id,cell,value,size,kind,photo; } live_fields[]={
    {0x4a483a8,1,0x8220558,0,4,0,2},{0x4a483d0,2,0x822056c,3,4,0,3},
    {0x4a483f8,3,0x8220580,0,4,0,1},{0x4a48420,4,0x8220590,1,4,0,0},
    {0x4a48448,5,0x82205a0,1,4,0,2},{0x4a48470,6,0x82205b4,0,4,0,0},
    {0x4a484e8,9,0x82205e4,0,4,0,1},{0x4a48790,0x1a,0x8224714,0,4,0,0},
    {0x4a4ac70,0x12c,0x822a068,0,4,0,1},{0x4a4afe0,0x142,0x822ad98,2,4,0,4},
    {0x4a4b030,0x144,0x822adc0,0,4,0,0},{0x4a4d498,0x263,0x823092c,0,4,0,0},
    {0x4a54f68,0x5d4,0x832097c,1,4,0,1},{0x4a56598,0x683,0x83219fc,2,4,0,2},
    {0x4a4e028,0x2af,0x8230d84,0,1,2,0},{0x4a4e050,0x2b0,0x8230d8c,0,4,4,0},
    {0x4a4df10,0x2a8,0x8230d34,0,1,2,0},
    /* The following four fields are playback-only vetoes. */
    {0x4a4d088,0x249,0x8230788,0,4,0,1},{0x4a4d358,0x25b,0x82308a8,0,4,0,1},
    {0x4a4d3f8,0x25f,0x82308e8,0,4,0,1},{0x4a58c08,0x799,0x8322bb4,0,4,0,0}
};
static const struct { uint32_t va,words[4]; } live_code[]={
    {0x2191ad0,{0x941ed715,0xaa0003f8,0x941ed718,0xaa0003f7}},
    {0x2191ae0,{0xaa1303e0,0x52800021,0x97ff8703,0xb9007ba0}},
    {0x2191b0c,{0xb90002e0,0xb9000300,0x52820360,0x94172314}},
    {0x2173720,{0xf9400001,0xf9400c21,0xd61f0020,0xd1006021}},
    {0x2947724,{0xb002c6c0,0x91150000,0x91452000,0x913dc000}},
    {0x2947738,{0xb002c6c0,0x91150000,0x91452000,0x913dd000}},
    {0x20ae024,{0xa9bc7bfd,0x910003fd,0xa90153f3,0xaa0003f3}},
    {0x2d8c384,{0x94010e38,0xb94063a0,0x34000d40,0xb0005cc0}},
    {0x2dcfc8c,{0x940069ba,0xa94153f3,0x52800261,0xa8c27bfd}}
};
static int live_identity(uintptr_t base)
{
    if(!lcd_standby(base)) return 0;
    for(size_t i=0;i<sizeof live_code/sizeof *live_code;i++) {
        uint32_t code[4];
        if(observer.memory_read(base+live_code[i].va,code,sizeof code) ||
           memcmp(code,live_code[i].words,sizeof code)) return 0;
    }
    return 1;
}
/* process_event publishes both words after selecting the top presenter.
 * These are sampled hints. Never chase presenter pointers from a worker. */
static int live_top(uintptr_t base,uint32_t *sid)
{
    uint64_t d[5]; uint32_t pair[2];
    if(observer.memory_read(base+0x4a628e8,d,sizeof d) || d[0]!=0x10000101bull ||
       d[3]!=0x148f70 || d[4]!=4 || observer.memory_read(base+0x83694b0,pair,sizeof pair) ||
       pair[0]!=pair[1] || pair[0]>=0x407) return 0;
    *sid=pair[0]; return 1;
}
static int live_ap(uintptr_t base,int probe,int recovery,uint32_t *sid)
{
    uint32_t before,after;
    if(!lcd_standby(base) || !live_top(base,&before)) return 0;
    if(probe==PROBE_PHOTO ? (before!=0x20 && before!=0x23 && before!=0x25) : before!=0) return 0;
    for(size_t i=0;i<sizeof live_fields/sizeof *live_fields;i++) {
        uint32_t id=live_fields[i].id;
        if(recovery && id==9) continue; /* overlay only, still require top 0 and the same LCD layout */
        if(probe!=PROBE_PHOTO && (id==0x249 || id==0x25b || id==0x25f || id==0x799)) continue;
        uint64_t d[5],key=((uint64_t)live_fields[i].kind<<32)|id;
        uint32_t v=0,want=probe==PROBE_PHOTO?live_fields[i].photo:live_fields[i].value;
        if(probe==PROBE_MOVIE && id==0x142) want=3;
        if(observer.memory_read(base+live_fields[i].desc,d,sizeof d) || d[0]!=key ||
           d[3]!=live_fields[i].cell-0x8220540 || d[4]!=live_fields[i].size ||
           observer.memory_read(base+live_fields[i].cell,&v,live_fields[i].size) || v!=want) return 0;
    }
    if(!live_top(base,&after) || before!=after) return 0;
    if(sid) *sid=after;
    return 1;
}
static int live_view(const LiveJob *j)
{
    return live_ap(j->base,TRIAL_STILL,0,NULL) && !j->menu();
}
static int live_baseline(LiveJob *j)
{
    /* Independent capture from an unmodified still view, not a table inferred
     * from a digest prefix or generated by the worker itself. */
    uint8_t buf[342]; size_t n=0;
    _Static_assert(sizeof(Calibration)==312,"LCD baseline ABI");
    if(!files || files->struct_size<offsetof(PilotFileApi,write_bytes) || !files->read_bytes ||
       files->read_bytes(files,"lcd_live.bin",buf,sizeof buf,&n) || n!=341 ||
       memcmp(buf,"FX30LV01",8)) return 0;
    memcpy(&j->original,buf+8,312); memcpy(j->aux,buf+320,21);
    return lcd_source_valid(&j->original);
}
static int live_tuning(const int *v)
{
    for(int i=0;i<PARAMS;i++) if(i!=RED && v[i]) return 0;
    return v[RED] && v[RED]>=-6 && v[RED]<=6;
}
static int live_sample_matches(const LcdSample *expected,int allow_busy,uint32_t want_extra)
{
    uint32_t extra;
    LcdSample s;
    if(cp_reader(0x1d9a708,&extra,4) || extra!=want_extra || !lcd_sample_pending(cp_reader,&s,allow_busy)) return 0;
    s.pending=0;
    return !memcmp(&s,expected,sizeof s);
}
static int live_same(const LcdSample *expected,int allow_busy)
{
    return live_sample_matches(expected,allow_busy,0);
}
static int live_request(void)
{
    const uint32_t idle=0,request=1;
    if(cp_patch(LIVE_PENDING,&idle,&request,4)) return 0;
    int64_t start=LIVE_NOW();
    for(int i=0;i<25 && start>=0;i++) {
        uint32_t pending;
        LIVE_SLEEP(4);
        int64_t now=LIVE_NOW();
        if(now<start || now-start>150 || cp_reader(LIVE_PENDING,&pending,4) || pending>1) return 0;
        if(!pending) return 1; /* Observed idle only, not a panel receipt. */
    }
    return 0;
}
static int live_run(const LiveJob *j)
{
    int64_t start=j->armed,now=LIVE_NOW();
    if(start<0 || now<start || now-start>500) return LV_NO_VIEW;
    if(!j->menu || (!j->frames && j->probe!=PROBE_PHOTO)) return LV_UNAVAILABLE;
    if(!live_identity(j->base) || (unsigned)j->probe>PROBE_PHOTO) return LV_REJECT;
    int photo=j->probe==PROBE_PHOTO;
    unsigned last=photo?0:j->frames(),updates=0;
    uint32_t sid=UINT32_MAX,current;
    for(int i=0;i<200;i++) {
        if(atomic_load(&live_cancel)) return LV_STOPPED;
        LIVE_SLEEP(50);
        int64_t previous=now; now=LIVE_NOW();
        if(now<previous || now-previous>500 || now-start>=10000) return LV_NO_VIEW;
        unsigned next=photo?0:j->frames();
        if(j->menu() || !live_ap(j->base,j->probe,0,&current)) updates=0;
        else {
            if(current!=sid) { sid=current; updates=0; }
            /* Photo playback has no LV hook: three stable samples, not LV ticks. */
            if((photo || next!=last) && ++updates>=(photo?3u:2u)) break;
        }
        last=next;
    }
    if(updates<(photo?3u:2u) || j->menu()) return LV_NO_VIEW;
    if(atomic_load(&live_cancel)) return LV_STOPPED;
    LcdSample stock;
    Calibration base,target;
    if(!lcd_snapshot(cp_reader,&base,&stock) ||
       !live_sample_matches(&stock,0,j->probe==PROBE_MOVIE?2:0)) return LV_REJECT;
    if(!live_ap(j->base,j->probe,0,&current) || current!=sid || j->menu()) return LV_WRONG_TOP;
    if(atomic_load(&live_cancel)) return LV_STOPPED;
    if(j->probe) {
        if(!simulate(&base,j->params,&live_sample)) return LV_REJECT;
        int64_t done=LIVE_NOW();
        if(done<now || done-now>500 || done-start>=10000) return LV_NO_VIEW;
        if(atomic_load(&live_cancel)) return LV_STOPPED;
        live_sid=sid;
        if(j->probe==PROBE_STILL) live_checked=done;
        return photo?LV_PHOTO:j->probe==PROBE_MOVIE?LV_MOVIE:LV_OBSERVED;
    }
    if(!live_tuning(j->params) || memcmp(&base,&j->original,sizeof base) ||
       memcmp(stock.raw+0x26,j->aux,sizeof j->aux) || !lcd_convert(&base,j->params,&target) ||
       base.matrix[0]!=512 || target.matrix[0]==512 ||
       memcmp((uint8_t *)&base+2,(uint8_t *)&target+2,sizeof base-2)) return LV_REJECT;
    LcdSample trial=stock;
    memcpy(trial.raw,target.matrix,2);
    if(!live_same(&stock,0) || !live_view(j) || atomic_load(&live_cancel)) return LV_REJECT;
    int64_t ready=LIVE_NOW();
    if(ready<now || ready-now>250 || ready-start>=10000) return LV_REJECT;
    PilotStatus rc=cp_patch(LIVE_MATRIX,stock.raw,trial.raw,4);
    /* A failed DMA or verify can still leave our target in RAM. Never undo
     * a conflict, mixed image or a change of source ownership. */
    if(rc==PILOT_STATUS_CONFLICT) return LV_REJECT;
    if(rc && live_same(&stock,0)) return LV_REJECT;
    int eligible=!rc && live_same(&trial,0) && live_view(j) && !atomic_load(&live_cancel);
    int64_t posted=LIVE_NOW();
    int sent=eligible && posted>=ready && posted-ready<300 && live_request();
    if(!live_same(&trial,1)) return LV_LOCKED;
    int64_t restore=LIVE_NOW();
    if(restore<ready || restore-ready>500) return LV_LOCKED;
    PilotStatus undone=cp_patch(LIVE_MATRIX,trial.raw,stock.raw,4);
    if(!live_same(&stock,0) || undone) return LV_LOCKED;
    /* Source is stock again. Do not continuously force a refresh if the
     * native driver reloads it earlier than the 3 second comparison. */
    /* A lost acknowledgment can mean the driver already consumed the
     * request before SDK verification. Ask for stock promptly if still safe,
     * but latch the error even if that second request appears to succeed. */
    if(sent) atomic_store(&live_status,LV_REQUEST);
    start=LIVE_NOW();
    if(start<ready || start-ready>500) return LV_LOCKED;
    int stopped=0;
    now=start;
    for(int i=0;sent && i<60;i++) {
        if(atomic_load(&live_cancel) || !live_view(j)) { stopped=1; break; }
        LIVE_SLEEP(50);
        int64_t previous=now; now=LIVE_NOW();
        if(now<previous || now-previous>500 || now-start>3500) return LV_LOCKED;
        if(now-start>=3000) break;
    }
    /* Menu entry may have stopped the trial. Never reapply a target there.
     * Request a stock refresh only on the same idle LCD path. */
    if(!live_ap(j->base,TRIAL_STILL,1,NULL) || !live_same(&stock,0) || !live_ap(j->base,TRIAL_STILL,1,NULL)) return LV_LOCKED;
    int64_t finish=LIVE_NOW();
    if(finish<start || finish-start>3500 || !live_request() || !live_same(&stock,0) || !sent) return LV_LOCKED;
    return stopped?LV_STOPPED:LV_DONE;
}
static void *live_worker(void *unused)
{
    (void)unused;
    int result=live_run(&live_job);
    if(result!=LV_OBSERVED || atomic_load(&live_cancel)) live_checked=-1;
    atomic_store(&live_status,result);
    atomic_store(&live_busy,0);
    return NULL;
}
static void live_start(const Profile *p,int probe)
{
    if(atomic_exchange(&live_busy,1)) return;
    clear_check("Read only");
    int64_t checked=live_checked;
    live_checked=-1;
    int status=LV_UNAVAILABLE;
    int disk[PARAMS];
    if(atomic_load(&live_status)==LV_LOCKED) status=LV_LOCKED;
    else if(layer || session.id || chart[SHOW].value || !p->state) status=LV_REJECT;
    else if(!cp_reader || !observer.memory_read || (!probe && !cp_patch)) status=LV_UNAVAILABLE;
    else if(!probe && (p->state!=PRESENT || memcmp(p->saved,p->edit,sizeof p->edit) ||
            read_profile(opts[SLOT].value,disk)!=PRESENT || memcmp(disk,p->saved,sizeof disk))) status=LV_SAVE_FIRST;
    else if(!probe && !live_tuning(p->edit)) status=LV_RED_ONLY;
    else {
        live_job=(LiveJob){.base=fx_photo_appfw_base(),.probe=probe,
                           .menu=dlsym(RTLD_DEFAULT,"pilot_fx30_lcd_menu_v1"),
                           .frames=dlsym(RTLD_DEFAULT,"pilot_fx30_lcd_updates_v1")};
        memcpy(live_job.params,p->edit,sizeof p->edit);
        int baseline_ok=probe || live_baseline(&live_job);
        live_job.armed=LIVE_NOW();
        if(!baseline_ok) status=LV_NO_BASE;
        else if(!probe && (checked<0 || live_job.armed<checked || live_job.armed-checked>60000 || atomic_load(&live_cancel)))
            status=LV_PROBE_FIRST;
        else if(live_job.base && live_job.menu && (probe==PROBE_PHOTO || live_job.frames)) {
            pthread_t thread;
            atomic_store(&live_cancel,0); atomic_store(&live_status,probe==PROBE_PHOTO?LV_WAIT_PHOTO:probe==PROBE_MOVIE?LV_WAIT_MOVIE:LV_WAIT);
            if(!pthread_create(&thread,NULL,live_worker,NULL)) { pthread_detach(thread); return; }
        }
    }
    atomic_store(&live_status,status); atomic_store(&live_busy,0);
}
static int live_action(PilotUiOption *o,const Profile *p)
{
    if(o==scope) {
        clear_check("Read only");
        if(atomic_exchange(&live_busy,1)) return 1;
        int status=atomic_load(&live_status);
        if((status==LV_OBSERVED || status==LV_MOVIE || status==LV_PHOTO) &&
           !atomic_load(&live_cancel) && p->state && !memcmp(p->edit,live_job.params,sizeof p->edit)) {
            scope[0].action_text=status==LV_OBSERVED?"Still 00":status==LV_MOVIE?"Movie 00":
                live_sid==0x20?"Photo 20":live_sid==0x23?"Photo 23":"Photo 25";
            display_simulation(&live_sample);
        } else scope[0].action_text="No sample";
        atomic_store(&live_busy,0);
        return 1;
    }
    if(o==scope+1) return atomic_load(&live_busy)!=0;
    if(o==live_menu) live_start(p,PROBE_STILL);
    else if(o==live_menu+4) live_start(p,PROBE_MOVIE);
    else if(o==photo_menu) live_start(p,PROBE_PHOTO);
    else if(o==live_menu+1) {
        int confirm=o->value; o->value=0;
        if(confirm==1) live_start(p,0);
        else { atomic_store(&live_cancel,1); clear_check("Read only"); }
    } else if(o!=live_menu+2 && o!=photo_menu+1) {
        atomic_store(&live_cancel,1);
        clear_check("Read only");
        if(o!=live_menu+3 && o!=photo_menu+2) return 0;
    }
    photo_menu[1].action_text=live_menu[2].action_text=live_labels[atomic_load(&live_status)];
    return 1;
}
