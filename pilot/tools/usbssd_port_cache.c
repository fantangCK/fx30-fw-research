/* FX30 6.01, one-shot SDB diagnostic of the native USB power event cache.
 * Does not instantiate the singleton, call Sony methods, open USB devices,
 * take a resource, or report a policy/lease. No caller-selected addresses. */
#define _GNU_SOURCE
#include "../modules/sdb-fx30/sdb_debug_mod.h"
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

/* The camera predates the C23 scanf ABI. */
extern int camera_scan(const char *,const char *,...) __asm__("sscanf")
    __attribute__((format(scanf,2,3)));

static int copy_self(int fd,void *buf, uintptr_t addr, size_t n)
{
    return pread(fd,buf,n,(off_t)addr)==(ssize_t)n;
}

static uintptr_t module_base(const char *path,uintptr_t size)
{
    FILE *fp=fopen("/proc/self/maps","re");
    if (!fp) return 0;
    char line[512],name[128];
    uintptr_t base=0,lo,hi;
    while (fgets(line,sizeof line,fp)) {
        if (camera_scan(line,"%lx-%lx r-xp 00000000 %*s %*s %127s",&lo,&hi,name)!=3 ||
            strcmp(name,path)) continue;
        if (base || hi<=lo || hi-lo!=size) { base=0; break; }
        base=lo;
    }
    if (ferror(fp)) base=0;
    fclose(fp);
    return base;
}

typedef struct { unsigned off; uint32_t word; } Guard;
static int check_code(int fd,uintptr_t base,const Guard *guard,size_t count)
{
    for (size_t i=0;i<count;i++) {
        uint32_t word;
        if (!copy_self(fd,&word,base+guard[i].off,4)) return -6;
        if (word!=guard[i].word) return -10-(int)i;
    }
    return 1;
}
#define CHECK_CODE(fd,base,words) check_code(fd,base,words,sizeof(words)/sizeof *(words))
static int fingerprint(int fd,uintptr_t base)
{
    static const Guard guard[]={
        {0x4f50,0x9121d821},{0x4f58,0xf9005661},{0x4fe8,0xf00000b3},
        {0x4fec,0x91132260},{0x4ff8,0xf00000b4},{0x5008,0xd2801c00},
        {0x501c,0xf9026a95},{0x5024,0xf9426a80},{0x5208,0xf9006275},
        {0x5384,0xf900627f},{0x5bf8,0xb900b260},{0x6b10,0x3901f001},
        {0x6b18,0xb9007815},{0x6d30,0x291162d3},{0x6d34,0xb90092d7},
        {0x6d70,0x79012ec0},{0x6d80,0x790132c0},{0x6e10,0x91022260}
    };
    return CHECK_CODE(fd,base,guard);
}

/* Cross-check UsbControl's manager against MWF's global table. Counts
 * describe contention, never constitute permission to take the port. */
static int arbitration_code(int fd,uintptr_t base,int mwf)
{
    static const Guard controller[]={
        {0x15ac0,0xf00000d3},{0x15ac4,0x9125a260},{0x15ad0,0xf00000d4},
        {0x15af4,0xf904ba95},{0x15afc,0xf944ba80},{0x15570,0x528012c1},
        {0x15578,0xf9008293},{0x154c8,0xb9410801},{0x154cc,0xb9410c02},
        {0x15f88,0xb9411261},{0x17228,0xb9011660},{0x14940,0x39046260},
        {0x165ec,0xf9002260},
    };
    static const Guard manager[]={
        {0x3a7f0,0xb0000141},{0x3a7f4,0xf947c821},{0x3a7f8,0xf860d820},
        {0x397bc,0x29048801},{0x396c4,0xf9000674},{0x396d8,0xf9000a74},
        {0x396ec,0xf9000e74},{0x396f0,0xb900227f},{0x396fc,0x3900b27f},
        {0x3beb8,0xb900181f},
    };
    return mwf ? CHECK_CODE(fd,base,manager) : CHECK_CODE(fd,base,controller);
}

typedef struct {
    uintptr_t object,manager,list[3];
    uint64_t pending;
    uint32_t config,start,host,pause,used,count[3];
    unsigned char suspending;
} Arbitration;

static int pointer_ok(uintptr_t p)
{
    return p>=4096 && p<((uintptr_t)1<<48) && !(p&7);
}

