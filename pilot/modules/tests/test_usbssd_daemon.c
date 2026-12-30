#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../usbssd/usbssd_daemon.c"
#include "../usbssd/usbssd_service.c"
#include "test_usbssd_exfat_image.inc"
#include "test_usbssd_gpt_image.inc"

static SsdDaemon d;
static SsdInputs in;
static int steps[24], count, fail, view_fd, views, removed;
static uint64_t live_id, seq, target;
static int read_error, bad_session, replay, no_effect, reads;
static int action(void *ctx,enum SsdStep step,unsigned cc,const SsdMedia *media,int lost)
{
    assert(ctx==&d && count<24 && !d.state.media_online);
    if (d.power_test!=SSD_POWER_NONE) {
        assert(!cc && !media->slot && !media->rm_index);
        assert(step==SSD_WAKE_PM || step==SSD_ARM_TYPEC ||
               step==SSD_RESTORE_TYPEC || step==SSD_RESTORE_PM);
    }
    if (step==SSD_BIND_SLOT) {
        assert(media->first==(media->disk.sectors==DISK ? DATA : PART) &&
               media->sectors==LEN && media->serial==serial);
        assert(media->slot==d.state.slot && cc==(unsigned)in.cc);
    }
    if (step==SSD_UNBIND_SLOT && (int)step!=fail) {
        in.native_valid=0;
        in.detached=*media;
        in.detach=lost ? SSD_DETACH_LOST : SSD_DETACH_SYNCED;
    }
    if (step==SSD_STOP_HOST && (int)step!=fail) {
        in.usb.host_state=USBSSD_HOST_GADGET; in.usb.udc=UDC_IDLE;
        in.usb.roots=in.usb.devices=in.usb.storage_if=0;
        in.usb.disk_state=USBSSD_DISK_NONE;
    }
    if (step==SSD_RESTORE_TYPEC && (int)step!=fail) {
        in.usb.host_state=USBSSD_HOST_GADGET; in.usb.udc=UDC_IDLE;
        in.usb.vbus=in.cc=in.source_confirmed=0;
        in.supply=(SsdSupply){0};
        in.usb.roots=in.usb.devices=in.usb.storage_if=0;
        in.usb.disk_state=USBSSD_DISK_NONE;
    }
    if (step==SSD_RESTORE_PM && (int)step!=fail)
        in.usb.parent_control=in.usb.controller_control=USB_CTRL_AUTO;
    steps[count++]=step;
    removed+=lost;
    return (int)step==fail ? -EIO : 0;
}
/* The port owner and periodic sampler are independent. A command may
 * return an error after it has actually changed the hardware. */
