#define _GNU_SOURCE
#include "usbssd_daemon.h"
#include <errno.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

/* No daemon auto-start, stale socket removal or in-process fallback. */
int ssd_listen(const char *path)
{
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    if (!path || path[0]!='/' || strlen(path)>=sizeof addr.sun_path) return -EINVAL;
    strcpy(addr.sun_path,path);
    int fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if (fd<0) return -errno;
    if (!bind(fd,(struct sockaddr *)&addr,sizeof addr) && !listen(fd,4)) return fd;
    int rc=-errno;
    close(fd);
    return rc;
}

/* One client per cycle. Polling the listener also drives hotplug when the
 * menu is closed. The caller must stop on a broken listener and drain before
 * exit; a malformed/disconnected client is not a service failure. */
int ssd_dispatch(SsdDaemon *d,int listener,SsdSample sample)
{
    if (!d || listener<0 || !sample) return -EINVAL;
    struct pollfd p={.fd=listener,.events=POLLIN};
    int rc=poll(&p,1,50);
    if (rc<0 && errno!=EINTR) return -errno;
    if (p.revents&(POLLERR|POLLHUP|POLLNVAL)) return -EIO;
    int peer=-1;
    if (rc>0 && (p.revents&POLLIN)) {
        peer=accept4(listener,NULL,NULL,SOCK_NONBLOCK|SOCK_CLOEXEC);
        if (peer<0 && errno!=EAGAIN && errno!=EINTR && errno!=ECONNABORTED) return -errno;
    }
    SsdInputs in={0};
    if (sample(d->hw.ctx,&in)) in=(SsdInputs){0};
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC,&now)) {
        if (peer>=0) close(peer);
        return -EIO;
    }
    uint64_t ms=(uint64_t)now.tv_sec*1000+now.tv_nsec/1000000;
    if (ms<d->now) {
        if (peer>=0) close(peer);
        ssd_tick(d,ms,&in);
        return -EIO;
    }
    /* A pending cancel wins over CC detection or staged mount. Never
     * execute the first hardware step using a pre-command observation. */
    d->now=ms;
    uint64_t generation=d->state.generation;
    if (peer>=0) {
        struct pollfd req={.fd=peer,.events=POLLIN};
        if (poll(&req,1,2)>0 && (req.revents&POLLIN)) ssd_serve_peer(d,peer,&in);
        close(peer);
    }
    if (generation==d->state.generation) ssd_tick(d,ms,&in);
    return 0;
}
