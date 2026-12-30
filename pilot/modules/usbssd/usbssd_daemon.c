#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "usbssd_daemon.h"
#include "usbssd_exfat.h"

/* Stage 1A. Keep policy separate from both the menu and board-specific I/O.
 * Inputs come from a fresh, reconciled sample with native busy/open counters. */
static const SsdPowerLimit ps1008_test={.mv=5000,.ma=900,.timeout_ms=1000};

static int supply_clear(const SsdInputs *in)
{
    const SsdPolicy *p=&in->supply.policy;
    return !in->supply.mv && !in->supply.ma && !p->epoch && !p->generation && !p->id && !p->sequence;
}

/* The owner supplies both readings. Never join a new CC edge to an old
 * contract, or treat the observed stock cache as a live policy receipt. */
static int supply_matches(const SsdInputs *in)
{
    const SsdPolicy *p=&in->supply.policy, *live=&in->policy;
    return in->supply.mv==ps1008_test.mv && in->supply.ma==ps1008_test.ma &&
        p->epoch==live->epoch && p->generation==live->generation &&
        p->id==live->id && p->sequence==live->sequence && p->sequence;
}

static int idle(const SsdInputs *in)
{
    return in->known==1 && in->standby==1 && !in->recording && !in->open_count;
}

/* A PM policy write is not proof that either clock domain is running.
 * Recheck a fresh sample before any Type-C operation, including teardown. */
static int pm_known(const UsbSsdStatus *u)
{
    return (u->parent_pm==USB_PM_ACTIVE || u->parent_pm==USB_PM_SUSPENDED) &&
           (u->controller_pm==USB_PM_ACTIVE || u->controller_pm==USB_PM_SUSPENDED);
}

static int pm_active(const UsbSsdStatus *u)
{
    return u->parent_pm==USB_PM_ACTIVE && u->controller_pm==USB_PM_ACTIVE;
}

static int pm_auto(const UsbSsdStatus *u)
{
    return u->parent_control==USB_CTRL_AUTO && u->controller_control==USB_CTRL_AUTO;
}

static int pm_held(const SsdDaemon *d,const UsbSsdStatus *u)
{
    enum usbssd_control parent=d->hw.pm_profile==SSD_PM_AUTO_ON ? USB_CTRL_AUTO : USB_CTRL_ON;
    return pm_active(u) && u->parent_control==parent && u->controller_control==USB_CTRL_ON;
}

static int policy_valid(const SsdDaemon *d,const SsdPolicy *p)
{
    return p->epoch==d->media.epoch && p->generation==d->media.generation &&
           p->id && p->sequence && p->sequence!=UINT64_MAX;
}

/* Consume receipts through verified restore, even on busy/partial samples
 * or cancellation. A later change in a gate cannot freshen an old receipt. */
static void observe_policy(SsdDaemon *d,const SsdInputs *in)
{
    const SsdPolicy *p=&in->policy;
    if (d->preimage.id && p->epoch==d->media.epoch &&
        p->generation==d->media.generation && p->sequence>d->last_policy)
        d->last_policy=p->sequence;
}

static void phase(SsdDaemon *d,unsigned next)
{
    if (d->state.generation==UINT64_MAX) next=SSD_RECOVERY;
    else ++d->state.generation;
    d->since=d->now;
    d->state.phase=next;
    d->state.media_online=next==SSD_READY;
}

static int init_worker(SsdDaemon *d,uint64_t epoch,const SsdAdapter *hw)
{
    if (!d || !epoch || !hw || !hw->apply) return -EINVAL;
    if (hw->pm_profile!=SSD_PM_ON_ON && hw->pm_profile!=SSD_PM_AUTO_ON) return -EINVAL;
    *d=(SsdDaemon){.hw=*hw,.state={.protocol=SSD_PROTOCOL,.epoch=epoch,.generation=1,.slot=1}};
    return 0;
}

int ssd_init(SsdDaemon *d,uint64_t epoch,const SsdAdapter *hw)
{
    if (!hw || !hw->view) return -EINVAL;
    return init_worker(d,epoch,hw);
}

int ssd_init_power_only(SsdDaemon *d,uint64_t epoch,const SsdAdapter *hw)
{
    if (!hw || !hw->read_policy || !hw->exchange) return -EINVAL;
    int rc=init_worker(d,epoch,hw);
    if (rc) return rc;
    d->hw.view=d->hw.write_view=NULL;
    d->power_test=SSD_POWER_IDLE;
    return 0;
}

