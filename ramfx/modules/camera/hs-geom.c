/* HS 4K geometry tables: XAVC HS opens the HEVC encoder with the CP output
 * size, so the HEVC comb rows and the MP4 track height must agree with it.
 * Offsets and bytes are the stock 6.01 libmpr.so values cross-checked against
 * the reference 3840x2560 design; every write is guarded by the old bytes and
 * read back.  libmpr.so is mapped in the process that owns the media stack,
 * which need not be this one, so /proc/<pid>/mem is used. */
#include "../../features.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct site { unsigned off; const char *old_text, *new_text; };
static const struct site sites[] = {
    {0x2cb1b6, "7008", "000a"},         /* comb row 5: HEVC 4:2:0 10-bit */
    {0x2cb1e6, "7008", "000a"},         /* comb row 7: HEVC 4:2:2 10-bit */
    {0x2200a0, "060e8152", "06408152"}, /* MP4 track height (HEVC) */
};
#define SITE_COUNT (sizeof sites / sizeof sites[0])

static unsigned parse_hex(const char *text, unsigned char *out)
{
    unsigned len = 0;
    for (const char *p = text; p[0] && p[1] && len < 4; p += 2, ++len) {
        unsigned v = 0;
        for (int i = 0; i < 2; ++i) {
            int c = p[i];
            unsigned d = (c >= '0' && c <= '9') ? (unsigned)(c - '0')
                       : (c >= 'a' && c <= 'f') ? (unsigned)(c - 'a' + 10)
                       : (c >= 'A' && c <= 'F') ? (unsigned)(c - 'A' + 10) : 16u;
            if (d > 15) return 0;
            v = (v << 4) | d;
        }
        out[len] = (unsigned char)v;
    }
    return len;
}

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

static int find_mpr(pid_t *pid_out, unsigned long *base)
{
    if (base_of(getpid(), base)) { *pid_out = getpid(); return 0; }
    DIR *d = opendir("/proc");
    if (!d) return -1;
    struct dirent *e;
    int rc = -1;
    while ((e = readdir(d))) {
        if (e->d_name[0] < '1' || e->d_name[0] > '9') continue;
        pid_t pid = (pid_t)atoi(e->d_name);
        if (pid <= 0 || pid == getpid()) continue;
        unsigned long b = 0;
        if (!base_of(pid, &b)) continue;
        *pid_out = pid;
        *base = b;
        rc = 0;
        break;
    }
    closedir(d);
    return rc;
}

static int poke(int fd, unsigned long addr, unsigned char *buf, unsigned len, int write_it)
{
    if (lseek(fd, (off_t)addr, SEEK_SET) != (off_t)addr) return -1;
    ssize_t n = write_it ? write(fd, buf, len) : read(fd, buf, len);
    return n == (ssize_t)len ? 0 : -1;
}

/* want_new=1 applies 2560 rows, want_new=0 restores the stock 2160 rows.
 * Returns 0, -1 (library not mapped), -2 (guarded bytes differ), -3 (io). */
static int patch(int want_new)
{
    pid_t pid = 0;
    unsigned long base = 0;
    if (find_mpr(&pid, &base)) return -1;
    char path[32];
    snprintf(path, sizeof path, "/proc/%d/mem", (int)pid);
    int fd = open(path, O_RDWR);
    if (fd < 0) return -3;
    int rc = 0;
    for (unsigned i = 0; i < SITE_COUNT; ++i) {
        unsigned char old_b[4], new_b[4], cur[4], back[4];
        unsigned olen = parse_hex(sites[i].old_text, old_b);
        unsigned nlen = parse_hex(sites[i].new_text, new_b);
        if (!olen || olen != nlen) { rc = -2; break; }
        const unsigned char *want = want_new ? new_b : old_b;
        const unsigned char *other = want_new ? old_b : new_b;
        unsigned long at = base + sites[i].off;
        if (poke(fd, at, cur, olen, 0)) { rc = -3; break; }
        if (!memcmp(cur, want, olen)) continue;
        if (memcmp(cur, other, olen)) { rc = -2; break; }
        if (poke(fd, at, (unsigned char *)want, olen, 1)) { rc = -3; break; }
        if (poke(fd, at, back, olen, 0)) { rc = -3; break; }
        if (memcmp(back, want, olen)) { rc = -3; break; }
    }
    close(fd);
    return rc;
}

int ramfx_hs_geom_apply(void){return patch(1);}
int ramfx_hs_geom_restore(void){return patch(0);}
