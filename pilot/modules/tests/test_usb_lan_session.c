/* Synthetic FX30 LAN sessions only. These tests never open /dev/sd*. */
#define _GNU_SOURCE
#define USB_LAN_FIXTURE
#include "../../tools/usb_lan_session.c"
#include "../usbssd/usbssd_lan_window.inc"
#include <assert.h>
#include <stdlib.h>
#include <sys/mman.h>
#define DIR FIXTURE_DIR_LBA
#include "test_usbssd_exfat_image.inc"
#undef DIR
#include "test_usbssd_gpt_image.inc"

/* Stock Ethernet owner, but no network link with the PS1008 attached. */
static LanView stock_ssd(void)
{
    LanView v={.ap={{0,0,0,0,0,0}},.port={.valid={1,0},.bus={1,0},.type=7,.data=2,.power=2,.mv=5000,.ma=900},
        .arb={.host=2,.used=1,.count={0,0,1}},.stby=1,.geometry=1,.quiet=1,.storage={.state=HS_ABSENT},
        .usb={.host_state=USBSSD_HOST_OBSERVED,.disk_state=USBSSD_DISK_PRESENT,.vbus=1,.bus_ok=1,
              .roots=2,.devices=1,.storage_if=1,.path_ok=1,.block_ino=123,.device_ino=34,.interface_ino=78,
              .disk_name="sda",.disk_vendor="Fanxiang",.disk_model="PS1008",.disk_trans="usb-storage",
              .disk_sectors=2000409264,.interface="2-1:1.0"}};
    return v;
}
static void test_native(void)
{
    const char *path=getenv("PILOT_TEST_USB_HOST_STORAGE");
    if (path) {
        int lib=open(path,O_RDONLY);
        ElfW(Ehdr) eh;
        ElfW(Phdr) ph[6];
        assert(lib>=0 && storage_code(lib,0));
        assert(pread(lib,&eh,sizeof eh,0)==sizeof eh && eh.e_phnum==6);
        assert(pread(lib,ph,sizeof ph,eh.e_phoff)==sizeof ph);
        struct dl_phdr_info info={.dlpi_name="/usr/lib/libInfraUsbHostStorage.so",
            .dlpi_addr=0x10000000,.dlpi_phnum=6,.dlpi_phdr=ph};
        uintptr_t base=0;
        assert(!storage_image(&info,sizeof info,&base) && base==info.dlpi_addr);
        assert(storage_image(&info,sizeof info,&base));
        base=0; ph[1].p_memsz--;
        assert(storage_image(&info,sizeof info,&base));
        ph[1].p_memsz++; info.dlpi_name="/other/libInfraUsbHostStorage.so";
        assert(storage_image(&info,sizeof info,&base));
        close(lib);
    }
    int fd=memfd_create("host_storage",MFD_CLOEXEC);
    uintptr_t object=0,cell[2]={1,0x20000},tag=0x16b98;
    assert(fd>=0 && !storage_code(fd,0));
    assert(storage_flags(fd,0,&object)==HS_UNKNOWN);
    assert(pwrite(fd,cell,sizeof cell,0x17368)==sizeof cell);
    assert(pwrite(fd,&tag,sizeof tag,cell[1]+0x88)==sizeof tag);
    for (unsigned i=0;i<5;i++) {
        unsigned char flags[]={i==4 ? 2 : i&1,i>>1};
        assert(pwrite(fd,flags,2,cell[1]+0xb8)==2);
        assert(storage_flags(fd,0,&object)==(i==4 ? HS_UNKNOWN : i ? HS_BUSY : HS_EMPTY));
        assert(object==cell[1]);
    }
    unsigned char zero[2]={0};
    assert(pwrite(fd,zero,2,cell[1]+0xb8)==2);
    assert(pwrite(fd,zero,2,cell[1]+0x88)==2 && storage_flags(fd,0,&object)==HS_UNKNOWN);
    assert(pwrite(fd,&tag,sizeof tag,cell[1]+0x88)==sizeof tag);
    assert(pwrite(fd,zero,2,0x17368)==2 && storage_flags(fd,0,&object)==HS_UNKNOWN);
    close(fd);
}

