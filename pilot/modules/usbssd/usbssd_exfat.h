#ifndef USBSSD_EXFAT_H
#define USBSSD_EXFAT_H

#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

/* Whole-disk LBAs in 512-byte sectors. A candidate is NOT write permission,
 * a mount decision, or evidence that the medium will remain unchanged. */
typedef struct { uint64_t first, sectors; uint32_t serial; } UsbSsdVolume;

static uint32_t usbex_u32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t usbex_u64(const unsigned char *p)
{
    return usbex_u32(p) | (uint64_t)usbex_u32(p + 4) << 32;
}

static int usbex_zero(const unsigned char *p, unsigned n)
{
    while (n--) if (*p++) return 0;
    return 1;
}

/* All reads, including the MBR, are relative to a checked extent. Never
 * change the caller's file position or try to repair a short sector. */
#ifndef USBSSD_EXFAT_PREAD
#define USBSSD_EXFAT_PREAD pread
#endif
static int usbex_read(int fd, const UsbSsdVolume *v, uint64_t sector, unsigned char *buf)
{
    if (sector >= v->sectors) return 0;
    uint64_t pos = (v->first + sector) * 512;
    off_t offset = (off_t)pos;
    if (offset < 0 || (uint64_t)offset != pos) return 0;
    ssize_t n;
    do { n = USBSSD_EXFAT_PREAD(fd, buf, 512, offset); } while (n < 0 && errno == EINTR);
    return n == 512;
}

/* Fixed 512-byte GPT profile. No recovery from a single copy and no
 * geometry supplied by an unchecked header is ever used to form an I/O. */
static uint32_t usbex_crc(uint32_t c, const unsigned char *p, unsigned n)
{
    while (n--) {
        c ^= *p++;
        for (unsigned i=0; i<8; ++i) c=(c>>1)^((c&1) ? 0xedb88320u : 0);
    }
    return c;
}

static int usbex_header(unsigned char *h, uint64_t n, int backup)
{
    if (memcmp(h,"EFI PART",8) || usbex_u32(h+8)!=0x10000 || usbex_u32(h+12)!=92 ||
        usbex_u32(h+20) || usbex_u64(h+24)!=(backup ? n-1 : 1) ||
        usbex_u64(h+32)!=(backup ? 1 : n-1) || usbex_u64(h+40)!=34 ||
        usbex_u64(h+48)!=n-34 || usbex_zero(h+56,16) ||
        usbex_u64(h+72)!=(backup ? n-33 : 2) || usbex_u32(h+80)!=128 ||
        usbex_u32(h+84)!=128 || !usbex_zero(h+92,420)) return 0;
    uint32_t expected=usbex_u32(h+16);
    memset(h+16,0,4); /* scratch copy of the header, never written back */
    return ~usbex_crc(UINT32_MAX,h,92)==expected;
}

static int usbex_gpt(int fd, const unsigned char *mbr, UsbSsdVolume *v)
{
    /* Only the measured Windows layout: Microsoft Reserved, then Basic Data.
     * No ESP, hybrid MBR, additional volumes, attributes or heuristic choice. */
    static const unsigned char msr[16]={0x16,0xe3,0xc9,0xe3,0x5c,0x0b,0xb8,0x4d,
                                       0x81,0x7d,0xf9,0x2d,0xf0,0x02,0x15,0xae};
    static const unsigned char basic[16]={0xa2,0xa0,0xd0,0xeb,0xe5,0xb9,0x33,0x44,
                                         0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7};
    uint64_t n=v->sectors;
    uint32_t cover=usbex_u32(mbr+458);
    /* PS1008 reports a saturated protective length even below 2 TiB. */
    if (mbr[446] || usbex_u32(mbr+454)!=1 || (cover!=UINT32_MAX && cover!=n-1) ||
        !usbex_zero(mbr+462,48)) return 0;
    unsigned char a[512], b[512], disk_id[16];
    if (!usbex_read(fd,v,1,a) || !usbex_read(fd,v,n-1,b) || !usbex_header(a,n,0) ||
        !usbex_header(b,n,1) || memcmp(a+56,b+56,16) || usbex_u32(a+88)!=usbex_u32(b+88))
        return 0;
    memcpy(disk_id,a+56,16);
    uint32_t expected=usbex_u32(a+88), crc=UINT32_MAX;
    uint64_t first=0, last=0;
    for (unsigned i=0; i<32; ++i) {
        if (!usbex_read(fd,v,2+i,a) || !usbex_read(fd,v,n-33+i,b) || memcmp(a,b,512))
            return 0;
        crc=usbex_crc(crc,a,512);
        if (i) {
            if (!usbex_zero(a,512)) return 0;
            continue;
        }
        if (memcmp(a,msr,16) || memcmp(a+128,basic,16) || !usbex_zero(a+256,256) ||
            usbex_zero(a+16,16) || usbex_zero(a+144,16) || !memcmp(a+16,a+144,16) ||
            !memcmp(a+16,disk_id,16) || !memcmp(a+144,disk_id,16) ||
            usbex_u64(a+48) || usbex_u64(a+176)) return 0;
        first=usbex_u64(a+160); last=usbex_u64(a+168);
        if (usbex_u64(a+32)!=34 || first<=34 || usbex_u64(a+40)!=first-1 ||
            first>last || last>n-34) return 0;
    }
    if (~crc!=expected) return 0;
    v->first=first;
    v->sectors=last-first+1;
    return 1; /* still subject to all exFAT checks and the native receipt */
}

