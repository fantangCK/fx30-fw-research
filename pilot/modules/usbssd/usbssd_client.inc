/* No hardware calls or direct card access on the UI thread. The separate
 * supervisor is optional. Never start one, retry a command or trust stale UI. */
#include "usbssd_proto.h"
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>

#ifdef USBSSD_FIXTURE
static int (*fixture_exchange)(const SsdRequest *,SsdReply *);
#endif
static int usbssd_exchange(const SsdRequest *q,SsdReply *r)
{
#ifdef USBSSD_FIXTURE
    return fixture_exchange ? fixture_exchange(q,r) : -ENOENT;
#else
    int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if (fd<0) return -EIO;
    struct sockaddr_un addr={.sun_family=AF_UNIX,.sun_path=SSD_ENDPOINT};
    struct ucred peer;
    socklen_t len=sizeof peer;
    int rc=-EIO;
    if (connect(fd,(struct sockaddr *)&addr,sizeof addr)) {
        if (errno==ENOENT) rc=-ENOENT;
    } else if (!getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&peer,&len) && len==sizeof peer &&
               peer.uid==0 && peer.pid>1 && send(fd,q,sizeof *q,MSG_NOSIGNAL)==sizeof *q) {
        /* Only a bounded command acknowledgement. No waiting for enumeration. */
        struct pollfd p={.fd=fd,.events=POLLIN};
        if (poll(&p,1,12)==1 && (p.revents&POLLIN) &&
            recv(fd,r,sizeof *r,MSG_TRUNC)==sizeof *r) rc=0;
    }
    close(fd);
    return rc;
#endif
}

static int usbssd_query(SsdReply *r)
{
    SsdRequest q={.protocol=SSD_PROTOCOL,.op=SSD_QUERY};
    int rc=usbssd_exchange(&q,r);
    return rc ? rc : ssd_reply_valid(&q,r) ? 0 : -EPROTO;
}

static int usbssd_slot_reserved(void)
{
    SsdReply r;
    int rc=usbssd_query(&r);
    return rc==-ENOENT ? 0 : rc || r.phase!=SSD_OFF || r.recording_busy || r.open_count;
}

static const char *usbssd_phase_text(const SsdReply *r)
{
    switch (r->phase) {
    case SSD_OFF: return "OFF";
    case SSD_WAIT_CC: return "Waiting for SSD";
    case SSD_LINK: return "Linking SSD";
    case SSD_VERIFY: return "Checking exFAT";
    case SSD_READY: return r->slot==1 ? "ON: Slot 1" : "ON: Slot 2";
    case SSD_DRAIN: return "Ejecting";
    case SSD_EJECTED: return "Ejected";
    case SSD_SUSPENDED: return "Suspended";
    case SSD_ERROR: return "OFF: Check SSD";
    default: return "Check USB recovery";
    }
}
