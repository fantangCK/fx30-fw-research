/* FX30 6.01 native USB event cache. Read-only, no Sony calls. A successful
 * observation is neither a policy readback nor a port lease. */
#pragma once
#include <stdint.h>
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

/* Bound the work of a manual refresh. One maps pass per endpoint for
 * all three objects. Reject aliases, deleted mappings and partial rows. */
static int port_modules(uintptr_t bases[3])
{
    static const char *const paths[]={"/usr/lib/libUsbBusPower.so","/usr/lib/libUsbControl.so","/usr/lib/libMWF.so"};
    static const uintptr_t sizes[]={0xb000,0x1f000,0x52000};
    FILE *fp=fopen("/proc/self/maps","re");
    if (!fp) return 0;
    char line[512],name[128],extra[2];
    unsigned rows=0,seen=0;
    while (fgets(line,sizeof line,fp)) {
        if (++rows>16384 || !strchr(line,'\n')) goto fail;
        if (!strstr(line," r-xp 00000000 ")) continue;
        for (unsigned i=0;i<3;i++) {
            if (!strstr(line,paths[i])) continue;
            uintptr_t lo,hi;
            if (camera_scan(line,"%lx-%lx r-xp 00000000 %*s %*s %127s%1s",&lo,&hi,name,extra)!=3 ||
                strcmp(name,paths[i]) || (seen&(1u<<i)) || !lo || hi<=lo || hi-lo!=sizes[i]) goto fail;
            bases[i]=lo;
            seen|=1u<<i;
        }
    }
    if (ferror(fp)) goto fail;
    fclose(fp);
    return seen==7;
fail:
    fclose(fp);
    return 0;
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
        {0x6d48,0x390252c0},{0x6d60,0x390256c0},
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
    unsigned char valid[2],comm_capable,suspend_supported;
} Cache;

/* Only meaningful after a successful double read. In particular a zero
 * MWF user count does not clear a lingering native Source event. */
static inline int usbssd_power_cache_clear(const Cache *a)
{
    return !a->accessor && !a->power && !a->type && !a->data && !a->mv && !a->ma &&
           !a->comm_capable && !a->suspend_supported &&
           !a->valid[0] && !a->valid[1] && !a->bus[0] && !a->bus[1];
}

/* Stricter than IsSinkReady: also require the observed UFP data role.
 * This is an event cache, not a voltage measurement or charging status. */
static inline int usbssd_sink_cache(const Cache *a)
{
    return !a->valid[0] && !a->bus[0] && a->valid[1]==1 && a->bus[1]==2 &&
           a->power==1 && a->data==1 && a->type>=2 && a->type<=6 && a->mv>=5000 && a->ma>=500;
}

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
    r->comm_capable=b[28]; r->suspend_supported=b[29];
    memcpy(&r->mv,b+30,2); memcpy(&r->ma,b+32,2);
    return r->type<=7 && r->data<=2 && r->power<=2 && r->comm_capable<=1 && r->suspend_supported<=1;
}

static int usbssd_port_read(Cache *cache,Arbitration *arb)
{
    uintptr_t start[3],end[3];
    if (!port_modules(start)) return -2;
    uintptr_t base=start[0],c=start[1],m=start[2];
    Arbitration x,y;
    memset(&x,0,sizeof x); memset(&y,0,sizeof y);
    Cache a,b;
    memset(&a,0,sizeof a); memset(&b,0,sizeof b);
    int fd=open("/proc/self/mem",O_RDONLY|O_CLOEXEC);
    if (fd<0) return -7;
    int rc=fingerprint(fd,base);
    if (rc==1 && (arbitration_code(fd,c,0)!=1 || arbitration_code(fd,m,1)!=1)) rc=-8;
    if (rc==1 && (!snapshot(fd,base,&a) || !arbitration(fd,c,m,&x) ||
                  !arbitration(fd,c,m,&y) || !snapshot(fd,base,&b))) rc=-3;
    if (rc==1 && (!port_modules(end) || memcmp(start,end,sizeof start))) rc=-9;
    close(fd);
    if (rc!=1) return rc;
    if (memcmp(&a,&b,sizeof a) || memcmp(&x,&y,sizeof x)) return -4;
    *cache=a;
    *arb=x;
    return 0;
}

static inline int usbssd_ps1008_power(const Cache *a)
{
    return a->valid[0]==1 && a->bus[0]==1 && !a->valid[1] && !a->bus[1] &&
           a->type==7 && a->data==2 && a->power==2 && a->mv==5000 && a->ma==900;
}

static inline int usbssd_arb_busy(const Cache *a,const Arbitration *x)
{
    return a->accessor || x->config || x->start || x->pending || x->pause ||
           x->suspending || x->count[0] || x->count[1];
}