static int usbex_layout(int fd, const unsigned char *b, UsbSsdVolume *v)
{
    if (b[510] != 0x55 || b[511] != 0xaa) return 0;
    /* Don't reinterpret a damaged VBR as partition metadata. Require the
     * would-be partition slots of a superfloppy to be unambiguous padding. */
    if (!memcmp(b + 3, "EXFAT   ", 8)) {
        for (unsigned i = 446; i < 510; ++i)
            if (b[i] && b[i] != 0xf4) return 0;
        return 1;
    }
    if (b[450] == 0xee) return usbex_gpt(fd, b, v);
    uint64_t disk = v->sectors;
    for (unsigned i = 446; i < 510; i += 16) {
        const unsigned char *p = b + i;
        if (usbex_zero(p, 16)) continue;
        if (v->first || (p[0] && p[0] != 0x80) || p[4] != 0x07) return 0;
        v->first = usbex_u32(p + 8);
        v->sectors = usbex_u32(p + 12);
        if (!v->first || !v->sectors || v->first + v->sectors > disk ||
            v->first + v->sectors > (UINT64_C(1) << 32)) return 0;
    }
    return v->first != 0;
}

static int usbex_boot(int fd, const UsbSsdVolume *v, unsigned char *boot)
{
    unsigned char a[512], b[512];
    uint32_t sum = 0;
    for (unsigned s = 0; s < 11; ++s) {
        /* Reuse the superfloppy sector used to classify the layout. */
        if (!s && !v->first) memcpy(a, boot, 512);
        else if (!usbex_read(fd, v, s, a)) return 0;
        if (!usbex_read(fd, v, s + 12, b)) return 0;
        if (!s) {
            /* The checksum omits VolumeFlags and PercentInUse. Reject any
             * flags (including dirty/media failure) in either copy. Only
             * the two legal usage estimates may differ. */
            if (a[106] || a[107] || b[106] || b[107] ||
                (a[112] > 100 && a[112] != 255) || (b[112] > 100 && b[112] != 255))
                return 0;
            b[112] = a[112];
            memcpy(boot, a, 512);
        } else if (s <= 8 && usbex_u32(a + 508) != 0xaa550000u) return 0;
        if (s == 10 && !usbex_zero(a, 512)) return 0;
        /* Identical checksum inputs imply one computed sum for BOTH copies. */
        if (memcmp(a, b, 512)) return 0;
        for (unsigned i = 0; i < 512; ++i) {
            if (!s && (i == 106 || i == 107 || i == 112)) continue;
            sum = ((sum >> 1) | (sum << 31)) + a[i];
        }
    }
    if (!usbex_read(fd, v, 11, a) || !usbex_read(fd, v, 23, b)) return 0;
    for (unsigned i = 0; i < 512; i += 4)
        if (usbex_u32(a + i) != sum || usbex_u32(b + i) != sum) return 0;
    return 1;
}

static int usbex_cluster(uint32_t c, uint32_t count)
{
    return c >= 2 && c - 2 < count;
}

/* Look for both mandatory system entries, not just a readable zero-filled
 * sector. Bound work even for cyclic chains or a 32 MiB cluster. This does
 * not check file entry sets, bitmap contents or the up-case table payload. */
