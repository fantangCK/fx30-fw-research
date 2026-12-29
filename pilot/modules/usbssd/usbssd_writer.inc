#include "usbssd_writer.h"
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/statvfs.h>
#ifndef USBSSD_FSTATFS
#define USBSSD_FSTATFS fstatfs
#endif
#include <sys/syscall.h>
#include <sys/sysmacros.h>

#ifndef USBSSD_WRITE
#define USBSSD_WRITE write
#define USBSSD_SYNC fsync
#endif

/* Use the real fd's mount ID, including in fixtures. st_dev alone cannot
 * distinguish a bind mount, a stale directory or another mount of the disk. */
static uint64_t fd_mount_id(int fd)
{
    char path[64], line[128];
    snprintf(path, sizeof path, "/proc/self/fdinfo/%d", fd);
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    uint64_t id = 0;
    while (fgets(line, sizeof line, f)) {
        char *nl = strchr(line, '\n');
        if (!nl) { id = 0; break; }
        if (strncmp(line, "mnt_id:", 7)) continue;
        *nl = 0;
        if (id || !decimal(line + 7 + strspn(line + 7, " \t"), &id) || !id) {
            id = 0;
            break;
        }
    }
    if (ferror(f)) id = 0;
    fclose(f);
    return id;
}

/* f_bavail excludes reserved blocks. Check the next payload without
 * multiplying untrusted block counts or adding another filesystem query. */
static int target_with_space(int dirfd, UsbSsdTarget *out, size_t bytes)
{
    if (!out) return 0;
    memset(out, 0, sizeof *out);
    struct stat st;
    /* Linux LP64: avoid the new glibc fstat wrapper on the camera. */
    int flags = fcntl(dirfd, F_GETFL);
    if (flags < 0 || (flags & O_PATH) || syscall(SYS_fstat, dirfd, &st) || !S_ISDIR(st.st_mode) ||
        !st.st_nlink || !st.st_ino) return 0;
    UsbSsdStatus s;
    usbssd_sample(&s);
    struct statfs fs;
    if (!usbssd_storage_candidate(&s) || fd_mount_id(dirfd) != s.mount_id ||
        usbssd_raw_node(s.disk_name) != 0 ||
        USBSSD_FSTATFS(dirfd, &fs) || fs.f_type != usbssd_fs_magic(s.fs) ||
        !fs.f_blocks || fs.f_bsize <= 0 || fs.f_frsize <= 0 || (fs.f_flags & ST_RDONLY) ||
        fs.f_blocks > UINT64_MAX / (uint64_t)fs.f_frsize ||
        fs.f_bfree > fs.f_blocks || fs.f_bavail > fs.f_bfree ||
        (bytes && fs.f_bavail <= (bytes - 1) / (uint64_t)fs.f_frsize)) return 0;
    char dev[32];
    snprintf(dev, sizeof dev, "%u:%u", major(st.st_dev), minor(st.st_dev));
    if (strcmp(dev, s.mount_dev)) return 0;
    *out = (UsbSsdTarget){s.mount_id, st.st_dev, st.st_ino, s.device_ino,
                          s.interface_ino, s.block_ino};
    return 1;
}

int pilot_usbssd_target_v1(int dirfd, UsbSsdTarget *out)
{
    return target_with_space(dirfd, out, 1);
}

/* Read-only menu snapshot: never a substitute for the worker's fd check. */
static int snapshot_matches(const UsbSsdStatus *s, const UsbSsdTarget *t)
{
    char dev[32];
    snprintf(dev, sizeof dev, "%u:%u", major(t->dev), minor(t->dev));
    return usbssd_storage_candidate(s) && !strcmp(dev, s->mount_dev) &&
           s->mount_id == t->mount_id && s->device_ino == t->device_ino &&
           s->interface_ino == t->interface_ino && s->block_ino == t->block_ino;
}

static int same_target_space(int dir, const UsbSsdTarget *expected, size_t bytes)
{
    UsbSsdTarget live;
    return target_with_space(dir, &live, bytes) && !memcmp(&live, expected, sizeof live);
}

static int same_target(int dir, const UsbSsdTarget *expected)
{
    return same_target_space(dir, expected, 1);
}

static int write_chunk(int fd, const unsigned char *data, size_t bytes)
{
    while (bytes) {
        ssize_t n = USBSSD_WRITE(fd, data, bytes);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return 0;
        data += n;
        bytes -= (size_t)n;
    }
    return 1;
}

static const char allowed_stem[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-";

/* Photo copy only. No encoded-stream endpoint or generic file writer. */
static int save_photo_locked(int dirfd,const UsbSsdTarget *target,const char *leaf,
                             const unsigned char *data,size_t bytes)
{
    char name[70];
    snprintf(name,sizeof name,"%s.part",leaf);
    int dir=fcntl(dirfd,F_DUPFD_CLOEXEC,3), fd=-1, rc=USBSSD_TARGET;
    if (dir<0 || !same_target_space(dir,target,bytes)) goto done;
    rc=USBSSD_IO;
    fd=openat(dir,name,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    if (fd<0 || fd_mount_id(fd)!=target->mount_id) goto done;
    while (bytes) {
        size_t count=bytes>16u*1024*1024 ? 16u*1024*1024 : bytes;
        if (!same_target_space(dir,target,count)) { rc=USBSSD_TARGET; goto done; }
        if (!write_chunk(fd,data,count)) goto done;
        bytes-=count;
        data+=count;
    }
    if (!same_target_space(dir,target,0)) { rc=USBSSD_TARGET; goto done; }
    if (USBSSD_SYNC(fd) || USBSSD_SYNC(dir)) goto done;
    rc=USBSSD_WRITTEN;
done:
    if (fd>=0 && close(fd) && rc==USBSSD_WRITTEN) rc=USBSSD_IO;
    if (rc==USBSSD_WRITTEN) {
        if (!same_target_space(dir,target,0)) rc=USBSSD_TARGET;
        else if (syscall(SYS_renameat2,dir,name,dir,leaf,RENAME_NOREPLACE)) rc=USBSSD_IO;
        else if (USBSSD_SYNC(dir) || !same_target_space(dir,target,0)) rc=USBSSD_UNCERTAIN;
    }
    if (dir>=0 && close(dir) && rc==USBSSD_WRITTEN) rc=USBSSD_UNCERTAIN;
    return rc;
}