static int arbitration(int fd,uintptr_t ctrl,uintptr_t mwf,Arbitration *r)
{
    uintptr_t cell[2],table,manager;
    if (!copy_self(fd,cell,ctrl+0x30968,sizeof cell) || cell[0]!=1 || !pointer_ok(cell[1])) return 0;
    r->object=cell[1];
    if (!copy_self(fd,&r->manager,r->object+0x100,8) || !pointer_ok(r->manager) ||
        !copy_self(fd,&table,mwf+0x63f90,8) || table!=mwf+0x67ec0 ||
        !copy_self(fd,&manager,table+0x96*8,8) || manager!=r->manager) return 0;
    uint32_t info[3]; unsigned char shadow;
    if (!copy_self(fd,info,manager+0x20,sizeof info) || info[1]!=0x96 || info[2]!=1 || info[0]>1 ||
        !copy_self(fd,&shadow,manager+0x2c,1) || shadow ||
        !copy_self(fd,r->list,manager+8,sizeof r->list)) return 0;
    r->used=info[0];
    for (unsigned i=0;i<3;i++) {
        if (!pointer_ok(r->list[i]) || !copy_self(fd,&r->count[i],r->list[i]+0x18,4)) return 0;
    }
    if (r->used!=r->count[2]) return 0;
    return copy_self(fd,&r->pending,r->object+0x40,8) &&
           copy_self(fd,&r->config,r->object+0x108,4) && copy_self(fd,&r->start,r->object+0x10c,4) &&
           copy_self(fd,&r->host,r->object+0x110,4) && copy_self(fd,&r->pause,r->object+0x114,4) &&
           copy_self(fd,&r->suspending,r->object+0x118,1) && r->suspending<=1;
}

typedef struct {
    uintptr_t object,accessor;
    int fd;
    uint32_t bus[2],type,data,power;
    uint16_t mv,ma;
    unsigned char valid[2];
} Cache;

static int snapshot(int fd,uintptr_t base,Cache *r)
{
    uintptr_t cell[2],tag;
    if (!copy_self(fd,cell,base+0x1b4c8,sizeof cell) || cell[0]!=1 || !cell[1] ||
        (cell[1]&7) || cell[1]>UINTPTR_MAX-224) return 0;
    uintptr_t obj=r->object=cell[1];
    if (!copy_self(fd,&tag,obj+168,8) || tag!=base+0x8876 ||
        !copy_self(fd,&r->fd,obj+176,4) || r->fd<0) return 0;
    char path[64],node[64];
    snprintf(path,sizeof path,"/proc/self/fd/%d",r->fd);
    ssize_t n=readlink(path,node,sizeof node);
    if (n!=sizeof "/dev/usb/buspwr"-1 || memcmp(node,"/dev/usb/buspwr",n)) return 0;
    unsigned char b[34];
    if (!copy_self(fd,b,obj+120,sizeof b) || !copy_self(fd,&r->accessor,obj+192,8)) return 0;
    for (int i=0;i<2;i++) {
        memcpy(&r->bus[i],b+8*i,4); r->valid[i]=b[8*i+4];
        if (r->bus[i]>2 || r->valid[i]>1) return 0;
    }
    memcpy(&r->type,b+16,4); memcpy(&r->data,b+20,4); memcpy(&r->power,b+24,4);
    memcpy(&r->mv,b+30,2); memcpy(&r->ma,b+32,2);
    return r->type<=7 && r->data<=2 && r->power<=2;
}

__attribute__((visibility("default")))
int sdb_probe_main(const PilotApi *api,const char *arg,char *out,size_t cap)
{
    (void)api;
    if (!out || !cap || (arg && *arg)) return -1;
    const char *power="/usr/lib/libUsbBusPower.so",*control="/usr/lib/libUsbControl.so",*mwf="/usr/lib/libMWF.so";
    uintptr_t base=module_base(power,0xb000),c=module_base(control,0x1f000),m=module_base(mwf,0x52000);
    Arbitration x,y;
    memset(&x,0,sizeof x); memset(&y,0,sizeof y);
    Cache a,b;
    memset(&a,0,sizeof a); memset(&b,0,sizeof b);
    if (!base || !c || !m) return -2;
    int fd=open("/proc/self/mem",O_RDONLY|O_CLOEXEC);
    if (fd<0) return -7;
    int rc=fingerprint(fd,base);
    if (rc==1 && (arbitration_code(fd,c,0)!=1 || arbitration_code(fd,m,1)!=1)) rc=-8;
    if (rc==1 && (!snapshot(fd,base,&a) || !arbitration(fd,c,m,&x) ||
                  !arbitration(fd,c,m,&y) || !snapshot(fd,base,&b))) rc=-3;
    if (rc==1 && (module_base(power,0xb000)!=base || module_base(control,0x1f000)!=c ||
                  module_base(mwf,0x52000)!=m)) rc=-9;
    close(fd);
    if (rc!=1) return rc;
    if (memcmp(&a,&b,sizeof a) || memcmp(&x,&y,sizeof x)) return -4;
    int n=snprintf(out,cap,"cache_only fd=%d accessor=%d vbus=%u:%u/%u:%u type=%u data=%u power=%u mv=%u ma=%u"
        " cfg=%x start=%x host=%x pending=%lu pause=%u suspend=%u mgr96=%u fifo=%u lifo=%u",
        a.fd,!!a.accessor,a.bus[0],a.valid[0],a.bus[1],a.valid[1],a.type,a.data,a.power,a.mv,a.ma,
        x.config,x.start,x.host,x.pending,x.pause,x.suspending,x.used,x.count[0],x.count[1]);
    return n>=0 && (size_t)n<cap ? 0 : -5;
}
