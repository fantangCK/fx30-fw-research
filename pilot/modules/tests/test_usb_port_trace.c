/* Offline tests for the temporary SDB MOD observer. No camera or USB I/O. */
#define _GNU_SOURCE
#define PILOT_TRACE_FIXTURE
#include "../../tools/usb_port_trace.c"
#include <assert.h>

int main(void)
{
    char out[8192];
    assert(parse_host("USB_HOST=0\nUSB=0\n",17)==0);
    assert(parse_host("USB_HOST=0\nUSB=1\n",17)==0);
    assert(parse_host("USB_HOST=1\nUSB=1\n",17)==1);
    assert(parse_host("USB_HOST=1\nUSB=0\n",17)==1);
    assert(parse_host("USB_HOST=1\nUSB=0\n!",18)<0);
    assert(parse_host("USB_HOST=1\nUSB=2\n",17)<0);
    assert(parse_host("USB_HOST=?\nUSB=1\n",17)<0);
    assert(parse_host("",-1)<0);
    assert(sdb_mod_init(NULL,"write",out,sizeof out)<0);
    assert(sdb_mod_call(NULL,"read",out,sizeof out)<0);
    assert(!sdb_mod_init(NULL,"trial",out,sizeof out));
    assert(sdb_mod_init(NULL,"observe",out,sizeof out)<0);
    assert(sdb_mod_call(NULL,"start",out,sizeof out)<0);
    for (int i=0;i<50 && !atomic_load(&done);i++) usleep(10000);
    assert(atomic_load(&done));
    assert(!sdb_mod_call(NULL,"read",out,sizeof out));
    assert(strstr(out,"done=1") && strstr(out,"H=0/0") && strstr(out,"H=1/1") && strstr(out,"power=2"));
    assert(strstr(out,"H=0/0")!=strrchr(out,'H') && strstr(strrchr(out,'H'),"H=0/0"));
    assert(sdb_mod_call(NULL,"read",out,4)<0);
    assert(!sdb_mod_deinit(NULL,out,sizeof out));
    assert(!sdb_mod_deinit(NULL,out,sizeof out));
    for(int i=0;i<20;i++) {
        assert(!sdb_mod_init(NULL,"observe",out,sizeof out));
        assert(!sdb_mod_call(NULL,"read",out,sizeof out));
        assert(!sdb_mod_deinit(NULL,out,sizeof out));
        assert(atomic_load(&done) && !started);
    }
    puts("usb port trace: bounded trial, edge capture, immediate stop and join OK");
}