int main(void)
{
    test_native();
    LanView good=stock_ssd();
    LanWindow w={.entered=-1};
    const int both=USBSSD_EXTCON_BOTH;
    assert(!lan_step(&w,0,USBSSD_HOST_GADGET,NULL));
    for (int ms=200;ms<5200;ms+=200) assert(!lan_step(&w,ms,both,ms<3000?NULL:&good));
    assert(!strcmp(lan_step(&w,5200,both,&good),"read"));
    assert(!strcmp(lan_step(&w,5400,USBSSD_HOST_GADGET,NULL),"Host ended early"));
    assert(!strcmp(lan_step(&w,5600,both,NULL),"Disk sample lost"));
    good.usb.device_ino++;
    assert(!strcmp(lan_step(&w,5800,both,&good),"Disk changed"));
    assert(!strcmp(lan_step(&w,9000,both,&good),"Clock gap; stopped"));
    w=(LanWindow){.entered=-1,.last=89900};
    assert(!strcmp(lan_step(&w,90000,both,&good),"Last: No Host"));
    w=(LanWindow){.entered=0,.last=4900};
    assert(!lan_step(&w,5000,both,&good));
    good.geometry=0;
    assert(!lan_step(&w,5700,both,&good));
    good.geometry=1;
    assert(!lan_step(&w,6200,both,&good));
    assert(!lan_step(&w,7100,both,&good));
    good.storage.state=HS_UNKNOWN;
    for(int ms=7200;ms<15000;ms+=200) assert(!lan_step(&w,ms,both,&good));
    assert(!strcmp(lan_step(&w,15000,both,&good),"2P: Owner unknown"));
    assert(!strcmp(lan_result("exfat_ok"),"PS1008 2P exFAT OK"));
    assert(!strcmp(lan_result("gpt_only"),"GPT OK; FS failed"));
    LanView idle={.ap={{1,2,0,0,0,0}},.stby=1,.usb={.host_state=USBSSD_HOST_GADGET,
        .udc=UDC_IDLE,.bus_ok=1,.disk_state=USBSSD_DISK_NONE,
        .parent_control=USB_CTRL_AUTO,.controller_control=USB_CTRL_AUTO}};
    assert(!idle_check(&idle));
    idle.usb.vbus=1; assert(idle_check(&idle)==-15);
    idle.port.comm_capable=1; assert(idle_check(&idle)==-14);
    idle.port=(Cache){.valid={0,1},.bus={0,2},.power=1,.data=1,.type=6,.mv=9000,.ma=3000};
    assert(idle_check(&idle)==-13);
    LanView v=stock_ssd(),x;
    assert(!strcmp(usbssd_ap_block(&v.ap),"AP USB-LAN active"));
    assert(!strcmp(lan_gate(&v),"ready"));
    x=v; x.usb.disk_state=USBSSD_DISK_NONE; x.geometry=x.quiet=0;
    assert(!strcmp(lan_gate(&x),"no_ps1008"));
    x=v; x.ap=(UsbApState){{1,2,0,0,0,0}};
    assert(!strcmp(lan_gate(&x),"not_lan"));
    x=v; x.ap=(UsbApState){{0,0,1,0,0,0}};
    assert(!strcmp(lan_gate(&x),"not_lan"));
#define NO(field,val) x=v; x.field=val; assert(strcmp(lan_gate(&x),"ready"))
    NO(storage.state,HS_BUSY); NO(storage.state,HS_UNKNOWN);
    x=v; x.storage.state=HS_EMPTY; assert(!strcmp(lan_gate(&x),"ready"));
    NO(stby,0); NO(usb.vbus,0); NO(ap.value[0],1); NO(ap.value[1],1); NO(ap.value[1],2);
    NO(ap.value[2],1); NO(ap.value[2],2); NO(ap.value[2],3);
    NO(ap.value[2],4); NO(ap.value[3],1); NO(ap.value[4],1); NO(ap.value[5],1);
    NO(arb.pending,1); NO(arb.used,0); NO(arb.count[1],1); NO(arb.host,1); NO(port.ma,0);
    NO(port.power,1); NO(port.mv,9000); NO(usb.changed,1); NO(usb.host_state,USBSSD_HOST_ON);
    NO(usb.disk_sectors,0); NO(usb.device_ino,0); NO(usb.path_ok,0); NO(usb.devices,2);
    NO(usb.disk_state,USBSSD_DISK_MOUNTED); NO(usb.fsys_letter,-1); NO(usb.fsys_letter,'A');
    NO(usb.raw_veto,1); NO(usb.raw_veto,-1); NO(usb.disk_model[0],'E'); NO(usb.disk_name[2],'b');
    NO(geometry,0); NO(quiet,0); NO(usb.disk_trans[0],0);
    assert(!strcmp(window_status("armed",15000,0),"armed"));
    assert(!strcmp(window_status("armed",15001,0),"expired"));
    assert(!strcmp(window_status("armed",5000,1),"host_exit"));
    assert(!strcmp(window_status("exfat_ok",18000,1),"exfat_ok"));
    assert(!strcmp(window_status("expired",17000,1),"expired"));
    assert(quiet_stat("7 0 32 4 0 0 0 0 0 0 0"));
    assert(!quiet_stat("7 0 32 4 0 0 0 0 1 0 0"));
    assert(!quiet_stat("7 0 32 4 1 0 0 0 0 0 0"));
    assert(!quiet_stat("0 0 0 0 0 0 0 0 0 0 0"));
    assert(!quiet_stat("7 0 32x 4 0 0 0 0 0 0 0"));
    assert(!quiet_stat("7 0 32 4 0 0 0 0 0 0 0 1 0 0 0"));
    writer=memfd_create("lan_check",MFD_CLOEXEC); assert(writer>=0);
    char path[64]; snprintf(path,sizeof path,"/proc/self/fd/%d",writer);
    reader=open(path,O_RDONLY); assert(reader>=0);gpt_image();
    assert(scsi_equal("PS1008          ","PS1008"));assert(!scsi_equal("PS1008x","PS1008"));
    assert(!metadata_ok(reader,DISK,LEN));
    deadline=tick()+2000;assert(!metadata_ok(reader,DISK,LEN));
    fixture_role=USBSSD_EXTCON_BOTH;atomic_store(&stop,1);assert(!metadata_ok(reader,DISK,LEN));
    atomic_store(&stop,0);requests=224;assert(!metadata_ok(reader,DISK,LEN));
    assert(!sectors_read && io_error==ECANCELED);
    requests=io_error=0;unsigned char sec[512];
    assert(limited_read(reader,sec,512,(off_t)DISK*S)==0);
    assert(!sectors_read && requests==1 && io_error==EIO);
    requests=io_error=0;assert(metadata_ok(reader,DISK,LEN));
    assert(partition_ok);
    assert(!io_error && requests==sectors_read && sectors_read>90 && sectors_read<224);
    requests=sectors_read=0;assert(!metadata_ok(reader,DISK,LEN+1));
    assert(!partition_ok && requests==67);
    boot[0]^=1;store(DATA,boot,S);requests=sectors_read=0;
    assert(!metadata_ok(reader,DISK,LEN) && partition_ok);
    gpt_image();requests=sectors_read=0;headers[1][16]^=1; store(DISK-1,headers[1],S);assert(!metadata_ok(reader,DISK,LEN));
    assert(!partition_ok);
    assert(!close(reader) && !close(writer));
    puts("USB-LAN: stock Ethernet owner without link, PS1008 and read-only GPT/exFAT gates passed");
}
