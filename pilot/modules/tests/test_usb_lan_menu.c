/* Only exercise UI state; never start a real device worker. */
#define PILOT_USBSSD_LAN_RO 1
#define USBSSD_FIXTURE 1
#define USB_LAN_FIXTURE 1
#include "../usbssd/pilot_usbssd.c"
#include <assert.h>

static PilotStatus dummy_read(uintptr_t a,void *p,size_t len)
{
    (void)a; (void)p; (void)len;
    return PILOT_STATUS_INVALID_ARGUMENT;
}

int main(void)
{
    PilotUiOption *disk=&usbssd_options[PHOTO_ROW-1];
    assert(!strcmp(disk->label,"USB Disk Status"));
    assert(!strcmp(disk->action_text,"PS1008 RO Test"));
    assert(!strcmp(lan_click(),"Need AP reader"));
    lan_api.feature_flags=PILOT_FEATURE_APPFW_MEMORY;
    lan_api.memory_read=dummy_read;
    disk->on_change(disk,NULL);
    assert(!strcmp(disk->action_text,"PS1008 RO? Again"));
    lan_confirm=tick()-8100;
    assert(!strcmp(lan_click(),"PS1008 RO? Again"));
    photo.dir=123;
    assert(!strcmp(lan_click(),"Check SSD owner") && lan_confirm<0);
    photo.dir=-1;
    assert(!atomic_flag_test_and_set(&g_busy));
    atomic_store(&lan_progress,"Reading PS1008");
    assert(!strcmp(lan_click(),"Reading PS1008"));
    lan_pending=lan_result("exfat_ok");
    atomic_store(&lan_progress,NULL);
    assert(!strcmp(lan_click(),"Busy"));
    atomic_flag_clear(&g_busy);
    disk->on_change(disk,NULL);
    assert(!strcmp(disk->action_text,"PS1008 2P exFAT OK") && !lan_pending);
    assert(!strcmp(lan_click(),"PS1008 RO? Again"));
    puts("USB-LAN menu: confirm, expiry, owner veto, busy and one-shot result passed");
}