static void drain(SsdDaemon *d,unsigned to,int lost)
{
    d->lost|=!!lost;
    d->drain_to=to;
    phase(d,SSD_DRAIN); /* revoke visibility before any teardown */
}

static int same_disk(const SsdDaemon *,const SsdInputs *);
static int mounted(const SsdDaemon *,const SsdInputs *);
static int matches(const SsdMedia *,const SsdMedia *);

static int port_available(const SsdInputs *in)
{
    const UsbSsdStatus *u=&in->usb;
    return in->power_cache_clear==1 && pm_auto(u) && pm_known(u) &&
           !in->native_valid && in->peer_idle==1 &&
           !in->lost && !u->changed && u->udc==UDC_IDLE && u->bus_ok==1 &&
           !u->devices && !u->storage_if && u->disk_state==USBSSD_DISK_NONE &&
           u->vbus==0 && (u->host_state==USBSSD_HOST_OFF || u->host_state==USBSSD_HOST_GADGET);
}

int ssd_power_start(SsdDaemon *d,uint64_t now,const SsdInputs *in)
{
    if (!d || !in || d->power_test==SSD_POWER_NONE || now<d->now) return -EINVAL;
    SsdReply *s=&d->state;
    if (s->phase!=SSD_OFF || s->generation>=UINT64_MAX-8 || !idle(in) ||
        !port_available(in) || !supply_clear(in) || in->usb.roots || in->cc || in->source_confirmed) return -EBUSY;
    d->now=now;
    d->power_test=SSD_POWER_IDLE;
    phase(d,SSD_WAIT_CC);
    /* Lease identity only: no slot, RM token or disk candidate. */
    d->media=(SsdMedia){.epoch=s->epoch,.generation=s->generation};
    return 0;
}

static int command(SsdDaemon *d,const SsdRequest *q,const SsdInputs *in)
{
    SsdReply *s=&d->state;
    if (q->protocol!=SSD_PROTOCOL || q->op>SSD_EJECT) return -EINVAL;
    if (q->op==SSD_QUERY) return 0;
    if (q->epoch!=s->epoch || q->generation!=s->generation) return -ESTALE;
    if (d->power_test!=SSD_POWER_NONE && q->op!=SSD_DISABLE) return -ENOSYS;
    if (!idle(in) || s->phase==SSD_SUSPENDED || s->phase==SSD_RECOVERY ||
        s->phase==SSD_DRAIN || s->generation>=UINT64_MAX-8) return -EBUSY;
    int inactive=s->phase==SSD_OFF || s->phase==SSD_EJECTED;
    if (q->op==SSD_SLOT1 || q->op==SSD_SLOT2) {
        if (!inactive) return -EBUSY;
        s->slot=q->op==SSD_SLOT1 ? 1 : 2;
        phase(d,s->phase);
    } else if (q->op==SSD_ENABLE) {
        if (!d->hw.write_view || !d->hw.read_policy || !d->hw.exchange) return -ENOSYS;
        if (!inactive || !port_available(in)) return -EBUSY;
        phase(d,SSD_WAIT_CC);
        /* FX30 MediaConfig SLOT_1 = rm3, SLOT_2 = rm2. Never alias rm1. */
        d->media=(SsdMedia){.epoch=s->epoch,.generation=s->generation,.slot=s->slot,
                           .rm_index=s->slot==1 ? 2 : 1};
    } else {
        if (inactive) return -EINVAL;
        drain(d,q->op==SSD_EJECT ? SSD_EJECTED : SSD_OFF,in->lost);
    }
    return 0;
}

SsdReply ssd_command(SsdDaemon *d,const SsdRequest *q,const SsdInputs *in)
{
    /* Queries also drive the timer on this same sample in ssd_dispatch.
     * Avoid consuming the same policy receipt twice before confirmation. */
    if (q->op!=SSD_QUERY || (d->state.phase!=SSD_WAIT_CC && d->state.phase!=SSD_DRAIN))
        observe_policy(d,in);
    /* A query may race the next periodic tick. Never return stale READY. */
    if (d->state.phase==SSD_READY && (!same_disk(d,in) || !mounted(d,in)))
        drain(d,SSD_ERROR,!same_disk(d,in));
    int rc=command(d,q,in);
    SsdReply r=d->state;
    if (r.media_online) r.disk=d->media.disk;
    r.op=q->op;
    r.result=rc;
    r.recording_busy=in->known!=1 || in->standby!=1 || in->recording;
    r.open_count=in->open_count;
    return r;
}