static int read_policy(void *ctx,const SsdMedia *m,SsdPolicy *out,uint64_t *source)
{
    assert(ctx==&d && m==&d.media);
    ++reads;
    if (read_error) return read_error;
    if (seq<in.policy.sequence) seq=in.policy.sequence;
    *out=(SsdPolicy){m->epoch+bad_session,m->generation,live_id,replay ? seq : ++seq};
    *source=target;
    return 0;
}
static int exchange(void *ctx,const SsdPolicy *expected,uint64_t to,const SsdPowerLimit *limit)
{
    if (d.power_test!=SSD_POWER_NONE && to==73) {
        assert(limit && limit->mv==5000 && limit->ma==900 && limit->timeout_ms==1000);
    } else assert(!limit);
    assert(ctx==&d && expected->epoch==d.media.epoch && expected->generation==d.media.generation);
    assert(expected->id==live_id && expected->sequence==seq && in.port_owned==1);
    assert((live_id==42 && to==73) || (live_id==73 && to==42));
    if (!no_effect) {
        live_id=to;
        in.policy=(SsdPolicy){expected->epoch,expected->generation,to,++seq};
    }
    return action(ctx,to==73 ? SSD_ARM_TYPEC : SSD_RESTORE_TYPEC,d.cc,&d.media,d.lost);
}
static int view(void *ctx,const SsdIdentity *disk)
{
    assert(ctx==&d && disk->block==3 && disk->sectors==in.usb.disk_sectors);
    views++;
    return view_fd;
}
static int write_view(void *ctx,const SsdIdentity *disk)
{
    assert(ctx==&d && disk->block==3);
    return writer;
}
static void reset(void)
{
    SsdAdapter hw={&d,action,view,write_view,read_policy,exchange,SSD_PM_ON_ON};
    live_id=42; seq=1; target=73;
    reads=read_error=bad_session=replay=no_effect=0;
    assert(!ssd_init(&d,77,&hw));
    in=(SsdInputs){.known=1,.standby=1,.peer_idle=1,.power_cache_clear=1,
        .usb={.parent_control=USB_CTRL_AUTO,.controller_control=USB_CTRL_AUTO,.udc=UDC_IDLE,.bus_ok=1,.host_state=USBSSD_HOST_GADGET,
              .parent_pm=USB_PM_SUSPENDED,.controller_pm=USB_PM_SUSPENDED}};
    count=fail=views=removed=0;
    view_fd=reader;
}
static SsdRequest request(unsigned op)
{
    return (SsdRequest){SSD_PROTOCOL,op,d.state.epoch,d.state.generation};
}
static int cmd(unsigned op)
{
    SsdRequest q=request(op);
    SsdReply r=ssd_command(&d,&q,&in);
    assert(ssd_reply_valid(&q,&r));
    return r.result;
}
static void tick(unsigned ms) { ssd_tick(&d,d.now+ms,&in); }
static void finish(unsigned target)
{
    for (int i=0;i<8 && d.state.phase==SSD_DRAIN;i++) tick(10);
    assert(d.state.phase==target && !d.state.media_online);
}
static void awake(void)
{
    in.port_owned=1;
    in.usb.parent_control=in.usb.controller_control=USB_CTRL_ON;
    in.usb.parent_pm=in.usb.controller_pm=USB_PM_ACTIVE;
    in.policy=(SsdPolicy){d.media.epoch,d.media.generation,live_id,seq};
}
static void power_init(void)
{
    reset();
    SsdAdapter hw={.ctx=&d,.apply=action,.read_policy=read_policy,.exchange=exchange};
    assert(ssd_init(&d,77,&hw)==-EINVAL);
    assert(!ssd_init_power_only(&d,77,&hw));
    assert(cmd(SSD_ENABLE)==-ENOSYS && !count);
}
static void power_arm(void)
{
    power_init();
    assert(!ssd_power_start(&d,100,&in) && !count);
    assert(ssd_power_start(&d,100,&in)==-EBUSY);
    tick(1); awake(); tick(1);
    assert(count==2 && steps[0]==SSD_WAKE_PM && steps[1]==SSD_ARM_TYPEC);
}
static void report_supply(void)
{
    in.supply=(SsdSupply){.policy=in.policy,.mv=5000,.ma=900};
}
static void power_checks(void)
{
    reset(); assert(ssd_power_start(&d,0,&in)==-EINVAL && !count);
    SsdAdapter hw=d.hw;
    assert(!ssd_init_power_only(&d,77,&hw)); /* even a full adapter cannot enable SSD */
    assert(cmd(SSD_ENABLE)==-ENOSYS && !d.hw.view && !d.hw.write_view);
    assert(cmd(SSD_SLOT2)==-ENOSYS && cmd(SSD_EJECT)==-ENOSYS);
    hw.read_policy=NULL; assert(ssd_init_power_only(&d,77,&hw)==-EINVAL);
    hw.read_policy=read_policy; hw.exchange=NULL; assert(ssd_init_power_only(&d,77,&hw)==-EINVAL);
    power_init(); in.usb.roots=1; assert(ssd_power_start(&d,0,&in)==-EBUSY && !count);
    in.usb.roots=0; in.cc=1; assert(ssd_power_start(&d,0,&in)==-EBUSY && !count);
    in.cc=0; assert(!ssd_power_start(&d,0,&in)); tick(1000); finish(SSD_ERROR); assert(!count);
    power_init(); assert(!ssd_power_start(&d,0,&in)); tick(1); awake(); replay=1; tick(1);
    finish(SSD_ERROR); assert(count==2 && steps[1]==SSD_RESTORE_PM);

    power_arm(); in.source_confirmed=1; tick(100);
    in.cc=2; in.policy.sequence=++seq; tick(100);
    in.usb.vbus=1; report_supply(); tick(100); /* stale policy plus new electrical signals */
    assert(count==2 && d.state.phase==SSD_WAIT_CC && d.power_test==SSD_POWER_IDLE);
    assert(ssd_transfer(&d,&in,&d.media,SSD_PROBE_READ,0,1,NULL)==-ESTALE);
    in.policy.sequence=++seq; report_supply(); tick(1);
    assert(count==2 && d.state.phase==SSD_DRAIN && d.power_test==SSD_POWER_OBSERVED);
    tick(1); tick(1); assert(d.power_test==SSD_POWER_OBSERVED);
    finish(SSD_OFF); assert(d.power_test==SSD_POWER_PASSED && !views && live_id==42);
    assert(count==4 && steps[2]==SSD_RESTORE_TYPEC && steps[3]==SSD_RESTORE_PM);
    assert(!ssd_power_start(&d,d.now,&in) && d.power_test==SSD_POWER_IDLE);
    assert(!cmd(SSD_DISABLE)); finish(SSD_OFF); assert(d.power_test==SSD_POWER_IDLE && count==4);

    /* The power-only transaction is limited to the observed PS1008 profile.
     * A fresh policy cannot authenticate an older or unrelated contract. */
    power_init(); in.supply.mv=5000;
    assert(ssd_power_start(&d,0,&in)==-EBUSY && !count);
    power_init(); assert(!ssd_power_start(&d,0,&in)); tick(1); awake();
    in.supply.ma=900; tick(1); finish(SSD_ERROR);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
    for (int bad=0;bad<7;bad++) {
        power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply();
        switch (bad) {
        case 0: in.supply=(SsdSupply){0}; break;
        case 1: in.supply.mv=9000; break;
        case 2: in.supply.ma=3000; break;
        case 3: ++in.supply.policy.epoch; break;
        case 4: ++in.supply.policy.generation; break;
        case 5: --in.supply.policy.sequence; break;
        case 6: in.supply.policy.id=42; break;
        }
        tick(1); assert(d.state.phase==SSD_DRAIN && d.power_test==SSD_POWER_IDLE);
        finish(SSD_ERROR); assert(count==4 && live_id==42 && !views);
    }
    power_arm(); in.supply.mv=9000; tick(1); finish(SSD_ERROR);
    assert(count==4 && live_id==42 && d.power_test!=SSD_POWER_PASSED);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); tick(1); tick(1);
    in.supply.mv=5000; tick(1); assert(count==3); tick(3000); finish(SSD_RECOVERY);
    assert(d.power_test!=SSD_POWER_PASSED);

    /* A rejected arm can have no effect or a partial effect. Neither case
     * permits a second arm. An independently expired lease needs no undo. */
    for (int unchanged=0;unchanged<=1;unchanged++) {
        power_init(); assert(!ssd_power_start(&d,0,&in)); tick(1); awake();
        fail=SSD_ARM_TYPEC; no_effect=unchanged; tick(1);
        assert(count==2 && d.state.phase==SSD_DRAIN);
        tick(1); /* re-read the live policy before deciding whether to undo */
        in.policy.sequence=++seq; finish(SSD_ERROR);
        assert(live_id==42 && count==4-unchanged && steps[count-1]==SSD_RESTORE_PM);
    }
    power_arm(); live_id=in.policy.id=42; in.policy.sequence=++seq;
    tick(1000); tick(1); assert(count==2 && d.state.phase==SSD_DRAIN);
    in.policy.sequence=++seq; tick(1); finish(SSD_ERROR);
    assert(count==3 && steps[2]==SSD_RESTORE_PM && d.power_test!=SSD_POWER_PASSED);

    /* A new connection or reported loss at the final PM check cannot pass. */
    for (int lost=0;lost<=1;lost++) {
        power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply();
        tick(1); tick(1); tick(1);
        assert(count==4 && d.pm_check && d.power_test==SSD_POWER_OBSERVED);
        in.lost=lost; in.usb.vbus=!lost;
        tick(1); finish(SSD_ERROR);
        assert(d.power_test!=SSD_POWER_PASSED && count==4);
    }

    /* PS1008 stock stop: host=0 and mgr96=0 preceded cache clear by
     * one sample. Never treat either signal as a completed teardown. */
    power_init(); in.power_cache_clear=0;
    assert(ssd_power_start(&d,100,&in)==-EBUSY && !count);
    in.power_cache_clear=-1;
    assert(ssd_power_start(&d,100,&in)==-EBUSY && !count);
    power_init(); assert(!ssd_power_start(&d,100,&in)); tick(1); awake();
    in.power_cache_clear=0; tick(1); finish(SSD_ERROR);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); in.power_cache_clear=0;
    tick(1); tick(1); tick(1);
    assert(count==3 && steps[2]==SSD_RESTORE_TYPEC && d.state.phase==SSD_DRAIN);
    in.power_cache_clear=1; tick(662); assert(count==3); /* old policy receipt */
    in.policy.sequence=++seq; tick(1); finish(SSD_OFF);
    assert(count==4 && d.power_test==SSD_POWER_PASSED);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); tick(1); tick(1);
    in.power_cache_clear=-1; tick(1); tick(3000); finish(SSD_RECOVERY);
    assert(count==3 && d.power_test!=SSD_POWER_PASSED);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); tick(1); tick(1); tick(1);
    in.power_cache_clear=0; tick(1); finish(SSD_ERROR);
    assert(count==4 && d.power_test!=SSD_POWER_PASSED);

    /* CC/VBUS first, then Source: no extension or second exchange. */
    power_arm(); in.cc=in.usb.vbus=1; tick(500);
    assert(!cmd(SSD_QUERY) && count==2 && d.state.phase==SSD_WAIT_CC);
    in.source_confirmed=1; in.policy.sequence=++seq; report_supply(); tick(499);
    finish(SSD_OFF); assert(count==4 && d.power_test==SSD_POWER_PASSED);
    power_arm(); tick(1); in.usb.vbus=1; tick(998);
    assert(count==2 && d.state.phase==SSD_WAIT_CC);
    in.cc=in.source_confirmed=1; in.policy.sequence=++seq; tick(1);
    assert(d.state.phase==SSD_DRAIN); finish(SSD_ERROR);
    assert(count==4 && live_id==42 && d.power_test==SSD_POWER_IDLE);
    power_arm(); in.cc=1; tick(1); assert(!cmd(SSD_DISABLE));
    read_error=-EAGAIN; tick(1); assert(count==2); read_error=0; finish(SSD_OFF);
    assert(count==4 && live_id==42 && d.power_test==SSD_POWER_IDLE);
    power_arm(); in.cc=2; assert(!ssd_suspend(&d,&in)); finish(SSD_SUSPENDED);
    assert(!ssd_resume(&d)); tick(1000); assert(count==4 && d.state.phase==SSD_OFF);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1;
    in.policy.id=42; report_supply(); tick(500); in.policy.id=73; report_supply(); tick(1); /* same sequence */
    assert(count==2 && d.state.phase==SSD_WAIT_CC); tick(499); finish(SSD_ERROR);
    assert(count==4 && d.power_test!=SSD_POWER_PASSED);
    power_arm(); in.source_confirmed=-1; tick(1); finish(SSD_ERROR); assert(count==4);
    power_arm(); in.port_owned=0; tick(1); finish(SSD_RECOVERY); assert(count==2);
    power_arm(); in.policy.id=live_id=99; tick(1); finish(SSD_RECOVERY); assert(count==2);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); tick(1); tick(1);
    in.policy.sequence=d.last_policy; tick(1); tick(3000); finish(SSD_RECOVERY);
    assert(count==3 && d.power_test!=SSD_POWER_PASSED);
    power_arm(); in.cc=in.source_confirmed=in.usb.vbus=1; report_supply(); tick(1); tick(1);
    in.recording=1; tick(1); in.recording=0; tick(1);
    assert(count==3); /* replay after a busy sample is not a restore receipt */
    in.policy.sequence=++seq; fail=SSD_RESTORE_PM; tick(1); finish(SSD_RECOVERY);
    assert(count==4 && d.power_test!=SSD_POWER_PASSED);
}
static void pm_checks(void)
{
    reset(); in.power_cache_clear=0;
    assert(cmd(SSD_ENABLE)==-EBUSY && !count);
    /* Observed FX30: suspended + PORT1 high does not establish Source. */
    reset(); in.usb.vbus=1;
    assert(cmd(SSD_ENABLE)==-EBUSY && !count);
    reset(); assert(!cmd(SSD_ENABLE)); tick(1);
    assert(count==1 && steps[0]==SSD_WAKE_PM);
    in.port_owned=1;
    in.usb.parent_pm=USB_PM_ACTIVE; tick(100);
    assert(count==1 && d.state.phase==SSD_WAIT_CC);
    awake(); tick(1);
    assert(count==2 && steps[1]==SSD_ARM_TYPEC);
    assert(!cmd(SSD_DISABLE)); finish(SSD_OFF);
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
    in.usb.parent_pm=USB_PM_SUSPENDED; tick(1000); finish(SSD_ERROR);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
    in.usb.controller_pm=USB_PM_UNKNOWN; tick(1); finish(SSD_ERROR);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
    in.usb.vbus=1; tick(1); finish(SSD_ERROR);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
    assert(!cmd(SSD_DISABLE)); finish(SSD_OFF);
    assert(count==2 && steps[1]==SSD_RESTORE_PM);
}
static void arm(unsigned slot)
{
    reset();
    assert(!cmd(slot==1 ? SSD_SLOT1 : SSD_SLOT2));
    assert(!cmd(SSD_ENABLE));
    tick(1);
    assert(d.state.phase==SSD_WAIT_CC && count==1);
    awake(); tick(1);
    assert(d.state.phase==SSD_WAIT_CC && count==2);
    tick(50); assert(d.role_confirmed); tick(5000);
    assert(d.state.phase==SSD_WAIT_CC && count==2 && !d.state.media_online);
    in.cc=slot;
    in.source_confirmed=in.usb.vbus=1;
}
static void policy_checks(void)
{
    reset(); in.usb.parent_control=USB_CTRL_UNKNOWN; assert(cmd(SSD_ENABLE)==-EBUSY);
    reset(); in.usb.controller_control=USB_CTRL_ON; assert(cmd(SSD_ENABLE)==-EBUSY);
#define NO_ARM(change) do { reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake(); change; \
    tick(1); finish(SSD_ERROR); assert(count==2 && steps[1]==SSD_RESTORE_PM); } while (0)
    NO_ARM(in.policy.sequence=UINT64_MAX); NO_ARM(in.usb.host_state=USBSSD_HOST_OFF);
    NO_ARM(in.policy.id=0); NO_ARM(in.policy.sequence=0); NO_ARM(in.policy.generation++);
    NO_ARM(in.policy.epoch++); NO_ARM(in.usb.controller_control=USB_CTRL_AUTO);
