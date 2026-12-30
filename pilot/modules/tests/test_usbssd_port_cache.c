/* Native cache layout fixture: regular temporary file only. */
#define _GNU_SOURCE
#include <assert.h>
#include <unistd.h>
#include <string.h>
static const char *link_dest;
static ssize_t test_link(const char *path,char *out,size_t cap)
{
    assert(!strcmp(path,"/proc/self/fd/4"));
    size_t len=strlen(link_dest);
    assert(len<cap);
    memcpy(out,link_dest,len);
    return (ssize_t)len;
}
#define readlink test_link
#include "../../tools/usbssd_port_cache.c"
#undef readlink
#include <stdlib.h>

static void put(int fd,off_t pos,uint64_t v,size_t n)
{
    assert(n<=8 && pwrite(fd,&v,n,pos)==(ssize_t)n);
}
int main(void)
{
    uint64_t routes[64]={0};
    char letters[39];
    assert(port_routes(routes,letters) && strlen(letters)==38 && strspn(letters,"-")==38);
    routes[2]=routes[26+12]=0x8000; /* mmcb */
    routes[0]=routes[26+35]=0x9000; /* NVMe */
    routes[4]=routes[26+26]=0xa000; /* sda */
    routes[9]=routes[26+18]=0xb000; /* partition */
    assert(port_routes(routes,letters) && letters[12]=='C' && letters[35]=='A' &&
           letters[26]=='E' && letters[18]=='J' && letters[11]=='-');
    routes[5]=routes[2]; assert(!port_routes(routes,letters)); routes[5]=0;
    routes[26+27]=routes[4]; assert(!port_routes(routes,letters)); routes[26+27]=0;
    routes[4]=0; assert(!port_routes(routes,letters)); routes[4]=0xa000;
    routes[0]=routes[26+35]=0x9001; assert(!port_routes(routes,letters));
    routes[0]=routes[26+35]=0; routes[5]=0xf000; assert(!port_routes(routes,letters));
    char out[256];
    assert(sdb_probe_main(NULL,"anything",out,sizeof out)<0);
    const char *path=getenv("PILOT_TEST_USBBUSPOWER");
    if (path) {
        int lib=open(path,O_RDONLY);
        assert(lib>=0 && fingerprint(lib,0)==1);
        close(lib);
    }
    const char *libs[]={getenv("PILOT_TEST_USBCONTROL"),getenv("PILOT_TEST_MWF")};
    for (int i=0;i<2;i++) if (libs[i]) {
        int lib=open(libs[i],O_RDONLY);
        assert(lib>=0 && arbitration_code(lib,0,i)==1);
        close(lib);
    }
    FILE *file=tmpfile(); assert(file);
    int fd=fileno(file);
    Cache a={0};
    assert(fingerprint(fd,0)<0 && !snapshot(fd,0,&a));
    const off_t obj=0x22000;
    put(fd,0x1b4c8,1,8); put(fd,0x1b4d0,obj,8);
    put(fd,obj+168,0x8876,8); put(fd,obj+176,4,4); put(fd,obj+192,0,8);
    link_dest="/dev/usb/buspwric"; assert(!snapshot(fd,0,&a));
    link_dest="/dev/usb/buspwr";
    assert(snapshot(fd,0,&a) && !a.accessor && !a.bus[1] && !a.power && !a.mv);
    assert(usbssd_power_cache_clear(&a));
    put(fd,obj+148,1,1);
    assert(snapshot(fd,0,&a) && a.comm_capable && !usbssd_power_cache_clear(&a));
    put(fd,obj+148,0,1); put(fd,obj+149,1,1);
    assert(snapshot(fd,0,&a) && a.suspend_supported && !usbssd_power_cache_clear(&a));
    put(fd,obj+128,2,4); put(fd,obj+132,1,1); put(fd,obj+136,3,4);
    put(fd,obj+140,1,4); put(fd,obj+144,2,4); put(fd,obj+150,5000,2);
    put(fd,obj+152,900,2); put(fd,obj+192,1234,8);
    assert(snapshot(fd,0,&a) && a.bus[1]==2 && a.valid[1] && a.type==3 && a.data==1 &&
           a.power==2 && a.mv==5000 && a.ma==900 && a.accessor==1234);
#define INVALID(off,bad,good,n) do { put(fd,obj+off,bad,n); assert(!snapshot(fd,0,&a)); put(fd,obj+off,good,n); } while(0)
    INVALID(120,3,0,4); INVALID(124,2,0,1); INVALID(136,8,3,4);
    INVALID(148,2,0,1); INVALID(149,2,1,1);
    INVALID(144,3,2,4); INVALID(168,0,0x8876,8); INVALID(176,-1,4,4);
#undef INVALID
    put(fd,0x1b4d0,obj+1,8); assert(!snapshot(fd,0,&a));
    put(fd,0x1b4d0,obj,8); put(fd,0x1b4c8,0,8); assert(!snapshot(fd,0,&a));
    assert(sdb_probe_main(NULL,"unsupported",NULL,0)<0);
    char report[512];
    assert(sdb_probe_main(NULL,"ap",report,sizeof report)==-31);
    Arbitration r={0};
    const off_t c=0x80000,m=0x90000;
    put(fd,0x30968,1,8); put(fd,0x30970,c,8);
    put(fd,c+0x100,m,8); put(fd,c+0x108,4,4); put(fd,c+0x10c,4,4);
    put(fd,0x63f90,0x67ec0,8); put(fd,0x68370,m,8);
    put(fd,m+0x24,0x96,4); put(fd,m+0x28,1,4);
    for (int i=1;i<=3;i++) put(fd,m+8*i,m+0x100*i,8);
    put(fd,m+0x318,0,4);
    assert(arbitration(fd,0,0,&r) && !r.used && r.config==4 && r.start==4);
    put(fd,m+0x2c,1,1); assert(!arbitration(fd,0,0,&r)); put(fd,m+0x2c,0,1);
    put(fd,m+0x20,1,4); assert(!arbitration(fd,0,0,&r)); put(fd,m+0x318,1,4);
    put(fd,m+0x118,2,4);
    assert(arbitration(fd,0,0,&r) && r.used==1 && r.count[0]==2);
    put(fd,0x68370,m+8,8); assert(!arbitration(fd,0,0,&r));
    fclose(file);
    puts("usbssd: native cache guard, buspwr fd and field bounds OK");
}