/* One authenticated packet; no partial requests, retries or device waits. */
int ssd_serve_peer(SsdDaemon *d,int fd,const SsdInputs *in)
{
    struct ucred peer;
    socklen_t n=sizeof peer;
    SsdRequest q;
    if (getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&n) || n!=sizeof peer ||
        peer.uid!=geteuid() || peer.pid<=1) return -EPERM;
    if (recv(fd,&q,sizeof q,MSG_DONTWAIT|MSG_TRUNC)!=sizeof q) return -EPROTO;
    SsdReply reply=ssd_command(d,&q,in);
    return send(fd,&reply,sizeof reply,MSG_DONTWAIT|MSG_NOSIGNAL)==sizeof reply ? 0 : -EIO;
}

static int apply(SsdDaemon *d,enum SsdStep step)
{
    if ((unsigned)step!=d->applied+1) { phase(d,SSD_RECOVERY); return 0; }
    d->applied=step; /* account for partial effects on failure */
    if (d->hw.apply(d->hw.ctx,step,d->cc,&d->media,0)) {
        drain(d,SSD_ERROR,0);
        return 0;
    }
    return 1;
}

/* The timer sample is NOT the compare operand. Re-read while the port
 * owner holds the lease. No pending write is allowed to outlive a settled
 * read, including after a failed request. */
static void arm_role(SsdDaemon *d,const SsdPolicy *sample)
{
    SsdPolicy live={0};
    uint64_t source=0;
    if (d->hw.read_policy(d->hw.ctx,&d->media,&live,&source) ||
        !policy_valid(d,&live) || live.sequence<=sample->sequence ||
        live.id!=sample->id || !source || source==live.id) {
        drain(d,SSD_ERROR,0); /* no role write; only PM to unwind */
        return;
    }
    d->preimage=live;
    d->source_id=source;
    d->last_policy=live.sequence;
    d->applied=SSD_ARM_TYPEC; /* record intent before any partial failure */
    d->since=d->now;
    const SsdPowerLimit *limit=d->power_test==SSD_POWER_NONE ? NULL : &ps1008_test;
    if (d->hw.exchange(d->hw.ctx,&live,source,limit)) drain(d,SSD_ERROR,0);
}

static void restore_role(SsdDaemon *d)
{
    SsdPolicy live={0};
    uint64_t source=0;
    int rc=d->hw.read_policy(d->hw.ctx,&d->media,&live,&source);
    if (rc==-EAGAIN) return; /* poll only the read, under the drain deadline */
    if (rc || !policy_valid(d,&live) || live.sequence<=d->last_policy ||
        source!=d->source_id || (live.id!=source && live.id!=d->preimage.id)) {
        phase(d,SSD_RECOVERY); /* never clobber a third policy */
        return;
    }
    d->last_policy=live.sequence;
    if (live.id==source && d->hw.exchange(d->hw.ctx,&live,d->preimage.id,NULL)) {
        phase(d,SSD_RECOVERY); /* never repeat an uncertain write */
        return;
    }
    /* Already restored is a no-op. In both cases require a later receipt. */
    d->applied=SSD_WAKE_PM;
}

static int role_matches(const SsdDaemon *d,const SsdPolicy *p)
{
    return policy_valid(d,p) && p->id==d->source_id && p->sequence>=d->last_policy;
}

/* A successful StopHost return is not a quiet bus. Wait for a new
 * sample with the original data role before undoing the power policy.
 * CC and VBUS may still be asserted until that policy has been undone. */
static int quiet_bus(const SsdDaemon *d,const SsdInputs *in)
{
    const UsbSsdStatus *u=&in->usb;
    return !u->changed && u->host_state==d->previous_role && u->udc==UDC_IDLE &&
           in->peer_idle==1 && u->bus_ok==1 && !u->roots && !u->devices &&
           !u->storage_if && u->disk_state==USBSSD_DISK_NONE && !in->native_valid;
}