#undef NO_ARM
    /* A successful restore call or replay of a cached preimage is not readback. */
#define NO_RELEASE(change) do { arm(1); assert(!cmd(SSD_DISABLE)); tick(1); \
    assert(count==3 && steps[2]==SSD_RESTORE_TYPEC); change; tick(1); \
    assert(count==3); tick(3000); finish(SSD_RECOVERY); assert(count==3); } while (0)
    NO_RELEASE(in.policy.sequence=1); NO_RELEASE(in.policy.epoch++);
    NO_RELEASE(in.policy.generation++); NO_RELEASE(in.policy.id++);
    NO_RELEASE(in.usb.vbus=1); NO_RELEASE(in.usb.udc=UDC_CONFIGURED);
    NO_RELEASE(in.source_confirmed=1); NO_RELEASE(in.port_owned=0);
    NO_RELEASE(in.usb.parent_pm=USB_PM_SUSPENDED);
#undef NO_RELEASE
    /* A newer observation before cancellation cannot be replayed as undo. */
    arm(1); in.cc=in.usb.vbus=in.source_confirmed=0;
    in.policy.sequence=seq=8; tick(1); assert(!cmd(SSD_DISABLE));
    in.policy.sequence=1; tick(1); in.policy.sequence=8; tick(1); assert(count==3);
    in.policy.sequence=seq+1; finish(SSD_OFF);
    arm(1); assert(!cmd(SSD_DISABLE)); tick(1); in.policy.sequence=1;
    tick(100); assert(count==3); in.policy.sequence=seq+1; tick(50);
    assert(count==4 && steps[3]==SSD_RESTORE_PM);
    /* Auto can remain active for seconds on FX30. Do not force suspension. */
    assert(in.usb.parent_pm==USB_PM_ACTIVE); finish(SSD_OFF);
    arm(1); assert(!cmd(SSD_DISABLE)); tick(1); tick(1);
    in.usb.controller_control=USB_CTRL_ON; tick(100); assert(d.state.phase==SSD_DRAIN);
    tick(3000); finish(SSD_RECOVERY); assert(count==4);
}
static void begin_role(void)
{
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
}
static void transactions(void)
{
    reset(); d.hw.read_policy=NULL; assert(cmd(SSD_ENABLE)==-ENOSYS && !count);
    reset(); d.hw.exchange=NULL; assert(cmd(SSD_ENABLE)==-ENOSYS && !count);
#define VETO(change) do { begin_role(); change; tick(1); finish(SSD_ERROR); \
    assert(count==2 && steps[1]==SSD_RESTORE_PM && reads==1); } while(0)
    VETO(live_id=99); VETO(target=42); VETO(target=0); VETO(bad_session=1);
    VETO(read_error=-EIO); VETO(replay=1);
