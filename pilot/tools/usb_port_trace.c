/* FX30 6.01: temporary, passive SDB MOD (never RUNSO or a startup module).
 * SDB serializes init/call/deinit. Keep one bounded joinable worker so an
 * Ethernet/Wi-Fi transition cannot interrupt collection. No USB commands,
 * card paths, mount calls, Sony callbacks, network requests or disk I/O. */
#define _GNU_SOURCE
#include "../modules/sdb-fx30/sdb_debug_mod.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef PILOT_TRACE_FIXTURE
#include "../modules/usbssd/usbssd_port_cache.inc"
#endif

#define EXPORTED __attribute__((visibility("default")))
static pthread_t worker;
static int started,trial;
static atomic_int stop,done,published;
static char rows[16][256];

/* Compare the entire two-line record: neither a prefix nor an unknown
 * device state is a valid observation. USB=1 can coexist with Host. */
static int parse_host(const char *s,ssize_t n)
{
    static const char shape[]="USB_HOST=0\nUSB=0\n";
    if (n!=(ssize_t)sizeof shape-1 || memcmp(s,"USB_HOST=",9) ||
        memcmp(s+10,"\nUSB=",5) || (s[15]!='0' && s[15]!='1') || s[16]!='\n') return -1;
    return s[9]=='0'?0:s[9]=='1'?1:-1;
}

static long long now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_BOOTTIME,&ts)) return -1;
    return (long long)ts.tv_sec*1000+ts.tv_nsec/1000000;
}

#ifdef PILOT_TRACE_FIXTURE
static int step;
static int host_bit(void) { return step>=2 && step<=6; }
static int sample(char *out,size_t cap,int h)
{
    return snprintf(out,cap,"H=%d/%d power=%d",h,h,h?2:0);
}
#else
static ssize_t extcon_read(const char *path,char *text,size_t size)
{
    int fd=open(path,O_RDONLY|O_CLOEXEC);
    if (fd<0) return -1;
    ssize_t n=read(fd,text,size);
    close(fd);
    return n;
}

static int host_bit(void)
{
    char text[128];
    ssize_t n=extcon_read("/sys/class/extcon/extcon0/state",text,sizeof text);
    return parse_host(text,n);
}

static int sample(char *out,size_t cap,int h)
{
    Cache a={0}; Arbitration x={0};
    if (h<0) return snprintf(out,cap,"extcon unavailable");
    int rc=usbssd_port_read(&a,&x),end=host_bit();
    if (rc || h!=end) return snprintf(out,cap,"H=%d/%d invalid rc=%d",h,end,rc);
    return snprintf(out,cap,"H=%d/%d cache vbus=%u:%u/%u:%u type=%u data=%u power=%u mv=%u ma=%u "
        "accessor=%d cfg=%x start=%x host=%x pending=%lu pause=%u suspend=%u mgr96=%u fifo=%u lifo=%u",
        h,end,a.bus[0],a.valid[0],a.bus[1],a.valid[1],a.type,a.data,a.power,a.mv,a.ma,
        !!a.accessor,x.config,x.start,x.host,x.pending,x.pause,x.suspending,x.used,x.count[0],x.count[1]);
}
#endif

static void *collect(void *unused)
{
    (void)unused;
    long long start=now_ms(),edge=start,entered=-1;
    int prev=-2,count=0,misses=0;
    unsigned next=0;
    const unsigned delay[]={500,3000,8000};
    /* 200 ms passive extcon checks, full cache only on edges and selected
     * offsets. No rescheduling beyond the overall deadline even on flaps. */
    for (int i=0;i<(trial?10:2400) && !atomic_load(&stop) && count<16;i++) {
        long long now=now_ms();
        if (start<0 || now<start || now-start>=(trial?2500:480000) ||
            (entered>=0 && now-entered>=90000)) break;
#ifdef PILOT_TRACE_FIXTURE
        step=i;
#endif
        int h=host_bit();
        if (h<0) misses++; else misses=0;
        int change=h!=prev;
        if (change) {
            edge=now; prev=h; next=0;
            if (h==1 && entered<0) entered=now;
        }
        if (change || (next<3 && now-edge>=delay[next])) {
            if (!change) next++;
            char text[224];
            int n=sample(text,sizeof text,h);
            if (n<0 || (size_t)n>=sizeof text) break;
            n=snprintf(rows[count],sizeof rows[count],"%lld %s\n",now,text);
            if (n<0 || (size_t)n>=sizeof rows[count]) break;
            atomic_store(&published,++count); /* published rows never change */
        }
        if ((entered>=0 && h==0 && now-edge>=8200) || misses>=3) break;
#ifdef PILOT_TRACE_FIXTURE
        usleep(1000);
#else
        usleep(200000);
#endif
    }
    atomic_store(&done,1);
    return NULL;
}

EXPORTED int sdb_mod_init(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    (void)api;
    if (started || !out || cap<16 || !arg || (strcmp(arg,"trial") && strcmp(arg,"observe"))) return -1;
#ifndef PILOT_TRACE_FIXTURE
    char name[64];
    static const char expected[]="soc:fusb_otg\n";
    if (extcon_read("/sys/class/extcon/extcon0/name",name,sizeof name)!=sizeof expected-1 ||
        memcmp(name,expected,sizeof expected-1)) return -2;
    Cache a; Arbitration x;
    if (host_bit()!=0 || usbssd_port_read(&a,&x) || a.power || a.data || a.type || a.mv || a.ma ||
        a.valid[0] || a.valid[1] || a.bus[0] || a.bus[1] || a.accessor || x.config || x.start || x.host ||
        x.pending || x.pause || x.suspending || x.used || x.count[0] || x.count[1] || host_bit()!=0) return -2;
#endif
    trial=!strcmp(arg,"trial");
    atomic_store(&stop,0); atomic_store(&done,0); atomic_store(&published,0);
    pthread_attr_t attr;
    if (pthread_attr_init(&attr)) return -3;
    int rc=pthread_attr_setstacksize(&attr,128*1024);
    if (!rc) rc=pthread_create(&worker,&attr,collect,NULL);
    pthread_attr_destroy(&attr);
    if (rc) return -4;
    started=1;
    strcpy(out,trial?"trial started":"observe started");
    return 0;
}

EXPORTED int sdb_mod_call(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    (void)api;
    if (!started || !arg || strcmp(arg,"read") || !out || !cap) return -1;
    int finished=atomic_load(&done),count=atomic_load(&published);
    int n=snprintf(out,cap,"cache_only done=%d rows=%d\n",finished,count);
    if (n<0 || (size_t)n>=cap) return -2;
    size_t pos=(size_t)n;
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
        if (pthread_join(worker,NULL)) return -1;
        started=0;
    }
    if (out && cap) snprintf(out,cap,"stopped");
    return 0;
}