static void release(SsdDaemon *d,const SsdInputs *in,uint64_t prior)
{
    static const enum SsdStep undo[]={0,SSD_RESTORE_PM,SSD_RESTORE_TYPEC,SSD_RESTORE_CC,
                                     SSD_RESTORE_ORIENT,SSD_STOP_HOST,SSD_UNBIND_SLOT};
    d->lost|=in->lost || (d->applied==SSD_BIND_SLOT && !same_disk(d,in));
    if (d->now-d->since>=3000) { phase(d,SSD_RECOVERY); return; }
    if (!idle(in)) return;
    if (d->applied>=SSD_ARM_TYPEC || d->preimage.id) {
        if (in->port_owned!=1) { phase(d,SSD_RECOVERY); return; }
        if (!pm_held(d,&in->usb)) return;
    }
    if (d->applied==SSD_BIND_SLOT && in->detach!=SSD_DETACH_PENDING) {
        phase(d,SSD_RECOVERY); /* a receipt cannot predate its request */
        return;
    }
    if (d->lost && (d->drain_to==SSD_EJECTED || d->drain_to==SSD_OFF)) d->drain_to=SSD_ERROR;
    /* The FX30 stock disconnect path tried to sync after Host exit.
     * Never cut the bus on UNBIND's return code alone. This check runs on
     * a subsequent sample, still under the lease and drain deadline. */
    if (d->applied==SSD_START_HOST) {
        if (in->native_valid || in->peer_idle!=1) return;
        if (d->await_detach) {
            if (in->detach==SSD_DETACH_PENDING) return;
            if (!matches(&d->media,&in->detached) ||
                in->detach!=(d->lost ? SSD_DETACH_LOST : SSD_DETACH_SYNCED) ||
                (!d->lost && !same_disk(d,in))) {
                phase(d,SSD_RECOVERY);
                return;
            }
            d->await_detach=0;
        }
    }
    if (d->applied==SSD_ARM_TYPEC) {
        if (quiet_bus(d,in)) restore_role(d);
        return;
    }
    if (d->applied==SSD_WAKE_PM && d->preimage.id) {
        const SsdPolicy *p=&in->policy;
        if (!policy_valid(d,p) || p->sequence<=prior) return;
        /* Stock PS1008 teardown: Host and mgr96 were idle while the
         * previous Source contract was still visible. Consume this
         * receipt, but keep the lease until a new clear sample arrives. */
        if (p->id!=d->preimage.id || !quiet_bus(d,in) || in->power_cache_clear!=1 || in->usb.vbus!=0 ||
            in->cc || in->source_confirmed || (d->power_test!=SSD_POWER_NONE && !supply_clear(in))) return;
        d->preimage=(SsdPolicy){0};
        d->source_id=d->last_policy=0;
        d->role_confirmed=0;
    }
    if (d->applied) {
        if (d->hw.apply(d->hw.ctx,undo[d->applied],d->cc,&d->media,d->lost)) {
            phase(d,SSD_RECOVERY); /* do not power down under an uncertain slot */
            return;
        }
        if (d->applied==SSD_BIND_SLOT) d->await_detach=1;
        if (d->applied==SSD_WAKE_PM) d->pm_check=1;
        --d->applied;
        return;
    }
    /* The control pair must be restored. Autosuspend itself is delayed. */
    if (d->pm_check && (in->usb.changed || !pm_auto(&in->usb))) return;
    /* PM restore relinquishes the lease. A changed peer must not earn a
     * passing result or trigger another write after that handoff. */
    if (d->power_test==SSD_POWER_OBSERVED && (d->lost || !quiet_bus(d,in) ||
        in->power_cache_clear!=1 || in->usb.vbus!=0 || in->cc || in->source_confirmed ||
        !supply_clear(in))) d->drain_to=SSD_ERROR;
    d->pm_check=0;
    d->media=(SsdMedia){0};
    d->cc=d->lost=0;
    phase(d,d->drain_to);
    if (d->state.phase==SSD_OFF && d->power_test==SSD_POWER_OBSERVED)
        d->power_test=SSD_POWER_PASSED;
}

static int link_ok(const SsdDaemon *d,const SsdInputs *in)
{
    return d->role_confirmed && role_matches(d,&in->policy) &&
           in->known==1 && pm_held(d,&in->usb) && !in->lost && in->port_owned==1 && in->source_confirmed==1 &&
           in->usb.vbus==1 && in->cc==(int)d->cc && !in->usb.changed;
}

