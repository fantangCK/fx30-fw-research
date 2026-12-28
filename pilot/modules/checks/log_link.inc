/* FX30 opt-in, outbound-only Pilot diagnostics. No request parser or remote controls. */
#include <arpa/inet.h>
#include <curl/curl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <time.h>
#include <stddef.h>

static const char *const sources[]={"log.txt","fuse.log","modules/pilot_raw/module.log",
    "modules/pilot_looks/module.log","modules/pilot_videomodel/module.log",
    "modules/pilot_burst/module.log","modules/pilot_fan/module.log","modules/pilot_cardspeed/module.log"};
enum { TAIL=8192, NSRC=sizeof sources/sizeof sources[0] };
static struct {
    int (*open)(const char *,void **,int);
    int (*read)(void *,void *,size_t);
    int (*seek)(void *,int64_t,int,int64_t *);
    int (*close)(void *);
    char drive;
} fs;
static atomic_int running;
static _Atomic(const char *) link_state="Off";
static unsigned char packet[256+NSRC*(4+TAIL)];
static int log_tail(unsigned i,unsigned char *out)
{
    char path[96]; void *file=NULL;
    snprintf(path,sizeof path,"%c:/pilot/%s",fs.drive,sources[i]);
    if (fs.open(path,&file,1) || !file) return 0;
    int64_t len=0,pos=0; int size=0;
    if (!fs.seek(file,0,2,&len) && len>0) {
        int64_t start=len>TAIL ? len-TAIL : 0;
        if (!fs.seek(file,start,0,&pos) && pos==start) {
            int n=fs.read(file,out,(size_t)(len-start));
            if (n>0 && n<=len-start) size=n;
        }
    }
    fs.close(file); return size;
}
static size_t snapshot(void)
{
    /* Only sample the UI-thread result. Never invoke firmware UI callbacks here. */
    int value=last_slot, slot=value<0 ? -1 : value/32, mask=value<0 ? -1 : value%32;
    int (*status)(void)=(int (*)(void))dlsym(RTLD_DEFAULT,"pilot_raw_status_v1");
    int n=snprintf((char *)packet,256,"FX30L1 AP cached visible387=%d mask387=%d CP ADC14 cached: %s\n",
                   slot,mask,status ? adc_status_text(status()) : "unavailable");
    if (n<1 || n>=256) return 0;
    size_t used=(size_t)n;
    for (unsigned i=0;i<NSRC;i++) {
        int size=log_tail(i,packet+used+4);
        uint32_t net=htonl((unsigned)size); memcpy(packet+used,&net,4); used+=4+size;
    }
    return used;
}
static size_t discard(char *p,size_t size,size_t n,void *ctx)
{ (void)p;(void)size;(void)n;(void)ctx;return 0; } /* 204 only */
static int configure(CURL *c,char *conf,struct curl_slist **headers)
{
    char *ip=strsep(&conf,"\n"),*key=strsep(&conf,"\n"),*pin=strsep(&conf,"\n");
    struct in_addr addr;
    if (!ip || inet_pton(AF_INET,ip,&addr)!=1 || !key || strlen(key)!=64 ||
        strspn(key,"0123456789abcdef")!=64 || !pin || strlen(pin)!=52 ||
        strncmp(pin,"sha256//",8) || strspn(pin+8,"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=")!=44 ||
        !conf || strncmp(conf,"-----BEGIN CERTIFICATE-----",27)) return 0;
    uint32_t host=ntohl(addr.s_addr);
    if ((host>>24)!=10 && (host>>20)!=0xac1 && (host>>16)!=0xc0a8
#ifdef LOG_LINK_HOST_TEST
        && host!=0x7f000001
#endif
    ) return 0;
    char url[80],auth[96];
    snprintf(url,sizeof url,"https://%s:8768/pilot",ip);
    snprintf(auth,sizeof auth,"Authorization: Bearer %s",key);
    *headers=curl_slist_append(NULL,auth); if (!*headers) return 0;
    struct curl_slist *next=curl_slist_append(*headers,"Content-Type: application/octet-stream");
    if (!next) return 0;
    *headers=next;
    next=curl_slist_append(*headers,"Expect:");
    if (!next) return 0;
    *headers=next;
    struct curl_blob ca={conf,strlen(conf),CURL_BLOB_COPY};
#define SET(k,v) do { if (curl_easy_setopt(c,CURLOPT_##k,v)!=CURLE_OK) return 0; } while (0)
    SET(URL,url); SET(PROXY,""); SET(FOLLOWLOCATION,0L); SET(NOSIGNAL,1L);
    SET(CONNECTTIMEOUT_MS,1500L); SET(TIMEOUT_MS,3000L); SET(HTTPHEADER,*headers);
    SET(CAINFO_BLOB,&ca); SET(PINNEDPUBLICKEY,pin); SET(SSL_VERIFYPEER,1L); SET(SSL_VERIFYHOST,2L);
    SET(SSLVERSION,(long)CURL_SSLVERSION_TLSv1_2); SET(WRITEFUNCTION,discard);
    SET(POSTFIELDS,packet);
#undef SET
    return 1;
}
static int send_once(CURL *c)
{
    size_t n=snapshot();long status=0;
    if (!n || curl_easy_setopt(c,CURLOPT_POSTFIELDSIZE,(long)n)) return 0;
    CURLcode rc=curl_easy_perform(c);
    if (rc==CURLE_WRITE_ERROR) return 0; /* non-empty error response */
    if (rc) return -(int)rc;
    return !curl_easy_getinfo(c,CURLINFO_RESPONSE_CODE,&status) && status==204;
}
static long long boot_seconds(void)
{
    struct timespec t; return clock_gettime(CLOCK_BOOTTIME,&t) ? -1 : t.tv_sec;
}
static void *link_worker(void *unused)
{
    (void)unused;
    char conf[4096]={0},dir[128]={0}; size_t len=0;
    CURL *c=NULL; struct curl_slist *headers=NULL;
    const PilotFileApi *file=diag_api->file;
    const char *result="Pair first";
    if (!file || file->struct_size<offsetof(PilotFileApi,read_bytes)+sizeof(file->read_bytes) || !file->read_bytes ||
        file->read_bytes(file,"loglink.cfg",conf,sizeof conf-1,&len)!=PILOT_STATUS_OK ||
        len>=sizeof conf || memchr(conf,0,len)) goto done;
    result="No Fsys";
    fs.open=dlsym(RTLD_DEFAULT,"Fsys_Open");fs.read=dlsym(RTLD_DEFAULT,"Fsys_Read");
    fs.seek=dlsym(RTLD_DEFAULT,"Fsys_Seek");fs.close=dlsym(RTLD_DEFAULT,"Fsys_Close");
    if (!fs.open || !fs.read || !fs.seek || !fs.close || !diag_api->get_module_dir ||
        diag_api->get_module_dir("pilot_checks",dir,sizeof dir)!=PILOT_STATUS_OK ||
        dir[0]<'A' || dir[0]>'Z' || dir[1]!=':') goto done;
    fs.drive=dir[0]; result="Pairing error";
    c=curl_easy_init(); if (!c || !configure(c,conf,&headers)) goto done;
    long long start=boot_seconds(),last=start; result="Off";
    for (int failures=0;running==1;) {
        long long now=boot_seconds();
        if (start<0 || now<last || now-last>25 || now-start>=600) break;
        last=now;
        int rc=send_once(c);
        link_state=rc==1 ? "Sending" : rc==-60 || rc==-90 ? "TLS rejected" : rc==0 ? "PC rejected" : "No connection";
        failures=rc==1 ? 0 : failures+1;
        if (failures>=4) {result=link_state;break;}
        for (int i=0;i<(failures ? 10 : 5) && running==1;i++) sleep(1);
    }
done:
    if (c) curl_easy_cleanup(c);
    curl_slist_free_all(headers);
    link_state=result;running=0;return NULL;
}
static void link_toggle(PilotUiOption *o,void *user)
{
    (void)user; int idle=0;
    if (atomic_compare_exchange_strong(&running,&idle,1)) {
        link_state="Starting"; pthread_t t;
        if (pthread_create(&t,NULL,link_worker,NULL)) {link_state="Start failed";running=0;}
        else pthread_detach(t);
    } else { int active=1; atomic_compare_exchange_strong(&running,&active,2); }
    o->action_text=running==2 ? "Stopping" : link_state;
}
static void link_check(PilotUiOption *o,void *user)
{ (void)user;o->action_text=link_state; }