static int usbex_root(int fd, const UsbSsdVolume *v, uint32_t fat, uint32_t heap,
                      uint32_t count, uint32_t cluster, unsigned shift)
{
    unsigned char buf[512];
    uint32_t bitmap = 0, upcase = 0;
    enum { MAX_SECTORS = 64 };
    uint32_t visited[MAX_SECTORS];
    unsigned used = 0, budget = MAX_SECTORS;
    int label = 0;
    if (!usbex_read(fd, v, fat, buf) || usbex_u32(buf) != 0xfffffff8u ||
        usbex_u32(buf + 4) != UINT32_MAX) return 0;
    while (budget) {
        if (!usbex_cluster(cluster, count) || cluster == bitmap || cluster == upcase ||
            !usbex_read(fd, v, (uint64_t)fat + cluster / 128, buf)) return 0;
        /* Each iteration consumes at least one sector of the budget. */
        for (unsigned j = 0; j < used; ++j) if (cluster == visited[j]) return 0;
        visited[used++] = cluster;
        uint32_t next = usbex_u32(buf + (cluster % 128) * 4);
        if (next != UINT32_MAX && (!usbex_cluster(next, count) || next == cluster)) return 0;
        uint64_t start = heap + ((uint64_t)(cluster - 2) << shift);
        for (unsigned s = 0; s < (1u << shift); ++s) {
            if (!budget || !usbex_read(fd, v, start + s, buf)) return 0;
            --budget;
            for (unsigned i = 0; i < 512; i += 32) {
                const unsigned char *e = buf + i;
                if (!e[0]) return next == UINT32_MAX && bitmap && upcase;
                if (!(e[0] & 0x80)) continue; /* deleted */
                if (e[0] == 0x83) {
                    if (label || e[1] > 11) return 0;
                    label = 1;
                    continue;
                }
                if (e[0] == 0x85 || e[0] == 0xc0 || e[0] == 0xc1) continue;
                uint32_t c = usbex_u32(e + 20);
                uint64_t bytes = usbex_u64(e + 24);
                if (!usbex_cluster(c, count) || c == bitmap || c == upcase) return 0;
                for (unsigned j = 0; j < used; ++j) if (c == visited[j]) return 0;
                if (e[0] == 0x81) {
                    if (bitmap || e[1] || bytes != ((uint64_t)count + 7) / 8) return 0;
                    bitmap = c;
                } else if (e[0] == 0x82) {
                    if (upcase || !bytes || (bytes & 1) || bytes > 65536u * 2) return 0;
                    upcase = c;
                } else return 0;
            }
        }
        if (next == UINT32_MAX) return bitmap && upcase;
        cluster = next;
    }
    return 0;
}

/* 1 = read-only candidate, 0 = unsupported, ambiguous or unreadable (out
 * cleared). The caller owns fd and supplies the whole disk's sector count. */
static int usbssd_exfat_checked(int fd, uint64_t disk_sectors, UsbSsdVolume *out,
                                uint64_t first, uint64_t length, int *partition_ok)
{
    if (partition_ok) *partition_ok=0;
    if (!out) return 0;
    *out = (UsbSsdVolume){0};
    UsbSsdVolume v = { 0, disk_sectors, 0 };
    unsigned char b[512];
    if (fd < 0 || disk_sectors < 2048 || disk_sectors > INT64_MAX / 512 ||
        !usbex_read(fd, &v, 0, b) || !usbex_layout(fd, b, &v) || v.sectors < 2048) return 0;
    /* Reject unexpected extents before following any partition-relative LBA. */
    if (length && (v.first!=first || v.sectors!=length)) return 0;
    if (partition_ok) *partition_ok=1;
    if (!usbex_boot(fd, &v, b)) return 0;

    /* exFAT 1.00, 512 bytes/sector, one FAT, exact container geometry. */
    if (memcmp(b, "\xeb\x76\x90" "EXFAT   ", 11) || !usbex_zero(b + 11, 53) ||
        usbex_u64(b + 64) != v.first || usbex_u64(b + 72) != v.sectors ||
        b[104] || b[105] != 1 || b[108] != 9 || b[109] > 15 || b[110] != 1 ||
        !usbex_zero(b + 113, 7) || b[510] != 0x55 || b[511] != 0xaa) return 0;
    uint32_t fat = usbex_u32(b + 80), size = usbex_u32(b + 84);
    uint32_t heap = usbex_u32(b + 88), count = usbex_u32(b + 92);
    uint32_t root = usbex_u32(b + 96);
    if (fat < 24 || (uint64_t)fat + size > heap || heap >= v.sectors ||
        !count || count > 0xfffffff5u || count != ((v.sectors - heap) >> b[109]) ||
        (uint64_t)size * 128 < (uint64_t)count + 2 || !usbex_cluster(root, count)) return 0;
    v.serial = usbex_u32(b + 100);
    if (!usbex_root(fd, &v, fat, heap, count, root, b[109]) ||
        !usbex_read(fd, &v, v.sectors - 1, b)) return 0;
    *out = v;
    return 1;
}

static inline int usbssd_exfat_probe(int fd, uint64_t disk_sectors, UsbSsdVolume *out)
{
    return usbssd_exfat_checked(fd,disk_sectors,out,0,0,NULL);
}

#endif