static int disk_ok(const SsdDaemon *d,const SsdInputs *in)
{
    const UsbSsdStatus *u=&in->usb;
    /* Only after our own StartHost, under the same lease and Source receipt.
     * An existing USB-LAN session can never pass SSD_ENABLE. */
    int host=d->hw.pm_profile==SSD_PM_AUTO_ON ?
        u->host_state==USBSSD_HOST_OBSERVED && u->udc==UDC_MISSING :
        u->host_state==USBSSD_HOST_ON && (u->udc==UDC_IDLE || u->udc==UDC_MISSING);
    return host &&
           u->bus_ok==1 && u->roots>0 && u->devices>0 && u->storage_if==1 && u->path_ok==1 &&
           u->disk_state==USBSSD_DISK_PRESENT && !u->mount_id && !u->read_only &&
           u->disk_sectors && u->block_ino && u->interface_ino && u->device_ino &&
           u->disk_trans[0] && u->disk_speed[0] && u->queue_kb && u->requests;
}

static SsdIdentity identity(const UsbSsdStatus *u)
{
    return (SsdIdentity){u->device_ino,u->interface_ino,u->block_ino,u->disk_sectors};
}

static int same_disk(const SsdDaemon *d,const SsdInputs *in)
{
    SsdIdentity live=identity(&in->usb);
    return link_ok(d,in) && disk_ok(d,in) && in->exclusive==1 &&
           !memcmp(&live,&d->media.disk,sizeof live);
}

/* Stage 1B: the adapter must verify native mount, FS readback, writable
 * ownership, target identity and selected slot before reporting native_valid.
 * The exFAT candidate check does not grant write access by itself. */
static int matches(const SsdMedia *m,const SsdMedia *r)
{
    return r->epoch==m->epoch && r->generation==m->generation &&
           r->slot==m->slot && r->rm_index==m->rm_index && r->serial==m->serial &&
           r->first==m->first && r->sectors==m->sectors && !memcmp(&r->disk,&m->disk,sizeof m->disk);
}

static int mounted(const SsdDaemon *d,const SsdInputs *in)
{
    return in->native_valid==1 && matches(&d->media,&in->native);
}

/* Both pinned descriptors must match the one checked by the exFAT probe.
 * Match the camera's older glibc via the LP64 Linux stat syscall. */
static int pinned(const SsdDaemon *d,int fd,int mode)
{
    struct stat st;
    int flags=fd<0 ? -1 : fcntl(fd,F_GETFL);
    return flags>=0 && (flags&O_ACCMODE)==mode && !(flags&(O_APPEND|O_PATH)) &&
           !syscall(SYS_fstat,fd,&st) && st.st_dev==d->view_dev &&
           st.st_ino==d->view_ino && st.st_rdev==d->view_rdev;
}

static int write_fd(const SsdDaemon *d)
{
    const SsdMedia *m=&d->media;
    int wr=d->hw.write_view ? d->hw.write_view(d->hw.ctx,&m->disk) : -1;
    return pinned(d,wr,O_RDWR) ? wr : -1;
}

static int verify_volume(SsdDaemon *d)
{
    int fd=d->hw.view(d->hw.ctx,&d->media.disk);
    int flags=fd<0 ? -1 : fcntl(fd,F_GETFL);
    UsbSsdVolume v;
    struct stat st;
    if (flags<0 || (flags&O_ACCMODE)!=O_RDONLY || (flags&(O_PATH|O_APPEND)) ||
        syscall(SYS_fstat,fd,&st) || (!S_ISBLK(st.st_mode) && !S_ISREG(st.st_mode)) ||
        !usbssd_exfat_probe(fd,d->media.disk.sectors,&v)) return 0;
    d->view_dev=st.st_dev; d->view_ino=st.st_ino; d->view_rdev=st.st_rdev;
    d->media.first=v.first;
    d->media.sectors=v.sectors;
    d->media.serial=v.serial;
    return 1;
}

