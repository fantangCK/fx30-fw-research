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
    put(fd,obj+128,2,4); put(fd,obj+132,1,1); put(fd,obj+136,3,4);
    put(fd,obj+140,1,4); put(fd,obj+144,2,4); put(fd,obj+150,5000,2);
    put(fd,obj+152,900,2); put(fd,obj+192,1234,8);
    assert(snapshot(fd,0,&a) && a.bus[1]==2 && a.valid[1] && a.type==3 && a.data==1 &&
           a.power==2 && a.mv==5000 && a.ma==900 && a.accessor==1234);
#define INVALID(off,bad,good,n) do { put(fd,obj+off,bad,n); assert(!snapshot(fd,0,&a)); put(fd,obj+off,good,n); } while(0)
    INVALID(120,3,0,4); INVALID(124,2,0,1); INVALID(136,8,3,4);
    INVALID(144,3,2,4); INVALID(168,0,0x8876,8); INVALID(176,-1,4,4);
#undef INVALID
    put(fd,0x1b4d0,obj+1,8); assert(!snapshot(fd,0,&a));
    put(fd,0x1b4d0,obj,8); put(fd,0x1b4c8,0,8); assert(!snapshot(fd,0,&a));
    assert(sdb_probe_main(NULL,"unsupported",NULL,0)<0);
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