#undef VETO
    /* Neither an accepted command nor a stale report plus VBUS is a receipt. */
    begin_role(); no_effect=1; tick(1); in.cc=in.usb.vbus=in.source_confirmed=1;
    tick(100); assert(count==2 && !d.role_confirmed); tick(900);
    assert(d.state.phase==SSD_DRAIN); in.cc=in.usb.vbus=in.source_confirmed=0;
    tick(1); assert(count==2 && reads==2); in.policy.sequence=++seq;
    finish(SSD_ERROR); assert(count==3 && steps[2]==SSD_RESTORE_PM);
    begin_role(); tick(1); in.policy.sequence=2; tick(20); assert(!d.role_confirmed);
    tick(980); finish(SSD_ERROR); assert(count==4 && live_id==42);
    begin_role(); tick(1); tick(1000); finish(SSD_ERROR); assert(count==4);
    begin_role(); tick(1); in.policy.epoch++; tick(10); finish(SSD_ERROR);
    begin_role(); tick(1); in.policy.id=live_id=99; tick(50); finish(SSD_RECOVERY);
    assert(count==2 && live_id==99);
    arm(1); in.policy.id=live_id=99; tick(1); finish(SSD_RECOVERY); assert(count==2);
    arm(2); assert(!cmd(SSD_DISABLE)); read_error=-EAGAIN; tick(100);
    assert(count==2 && d.state.phase==SSD_DRAIN); read_error=0; finish(SSD_OFF);
    arm(2); assert(!cmd(SSD_DISABLE)); read_error=-EAGAIN; tick(1); tick(3000);
    finish(SSD_RECOVERY); assert(count==2);
