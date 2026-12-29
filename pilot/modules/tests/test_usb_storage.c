#include "../usb_storage/pilot_usb_storage.c"
#include <assert.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/stat.h>
static void put(const char *name,const char *s) {
    FILE *f=fopen(name,"w"); assert(f && fputs(s,f)>=0 && !fclose(f));
}
int main(void) {
    char tmp[]="/tmp/pilot-usb.XXXXXX";
    int cwd=open(".",O_RDONLY|O_DIRECTORY);
    assert(cwd>=0 && mkdtemp(tmp) && !chdir(tmp));
    assert(!strcmp(host_state("missing"),"Probe failed"));
    assert(!mkdir("usbnet",0700) && !symlink("usbnet","sda"));
    assert(!strcmp(host_state("."),"No root hub"));
    assert(!strcmp(disk_state(".","mountinfo"),"No USB disk"));
    put("name","soc:fusb_otg\n");
    put("state","USB_HOST=0\nUSB=1\n");
    assert(!strcmp(port_state("name","state","."),"USB device mode"));
    put("state","USB_HOST=1\nUSB=1\n");
    assert(!strcmp(port_state("name","state","."),"Probe failed"));
    put("state","USB_HOST=0\nUSB=0\n");
    assert(!strcmp(port_state("name","state","."),"No role active"));
    put("state","USB_HOST=1\nUSB=0\n");
    assert(!strcmp(port_state("name","state","."),"Host, no hub"));
    assert(!mkdir("usb2",0700) && !symlink("./usb2","sdb1"));
    assert(!strcmp(host_state("."),"Root hub active"));
    assert(!strcmp(disk_state(".","mountinfo"),"Probe failed"));
    assert(!strcmp(port_state("name","state","."),"Root hub active"));
    unlink("name"); unlink("state");
    put("usb2/dev","8:17\n");
    put("mountinfo","1 2 8:1 / /mnt rw - vfat /dev/sda1 rw\n");
    assert(!strcmp(disk_state(".","mountinfo"),"Disk found"));
    put("mountinfo","1 2 8:17 / /mnt ro,nosuid - vfat /dev/sdb1 ro\n");
    assert(!strcmp(disk_state(".","mountinfo"),"Mounted RO"));
    put("mountinfo","1 2 8:17 / /mnt rw - ext2 /dev/sdb1 rw\n");
    assert(!strcmp(disk_state(".","mountinfo"),"Mounted RW"));
    put("mountinfo","1 2 8:17 / /a rw - ext2 /dev/sdb1 rw\n2 3 8:17 / /b ro - ext2 /dev/sdb1 rw\n");
    assert(!strcmp(disk_state(".","mountinfo"),"Multiple mounts"));
    put("usb2/dev","invalid\n");
    assert(!strcmp(disk_state(".","mountinfo"),"Probe failed"));
    unlink("usb2/dev"); unlink("mountinfo"); unlink("sdb1"); unlink("sda");
    rmdir("usb2"); rmdir("usbnet"); assert(!fchdir(cwd)); close(cwd); assert(!rmdir(tmp));
    puts("USB host, block ancestry and mount identity: OK");
}
