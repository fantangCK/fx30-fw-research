/* 5.7K OG playback freeze guard: while og57 is active, movie playback of any
 * clip that passes validation hard-freezes the camera, because playback runs
 * through the og57-rewritten machine-wide video pipeline. Decode-level failures
 * can never produce clean errors (pb57 sabotage proved failure=freeze), and a
 * plain no-op of the start procedure soft-hangs the player state machine
 * (camera test round 3: returning 0 makes the caller believe playback started,
 * so it waits forever). The only safe outcome is the firmware's own rejection
 * path.
 *
 * ProcInIdlePbStart (libmpr 6.01, file offset 0xffa00) contains the validation
 * loop itself: at 0xffa8c it iterates a 12-entry supported-format table,
 * comparing the clip's format key; a match proceeds to playback setup, while
 * no match falls out at 0xffc34, which posts error event 0x171 and returns
 * normally - the exact path foreign clips take when the camera says playback
 * is impossible. The patch therefore replaces the loop head instruction at
 * 0xffa8c (lsl x3,x1,#4) with an unconditional branch to 0xffc34: every clip
 * is rejected through the native error path, no decoder ever opens and the
 * state machine is properly informed. Removed when og57 is left.
 *
 * libmpr.so need not live in this process, so writes go through
 * /proc/<pid>/mem. When the target is this very process the icache is synced
 * with the dc cvau/ic ivau sequence the av-cam patches use; cross-process
 * writes rely on the function being cold in icache and are verified by
 * readback. */
#include "../../features.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define PBVALID_OFF 0xffa8cu   /* validation loop head inside ProcInIdlePbStart */
static const unsigned char pbvalid_stock[4] = {0x23,0xec,0x7c,0xd3};  /* lsl x3,x1,#4 */
static const unsigned char pbvalid_block[4] = {0x6a,0x00,0x00,0x14};  /* b 0xffc34 */

static int base_of(pid_t pid, unsigned long *base)
{
    char path[32], line[256];
    snprintf(path, sizeof path, "/proc/%d/maps", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int found = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strstr(line, "libmpr.so")) continue;
        unsigned long start = 0, end = 0, off = 1;
        if (sscanf(line, "%lx-%lx %*s %lx", &start, &end, &off) != 3) continue;
        if (off != 0) continue;
        if (!found || start < *base) { *base = start; found = 1; }
    }
    fclose(f);
    return found;
}

static pid_t find_mpr(unsigned long *base)
{
    if (base_of(getpid(), base)) return getpid();
    DIR *d = opendir("/proc");
    if (!d) return -1;
    struct dirent *e;
    pid_t found = -1;
    while ((e = readdir(d))) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        pid_t pid = (pid_t)atoi(e->d_name);
        if (pid <= 0 || pid == getpid()) continue;
        unsigned long b = 0;
        if (base_of(pid, &b)) { *base = b; found = pid; break; }
    }
    closedir(d);
    return found;
}

static int rw_mem(pid_t pid, unsigned long addr, unsigned char *buf, unsigned len, int write_it)
{
    char path[32];
    snprintf(path, sizeof path, "/proc/%d/mem", (int)pid);
    int fd = open(path, write_it ? O_RDWR : O_RDONLY);
    if (fd < 0) return -1;
    int rc = -1;
    if (lseek(fd, (off_t)addr, SEEK_SET) == (off_t)addr) {
        ssize_t n = write_it ? write(fd, buf, len) : read(fd, buf, len);
        if (n == (ssize_t)len) rc = 0;
    }
    close(fd);
    return rc;
}

/* enable=1 forces every playback start onto the native validation-failure
 * path, enable=0 restores stock.
 * Returns 0 on success, 1 when already in the desired state, negative on
 * error: -1 library not found, -2 foreign bytes (neither stock nor target),
 * -3 io failure. Writes are verified by readback. */
int ramfx_og57_pbblock(int enable)
{
    unsigned long base = 0;
    pid_t pid = find_mpr(&base);
    if (pid < 0) return -1;
    unsigned long addr = base + PBVALID_OFF;
    const unsigned char *want = enable ? pbvalid_block : pbvalid_stock;
    const unsigned char *other = enable ? pbvalid_stock : pbvalid_block;

    unsigned char cur[4];
    if (rw_mem(pid, addr, cur, 4, 0)) return -3;
    if (!memcmp(cur, want, 4)) return 1;
    if (memcmp(cur, other, 4)) return -2;

    if (rw_mem(pid, addr, (unsigned char *)want, 4, 1)) return -3;
    if (pid == getpid()) {
#if defined(__aarch64__)
        uintptr_t lo = (uintptr_t)addr & ~(uintptr_t)63;
        uintptr_t hi = ((uintptr_t)addr + 4 + 63) & ~(uintptr_t)63;
        for (uintptr_t a = lo; a < hi; a += 64)
            __asm__ volatile("dc cvau, %0" :: "r"(a) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
        for (uintptr_t a = lo; a < hi; a += 64)
            __asm__ volatile("ic ivau, %0" :: "r"(a) : "memory");
        __asm__ volatile("dsb ish" ::: "memory");
        __asm__ volatile("isb" ::: "memory");
#endif
    }
    if (rw_mem(pid, addr, cur, 4, 0)) return -3;
    return !memcmp(cur, want, 4) ? 0 : -3;
}