#define NO_UNDO(change) do { arm(1); assert(!cmd(SSD_DISABLE)); change; tick(1); \
    finish(SSD_RECOVERY); tick(3000); assert(count==2); } while(0)
    NO_UNDO(live_id=99); NO_UNDO(target=99); NO_UNDO(bad_session=1);
    NO_UNDO(replay=1); NO_UNDO(read_error=-EIO);
#undef NO_UNDO
#define BUSY(change) do { arm(1); assert(!cmd(SSD_DISABLE)); change; tick(1); \
    assert(count==2 && reads==1); tick(3000); finish(SSD_RECOVERY); } while(0)
    BUSY(in.peer_idle=0); BUSY(in.usb.changed=1); BUSY(in.usb.udc=UDC_ATTACHED);
    BUSY(in.usb.devices=1); BUSY(in.usb.host_state=USBSSD_HOST_ON);
    BUSY(in.usb.roots=1); BUSY(in.native_valid=1); BUSY(in.usb.disk_state=USBSSD_DISK_PRESENT);
#undef BUSY
    arm(1); assert(!cmd(SSD_DISABLE)); tick(1);
    in.usb.vbus=1; in.policy.sequence=seq+5; tick(1); assert(count==3);
    in.usb.vbus=0; in.policy.sequence=seq; tick(1); assert(count==3);
    in.policy.sequence=seq+6; finish(SSD_OFF);
    begin_role(); tick(1); in.policy.id=42; tick(50); in.policy.id=73;
    tick(1); assert(!d.role_confirmed); in.policy.sequence=++seq; tick(1);
    assert(d.role_confirmed); assert(!cmd(SSD_DISABLE)); finish(SSD_OFF);
    arm(2); fail=SSD_RESTORE_TYPEC; assert(!cmd(SSD_DISABLE)); finish(SSD_RECOVERY);
    tick(5000); assert(count==3 && steps[2]==SSD_RESTORE_TYPEC);
    arm(1); assert(!cmd(SSD_DISABLE)); tick(1); in.policy.sequence=seq-1;
    tick(1); assert(count==3); in.policy.sequence=seq; finish(SSD_OFF);
    /* A subsequent session cannot inherit the previous receipt. */
    assert(!cmd(SSD_ENABLE)); tick(1); awake(); tick(1); assert(!d.role_confirmed);
    tick(10); assert(d.role_confirmed); assert(!cmd(SSD_DISABLE)); finish(SSD_OFF);
}
static void start_link(unsigned slot)
{
    arm(slot); tick(10);
    assert(d.state.phase==SSD_LINK && count==5);
    in.usb=(UsbSsdStatus){.udc=UDC_MISSING,.bus_ok=1,.host_state=USBSSD_HOST_ON,
        .vbus=1,.roots=2,.devices=1,.storage_if=1,.path_ok=1,.disk_state=USBSSD_DISK_PRESENT,
        .device_ino=1,.interface_ino=2,.block_ino=3,.disk_sectors=PART+LEN,
        .disk_trans="uas",.disk_speed="5000",.queue_kb=128,.requests=32};
    awake(); in.exclusive=1;
}
static void stock_host_profile(void)
{
    /* A stock session must never be adopted, even by a compatible adapter. */
    reset(); in.usb.host_state=USBSSD_HOST_OBSERVED;
    assert(cmd(SSD_ENABLE)==-EBUSY && !count);
    reset(); d.hw.pm_profile=SSD_PM_AUTO_ON;
    in.usb.host_state=USBSSD_HOST_OBSERVED; in.usb.vbus=1; in.usb.roots=2;
    in.usb.parent_pm=in.usb.controller_pm=USB_PM_ACTIVE;
    in.usb.controller_control=USB_CTRL_ON; in.usb.udc=UDC_MISSING;
    assert(cmd(SSD_ENABLE)==-EBUSY && !count);
    /* No automatic profile switching after PM acquisition. */
    reset(); assert(!cmd(SSD_ENABLE)); tick(1); awake();
    in.usb.parent_control=USB_CTRL_AUTO; tick(1); finish(SSD_ERROR); assert(!reads);
    reset(); d.hw.pm_profile=SSD_PM_AUTO_ON; assert(!cmd(SSD_ENABLE)); tick(1); awake();
    tick(1); finish(SSD_ERROR); assert(!reads);
    /* Independent simulated lease, policy, CC and Source receipts still required. */
    reset(); d.hw.pm_profile=SSD_PM_AUTO_ON; assert(!cmd(SSD_ENABLE)); tick(1); awake();
    in.usb.parent_control=USB_CTRL_AUTO; tick(1); tick(10); assert(d.role_confirmed);
    in.cc=in.usb.vbus=in.source_confirmed=1; tick(50); assert(d.state.phase==SSD_LINK);
    in.usb.udc=UDC_MISSING; in.usb.roots=2; in.usb.host_state=USBSSD_HOST_OBSERVED;
    in.usb.devices=in.usb.storage_if=1; tick(400); assert(d.state.phase==SSD_LINK && !views);
    in.usb.disk_state=USBSSD_DISK_PRESENT; in.usb.disk_sectors=2000409264;
    in.usb.device_ino=1; in.usb.interface_ino=2; in.usb.block_ino=3;
    in.usb.path_ok=in.exclusive=1; in.usb.queue_kb=128; in.usb.requests=32;
    strcpy(in.usb.disk_trans,"usb-storage"); strcpy(in.usb.disk_speed,"10000");
    tick(2154); assert(d.state.phase==SSD_VERIFY && !views && !d.state.media_online);
    assert(!cmd(SSD_DISABLE)); finish(SSD_OFF); assert(!views && count==10);
    start_link(1); in.usb.host_state=USBSSD_HOST_OBSERVED; tick(1);
    finish(SSD_ERROR); assert(!views);
}
static void bind_candidate(unsigned slot)
{
    start_link(slot); tick(1); tick(299);
    assert(d.state.phase==SSD_VERIFY && count==5 && !views);
    tick(1); tick(1);
    assert(d.state.phase==SSD_VERIFY && count==6 && views==1);
    assert(!ssd_owns_rm(&d,d.media.rm_index,77,d.media.generation));
    in.native=d.media;
    in.native_valid=1;
}
static void ready(unsigned slot)
{
    bind_candidate(slot); tick(1);
    unsigned rm=slot==1 ? 2 : 1;
    assert(d.state.phase==SSD_READY && d.state.slot==slot);
    assert(ssd_owns_rm(&d,rm,77,d.media.generation));
    assert(!ssd_owns_rm(&d,3-rm,77,d.media.generation));
    assert(!ssd_owns_rm(&d,rm,78,d.media.generation));
    assert(!ssd_owns_rm(&d,rm,77,d.state.generation));
}
static void lifecycle(unsigned slot)
{
    ready(slot);
    SsdRequest stale=request(SSD_EJECT);
    in.recording=1; tick(10);
    assert(cmd(SSD_EJECT)==-EBUSY && cmd(SSD_SLOT2)==-EBUSY && ssd_suspend(&d,&in)==-EBUSY);
    in.recording=0; in.open_count=1;
    assert(cmd(SSD_DISABLE)==-EBUSY && cmd(SSD_EJECT)==-EBUSY);
    in.open_count=0;
    assert(!cmd(SSD_EJECT) && !d.state.media_online);
    assert(ssd_command(&d,&stale,&in).result==-ESTALE);
    finish(SSD_EJECTED);
    assert(count==12 && !removed);
    for (int i=0;i<count;i++) assert(steps[i]==i+1);
}
static void refusal(void)
{
#define DENY(change) do { reset(); change; assert(cmd(SSD_ENABLE)==-EBUSY && !count); } while(0)
    DENY(in.usb.parent_pm=USB_PM_UNKNOWN); DENY(in.usb.controller_pm=USB_PM_UNKNOWN);
    DENY(in.native_valid=1); DENY(in.usb.storage_if=1);
    DENY(in.known=0); DENY(in.peer_idle=0); DENY(in.usb.udc=UDC_CONFIGURED);
    DENY(in.usb.host_state=USBSSD_HOST_ON); DENY(in.usb.vbus=-1); DENY(in.usb.devices=1);
#undef DENY
    arm(1); in.cc=in.usb.vbus=in.source_confirmed=0;
    in.recording=1; tick(60000); assert(d.state.phase==SSD_WAIT_CC && count==2);
    arm(1); in.usb.controller_pm=USB_PM_SUSPENDED; tick(1);
    assert(d.state.phase==SSD_DRAIN && count==2); tick(3000); finish(SSD_RECOVERY);
    assert(count==2);
    arm(1); in.source_confirmed=0; tick(1); finish(SSD_ERROR);
    arm(1); in.port_owned=0; tick(1); finish(SSD_RECOVERY); assert(count==2);
    arm(2); in.cc=3; tick(1); finish(SSD_ERROR);
    arm(2); tick(1); tick(4500); finish(SSD_ERROR);
#define BAD(change) do { start_link(1); change; tick(1); finish(SSD_ERROR); assert(!views); } while(0)
    BAD(in.usb.disk_state=USBSSD_DISK_AMBIGUOUS); BAD(in.usb.read_only=1);
    BAD(in.usb.disk_state=USBSSD_DISK_MOUNTED); BAD(in.usb.mount_id=1);
    BAD(in.usb.fsys_letter=-1); BAD(in.usb.raw_veto=1); BAD(in.exclusive=0);
    BAD(in.usb.storage_if=2); BAD(in.usb.path_ok=0); BAD(in.usb.udc=UDC_ATTACHED);
#undef BAD
    start_link(1); tick(1); view_fd=writer; tick(300); finish(SSD_ERROR);
    start_link(1); tick(1); view_fd=-1; tick(300); finish(SSD_ERROR);
    start_link(1); tick(1); boot[3]=0; pair(PART); tick(300); finish(SSD_ERROR);
    assert(views==1 && count==10); image(PART);
    bind_candidate(1); in.native_valid=0; tick(3000); finish(SSD_ERROR);
    bind_candidate(1); in.native.slot=2; tick(1); finish(SSD_ERROR);
    bind_candidate(2); in.native.disk.block++; tick(1); finish(SSD_ERROR);
    bind_candidate(2); in.native.generation++; tick(1); finish(SSD_ERROR);
    ready(2); in.usb.parent_pm=USB_PM_SUSPENDED; tick(1); tick(50);
    assert(d.state.phase==SSD_DRAIN && !d.state.media_online && count==6);
    tick(3000); finish(SSD_RECOVERY); assert(count==6);
    ready(2); in.usb.block_ino++; tick(1); finish(SSD_ERROR);
    ready(1); in.lost=1; in.open_count=2; tick(1); tick(2000);
    assert(count==6 && !d.state.media_online); in.open_count=0; finish(SSD_ERROR);
    assert(removed==6);
    ready(2); in.lost=1; in.recording=1; tick(1); tick(3000); finish(SSD_RECOVERY);
    assert(count==6);
    ready(2); assert(!ssd_suspend(&d,&in)); finish(SSD_SUSPENDED);
    assert(!ssd_resume(&d)); tick(9999); assert(d.state.phase==SSD_OFF && count==12);
    /* Stock stop attempted cache sync only after disconnect. Require a
     * fresh, matching release receipt BEFORE our first StopHost. */
    ready(1); assert(!cmd(SSD_EJECT)); tick(1);
    assert(count==7 && steps[6]==SSD_UNBIND_SLOT);
    in.native_valid=1; tick(1); assert(count==7);
    in.native_valid=0; in.detach=SSD_DETACH_PENDING; tick(500); assert(count==7);
    in.detach=SSD_DETACH_SYNCED; tick(1); assert(count==8 && steps[7]==SSD_STOP_HOST);
    finish(SSD_EJECTED);
    for (int i=0;i<6;i++) {
        ready(2); assert(!cmd(SSD_EJECT)); tick(1);
        switch(i) {
        case 0: in.detached.generation++; break;
        case 1: in.detached.serial++; break;
        case 2: in.detach=SSD_DETACH_LOST; break;
        case 3: in.detach=SSD_DETACH_PENDING; break;
        case 4: in.usb.block_ino++; break;
        case 5: in.peer_idle=0; break;
        }
        tick(1); assert(count==7); tick(3000); finish(SSD_RECOVERY);
        assert(count==7 && steps[6]==SSD_UNBIND_SLOT);
    }
    ready(1); assert(!cmd(SSD_EJECT)); in.lost=1; tick(1);
    assert(count==7 && in.detach==SSD_DETACH_LOST);
    finish(SSD_ERROR); /* lost target is never a clean eject */
    ready(2); assert(!cmd(SSD_DISABLE)); in.detached=d.media;
    in.detach=SSD_DETACH_SYNCED; tick(1); finish(SSD_RECOVERY);
    assert(count==6); /* receipt predating UNBIND */
    ready(1); fail=SSD_UNBIND_SLOT; assert(!cmd(SSD_DISABLE)); finish(SSD_RECOVERY);
    tick(9000); assert(count==7 && cmd(SSD_ENABLE)==-EBUSY);
    for (int i=1;i<=6;i++) {
        reset(); fail=i; assert(!cmd(SSD_ENABLE)); tick(1);
        if (i>1 && i<6) { awake(); tick(1); }
        if (i>2 && i<6) { in.port_owned=in.source_confirmed=in.usb.vbus=in.cc=1; tick(1); }
        if (i==6) { start_link(2); fail=i; tick(1); tick(300); }
        finish(SSD_ERROR); assert(count==2*i);
        for (int j=0;j<i;j++) assert(steps[j]==j+1 && steps[count-j-1]==12-j);
        tick(10000); assert(count==2*i);
    }
}
static void proxy(void)
{
    unsigned char data[S]={0},check[S];
    bind_candidate(1);
    SsdMedia token=d.media;
    in.native_valid=0;
    assert(!ssd_transfer(&d,&in,&token,SSD_PROBE_READ,0,1,data) && !memcmp(data,mbr,S));
    assert(ssd_transfer(&d,&in,&token,SSD_WRITE,PART+900,1,data)==-ESTALE);
    in.native_valid=1; tick(1);
    assert(d.state.media_online);
    in.recording=1; in.open_count=2;
    assert(ssd_transfer(&d,&in,&token,SSD_WRITE,0,1,data)==-ERANGE);
    assert(ssd_transfer(&d,&in,&token,SSD_READ,UINT64_MAX,1,data)==-EINVAL);
    assert(ssd_transfer(&d,&in,&token,SSD_WRITE,PART+LEN-1,2,data)==-EINVAL);
    assert(ssd_transfer(&d,&in,&token,SSD_READ,0,8193,data)==-EINVAL);
    ++token.generation;
    assert(ssd_transfer(&d,&in,&token,SSD_WRITE,PART+900,1,data)==-ESTALE);
    token=d.media;
    memset(data,0x73,S);
    assert(!ssd_transfer(&d,&in,&token,SSD_WRITE,PART+900,1,data));
    assert(!ssd_transfer(&d,&in,&token,SSD_FLUSH,0,0,NULL));
    assert(!ssd_transfer(&d,&in,&token,SSD_READ,PART+900,1,check) && !memcmp(data,check,S));
    in.usb.device_ino++;
    assert(ssd_transfer(&d,&in,&token,SSD_WRITE,PART+900,1,data)==-ENODEV);
    assert(ssd_transfer(&d,&in,&token,SSD_READ,PART+900,1,data)==-ESTALE);
    assert(!d.state.media_online && d.lost);
    bind_candidate(2);
    char name[]="/tmp/usbssd-other-XXXXXX";
    int other=mkstemp(name); assert(other>=0);
    view_fd=open(name,O_RDONLY); assert(view_fd>=0 && !unlink(name));
    tick(1); finish(SSD_ERROR);
    close(view_fd); close(other);
    bind_candidate(2); d.hw.write_view=NULL; tick(1); finish(SSD_ERROR);
    ready(2); in.native.serial++; assert(!cmd(SSD_QUERY) && !d.state.media_online);
    ready(1); d.hw.write_view=NULL;
    assert(ssd_transfer(&d,&in,&d.media,SSD_FLUSH,0,0,NULL)==-EIO && !d.state.media_online);
    ready(1); assert(!cmd(SSD_EJECT)); tick(3000); finish(SSD_RECOVERY);
}
/* All block writes below target only the unlinked temporary fixture. */
static void gpt_proxy(void)
{
    unsigned char buf[2*S]={0};
    gpt_image(); start_link(1); in.usb.disk_sectors=DISK; tick(1); tick(300);
    assert(d.state.phase==SSD_VERIFY && !d.state.media_online && d.media.first==DATA);
    assert(!ssd_transfer(&d,&in,&d.media,SSD_PROBE_READ,1,1,buf) && !memcmp(buf,"EFI PART",8));
    assert(ssd_transfer(&d,&in,&d.media,SSD_WRITE,DATA+900,1,buf)==-ESTALE);
    in.native=d.media; in.native.first=34; in.native.sectors=DATA-34;
    in.native_valid=1; tick(1); finish(SSD_ERROR); /* wrong partition */
    start_link(2); in.usb.disk_sectors=DISK; tick(1); tick(300);
    in.native=d.media; in.native_valid=1; tick(1); assert(d.state.media_online);
    const uint64_t protected[]={0,1,2,34,DATA-1,DATA+LEN,DISK-33,DISK-1};
    for (size_t i=0;i<sizeof protected/sizeof *protected;i++)
        assert(ssd_transfer(&d,&in,&d.media,SSD_WRITE,protected[i],1,buf)==-ERANGE);
    assert(ssd_transfer(&d,&in,&d.media,SSD_WRITE,DATA+LEN-1,2,buf)==-ERANGE);
    assert(!ssd_transfer(&d,&in,&d.media,SSD_WRITE,DATA+900,1,buf));
    assert(!cmd(SSD_EJECT)); finish(SSD_EJECTED);
    headers[1][16]^=1; store(DISK-1,headers[1],S);
    start_link(1); in.usb.disk_sectors=DISK; tick(1); tick(300);
    assert(d.state.phase==SSD_DRAIN && count==5 && !d.state.media_online);
    finish(SSD_ERROR); image(PART);
}
static void peer(void)
{
    int f[2]; reset(); assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,f));
    SsdRequest q[2]={request(SSD_ENABLE),request(SSD_QUERY)}; SsdReply r;
    assert(send(f[0],q,sizeof q,0)==sizeof q && ssd_serve_peer(&d,f[1],&in)==-EPROTO);
    assert(send(f[0],q,1,0)==1 && ssd_serve_peer(&d,f[1],&in)==-EPROTO);
    assert(d.state.phase==SSD_OFF);
    assert(send(f[0],q,sizeof *q,0)==sizeof *q && !ssd_serve_peer(&d,f[1],&in));
    assert(recv(f[0],&r,sizeof r,0)==sizeof r && ssd_reply_valid(q,&r));
    close(f[0]); close(f[1]);
}
static int sample(void *ctx,SsdInputs *out)
{
    assert(ctx==&d);
    *out=in;
    return 0;
}
static void service(void)
{
    char path[]="/tmp/usbssd-ipc-XXXXXX";
    assert(mkdtemp(path));
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    snprintf(addr.sun_path,sizeof addr.sun_path,"%s/ssd.sock",path);
    int listener=ssd_listen(addr.sun_path);
    assert(listener>=0 && ssd_listen(addr.sun_path)==-EADDRINUSE);
    int fd=socket(AF_UNIX,SOCK_SEQPACKET,0);
    assert(fd>=0 && !connect(fd,(struct sockaddr *)&addr,sizeof addr));
    reset();
    SsdRequest q=request(SSD_ENABLE); SsdReply r;
    assert(send(fd,&q,sizeof q,0)==sizeof q);
    assert(!ssd_dispatch(&d,listener,sample));
    assert(recv(fd,&r,sizeof r,MSG_DONTWAIT)==sizeof r && ssd_reply_valid(&q,&r));
    assert(!count && !ssd_dispatch(&d,listener,sample) && count==1);
    awake();
    assert(!ssd_dispatch(&d,listener,sample) && count==2);
    close(fd);
    in.port_owned=in.source_confirmed=in.cc=in.usb.vbus=1;
    fd=socket(AF_UNIX,SOCK_SEQPACKET,0);
    assert(fd>=0 && !connect(fd,(struct sockaddr *)&addr,sizeof addr));
    q=request(SSD_DISABLE);
    assert(send(fd,&q,sizeof q,0)==sizeof q && !ssd_dispatch(&d,listener,sample));
    assert(recv(fd,&r,sizeof r,MSG_DONTWAIT)==sizeof r && ssd_reply_valid(&q,&r));
    assert(count==2 && d.state.phase==SSD_DRAIN);
    close(fd); close(listener);
    assert(!unlink(addr.sun_path) && !rmdir(path));
}
int main(void)
{
    char name[]="/tmp/usbssd-daemon-XXXXXX";
    writer=mkstemp(name); assert(writer>=0);
    reader=open(name,O_RDONLY); assert(reader>=0 && !unlink(name));
    assert(ssd_init(&d,1,NULL)==-EINVAL);
    power_checks();
    image(PART); pm_checks(); stock_host_profile(); policy_checks(); transactions(); lifecycle(1); lifecycle(2); refusal(); proxy(); gpt_proxy(); peer(); service();
    close(reader); close(writer);
    puts("usbssd: power-only, PM readback, slot gates, native receipt, busy, rollback, suspend and IPC OK");
}