void ssd_tick(SsdDaemon *d,uint64_t now,const SsdInputs *in)
{
    if (now<d->now) { phase(d,SSD_RECOVERY); return; }
    d->now=now;
    uint64_t prior=d->last_policy;
    observe_policy(d,in);
    uint64_t age=now-d->since;
    const UsbSsdStatus *u=&in->usb;
    switch (d->state.phase) {
    case SSD_WAIT_CC:
        if (in->known!=1 || in->lost || in->peer_idle!=1 || u->changed || u->udc!=UDC_IDLE ||
            u->bus_ok!=1 || u->devices || u->storage_if || in->native_valid ||
            u->disk_state!=USBSSD_DISK_NONE ||
            (u->host_state!=USBSSD_HOST_OFF && u->host_state!=USBSSD_HOST_GADGET)) break;
        if (!pm_known(u) || (d->applied<SSD_ARM_TYPEC && in->power_cache_clear!=1)) break;
        /* Only WAKE_PM and arm_role restart the stage clock. Partial signals,
         * repeated policy samples and queries must never renew this budget. */
        if (d->power_test!=SSD_POWER_NONE) {
            if (age>=ps1008_test.timeout_ms || !idle(in) || u->roots || (unsigned)in->cc>2 ||
                (unsigned)in->source_confirmed>1 || (unsigned)u->vbus>1) break;
            if (!supply_clear(in) && (d->applied!=SSD_ARM_TYPEC || !supply_matches(in))) break;
            if (in->source_confirmed && in->cc && u->vbus && !supply_matches(in)) break;
        }
        if (!d->applied) {
            if (!pm_auto(u) || u->vbus!=0 || in->cc || in->source_confirmed) break;
            if (!idle(in)) return;
            d->previous_role=u->host_state;
            if (apply(d,SSD_WAKE_PM)) d->since=now;
            return;
        }
        if (in->port_owned!=1) break;
        if (d->applied==SSD_WAKE_PM) {
            /* Local timeout, not a verified FX30 wake latency. No retries. */
            if (age>=1000 || !idle(in) || u->vbus!=0 || in->cc || in->source_confirmed) break;
            if (!pm_active(u)) return;
            if (!pm_held(d,u) || u->host_state!=d->previous_role || u->roots ||
                !policy_valid(d,&in->policy)) break;
            arm_role(d,&in->policy);
            return; /* only a subsequent sample may confirm Source and CC */
        }
        if (!pm_held(d,u) || u->host_state!=d->previous_role || u->roots) break;
        if (!d->role_confirmed) {
            /* Local receipt budget, not an FX30 negotiation timing claim.
             * No deadline for physical insertion AFTER policy confirmation. */
            if (age>=1000 || !idle(in)) break;
            if (!in->policy.id) return;
            if (!policy_valid(d,&in->policy)) break;
            if (in->policy.sequence<=prior ||
                in->policy.id==d->preimage.id) return;
            if (!role_matches(d,&in->policy)) break;
            d->role_confirmed=1;
        }
        if (!role_matches(d,&in->policy)) break;
        if (d->power_test!=SSD_POWER_NONE) {
            /* Do not stitch together separate observations or authorize a
             * later VBUS edge with a cached Source receipt. Never select CC. */
            if (in->policy.sequence<=prior || !in->source_confirmed || !in->cc || !u->vbus) return;
            d->power_test=SSD_POWER_OBSERVED;
            drain(d,SSD_OFF,0);
            return;
        }
        if (!u->vbus && !in->cc && !in->source_confirmed) return; /* physical card remains available */
        if (!idle(in) || (in->cc!=1 && in->cc!=2)) break;
        d->cc=in->cc;
        if (!link_ok(d,in)) break;
        if (apply(d,SSD_SELECT_CC) && apply(d,SSD_ORIENT) && apply(d,SSD_START_HOST))
            phase(d,SSD_LINK);
        return;
    case SSD_LINK:
        if (!idle(in) || !link_ok(d,in) || in->native_valid || age>=4500 || u->storage_if>1 ||
            (u->udc!=UDC_IDLE && u->udc!=UDC_MISSING) ||
            u->disk_state==USBSSD_DISK_AMBIGUOUS || u->disk_state==USBSSD_DISK_PROBE_FAIL) break;
        if (u->disk_state==USBSSD_DISK_NONE || u->disk_state==USBSSD_DISK_NO_CAPACITY) return;
        if (!disk_ok(d,in) || u->fsys_letter || u->raw_veto || in->exclusive!=1) break;
        d->media.disk=identity(u);
        phase(d,SSD_VERIFY);
        return;
    case SSD_VERIFY:
        if (!idle(in) || !same_disk(d,in) || age>=3000) break;
        if (d->applied==SSD_BIND_SLOT) {
            if (!in->native_valid) return;
            if (!mounted(d,in) || !pinned(d,d->hw.view(d->hw.ctx,&d->media.disk),O_RDONLY) ||
                write_fd(d)<0) break;
            phase(d,SSD_READY);
            return;
        }
        if (u->fsys_letter || u->raw_veto || in->native_valid) break;
        if (age<300) return; /* debounce before taking over an occupied physical slot */
        if (!verify_volume(d)) break;
        if (!apply(d,SSD_BIND_SLOT)) return;
        /* Binding only stages the native probe; no routing until readback. */
        d->since=now;
        return;
    case SSD_READY:
        if (same_disk(d,in) && mounted(d,in)) return;
        drain(d,SSD_ERROR,!same_disk(d,in));
        return;
    case SSD_DRAIN: release(d,in,prior); return;
    default: return;
    }
    drain(d,SSD_ERROR,in->lost);
}

int ssd_suspend(SsdDaemon *d,const SsdInputs *in)
{
    if (!idle(in) || d->state.phase==SSD_RECOVERY || d->state.phase==SSD_DRAIN ||
        d->state.phase==SSD_SUSPENDED) return -EBUSY;
    observe_policy(d,in);
    drain(d,SSD_SUSPENDED,in->lost);
    return 0;
}

int ssd_resume(SsdDaemon *d)
{
    if (d->state.phase!=SSD_SUSPENDED) return -EINVAL;
    phase(d,SSD_OFF); /* no automatic replay after power transitions */
    return 0;
}

int ssd_owns_rm(const SsdDaemon *d,unsigned rm,uint64_t epoch,uint64_t generation)
{
    return d->state.phase==SSD_READY && d->state.media_online && d->applied==SSD_BIND_SLOT &&
           d->media.rm_index==rm && d->media.epoch==epoch && d->media.generation==generation;
}

/* Stage 1B, before binding the model-specific MediaCommon entry points.
 * Only pinned descriptors supplied by the port owner, never /dev/sd* paths.
 * No replay after short or failed writes: the medium is no longer trusted. */
int ssd_transfer(SsdDaemon *d,const SsdInputs *in,const SsdMedia *handle,
                 enum SsdIo op,uint64_t lba,unsigned sectors,void *buf)
{
    const SsdMedia *m=&d->media;
    int probe=op==SSD_PROBE_READ;
    if (!handle || d->applied!=SSD_BIND_SLOT || !matches(m,handle) ||
        (probe ? d->state.phase!=SSD_VERIFY : !ssd_owns_rm(d,handle->rm_index,
                 handle->epoch,handle->generation))) return -ESTALE;
    if (!same_disk(d,in) || (!probe && !mounted(d,in))) {
        drain(d,SSD_ERROR,!same_disk(d,in));
        return -ENODEV;
    }
    if (probe && (!idle(in) || in->native_valid)) return -EBUSY;
    if (op==SSD_FLUSH) {
        if (buf || lba || sectors) return -EINVAL;
    } else {
        if ((op!=SSD_READ && op!=SSD_WRITE && !probe) || !buf || !sectors || sectors>8192 ||
            lba>=m->disk.sectors || sectors>m->disk.sectors-lba) return -EINVAL;
        /* Allow the native reader to see the partition table but never
         * alter the MBR or sectors outside the approved exFAT volume. */
        if (op==SSD_WRITE && (lba<m->first || lba-m->first>=m->sectors ||
            sectors>m->sectors-(lba-m->first))) return -ERANGE;
    }
    int rd=d->hw.view(d->hw.ctx,&m->disk);
    if (!pinned(d,rd,O_RDONLY)) goto fault;
    off_t off=(off_t)(lba*512);
    ssize_t bytes=(ssize_t)sectors*512;
    if (probe || op==SSD_READ) {
        if (pread(rd,buf,bytes,off)==bytes) return 0;
    } else {
        int wr=write_fd(d);
        if (wr<0) goto fault;
        if (op==SSD_FLUSH ? !fsync(wr) : pwrite(wr,buf,bytes,off)==bytes) return 0;
    }
fault:
    drain(d,SSD_ERROR,0);
    return -EIO;
}
