#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../usbssd/usbssd_exfat.h"

#include "test_usbssd_exfat_image.inc"
#include "test_usbssd_gpt_image.inc"
static unsigned checks;

typedef struct { int off, width; uint64_t value; } Field;

static void expect(uint64_t disk, int ok, uint64_t first, uint64_t length)
{
    UsbSsdVolume v = { 1, 2, 3 };
    int result = usbssd_exfat_probe(reader, disk, &v);
    if (result != ok) fprintf(stderr, "case %u: expected %d, got %d\n", checks + 1, ok, result);
    assert(result == ok);
    assert(v.first == first && v.sectors == length && v.serial == (ok ? serial : 0));
    assert(lseek(reader, 0, SEEK_CUR) == 17);
    ++checks;
}

static void reject(uint64_t disk) { expect(disk, 0, 0, 0); }

static void layouts(void)
{
    image(0);
    expect(LEN, 1, 0, LEN);
    reject(0);
    reject(23);
    reject(LEN - 1);
    reject(UINT64_MAX);
    assert(!usbssd_exfat_probe(reader, LEN, NULL));
    UsbSsdVolume v;
    assert(!usbssd_exfat_probe(-1, LEN, &v));
    memcpy(boot + 446, mbr + 446, 16);
    put(boot + 454, 1, 4);
    seal();
    pair(0);
    reject(LEN);

    image(PART);
    const unsigned disk = PART + LEN;
    expect(disk, 1, PART, LEN);
    reject(disk - 1);
    memcpy(mbr + 494, mbr + 446, 16);
    memset(mbr + 446, 0, 16);
    mbr[494] = 0x80;
    store(0, mbr, S);
    expect(disk, 1, PART, LEN);
    memcpy(mbr + 446, mbr + 494, 16);
    store(0, mbr, S);
    reject(disk);
    static const Field bad[] = {
        {510,2,0}, {446,1,1}, {450,1,0xee}, {450,1,0x0f}, {450,1,0x0c},
        {454,4,0}, {454,4,UINT32_MAX}, {458,4,0}, {458,4,23}, {458,4,LEN-1},
        {458,4,UINT32_MAX}, {463,1,1}
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        image(PART);
        put(mbr + bad[i].off, bad[i].value, bad[i].width);
        store(0, mbr, S);
        reject(disk);
    }
    image(PART);
    put(boot + 64, 0, 8);
    seal();
    pair(PART);
    reject(disk);
}

static void gpt_checks(void)
{
    assert(fixture_crc((const unsigned char *)"123456789",9)==0xcbf43926);
    gpt_image(); expect(DISK,1,DATA,LEN);
    put(mbr+458,DISK-1,4); seal_gpt(); expect(DISK,1,DATA,LEN);
    reject(DISK-1); reject(DISK+1);
#define BAD_GPT(edit) do { gpt_image(); edit; seal_gpt(); reject(DISK); } while (0)
    /* Re-seal bad metadata to test semantics, not just the checksum. */
    BAD_GPT(mbr[446]=0x80); BAD_GPT(mbr[454]=2); BAD_GPT(mbr[458]=1);
    BAD_GPT(mbr[466]=7); BAD_GPT(headers[0][0]=0); BAD_GPT(headers[1][32]=2);
    BAD_GPT(headers[0][12]=96); BAD_GPT(headers[0][20]=1); BAD_GPT(headers[1][56]++);
    BAD_GPT(headers[0][56]=headers[1][56]=0); BAD_GPT(headers[1][72]=2);
    BAD_GPT(headers[0][80]=129); BAD_GPT(headers[1][84]=64); BAD_GPT(headers[0][92]=1);
    BAD_GPT(headers[1][40]=33); BAD_GPT(put(headers[0]+48,DISK-33,8));
    BAD_GPT(entries[0]=0); BAD_GPT(entries[128]=0); BAD_GPT(entries[16]=0);
    BAD_GPT(entries[144]=entries[16]); BAD_GPT(entries[144]=headers[0][56]);
    BAD_GPT(entries[48]=1); BAD_GPT(entries[183]=0x10); BAD_GPT(entries[256]=1);
    BAD_GPT(entries[sizeof entries-1]=1); BAD_GPT(put(entries+32,33,8));
    BAD_GPT(put(entries+40,DATA,8)); BAD_GPT(put(entries+160,DATA-1,8));
    BAD_GPT(put(entries+168,DISK-33,8)); BAD_GPT(put(entries+168,UINT64_MAX,8));
    BAD_GPT(put(entries+168,DATA-1,8)); BAD_GPT(put(entries+168,DATA+LEN-2,8));
    BAD_GPT(memcpy(entries,entries+128,16));
#undef BAD_GPT
    gpt_image(); headers[1][16]^=1; store(DISK-1,headers[1],S); reject(DISK);
    gpt_image(); headers[0][16]^=1; store(1,headers[0],S); reject(DISK);
    gpt_image(); entries[56]^=1; store(DISK-33,entries,S); reject(DISK);
    store(2,entries,S); reject(DISK); /* identical arrays, stale array CRC */
    gpt_image(); boot[106]=2; pair(DATA); reject(DISK);
    gpt_image(); put(boot+64,0,8); seal(); pair(DATA); reject(DISK);
    gpt_image(); assert(!ftruncate(writer,(off_t)DISK*S-1)); reject(DISK);
}

static void boot_regions(void)
{
    /* Reject bad geometry even with two matching, re-sealed copies. */
    static const Field bad[] = {
        {0,1,0}, {3,1,'N'}, {63,1,1}, {64,8,1}, {72,8,UINT64_MAX},
        {72,8,0}, {80,4,23}, {84,4,7}, {84,4,UINT32_MAX}, {88,4,HEAP-1},
        {88,4,LEN}, {92,4,0}, {92,4,COUNT+1}, {92,4,COUNT-1},
        {92,4,UINT32_MAX}, {96,4,1}, {96,4,COUNT+2}, {104,2,0x101},
        {106,2,1}, {106,2,2}, {106,2,4}, {106,2,8}, {107,1,1}, {108,1,12},
        {109,1,16}, {109,1,255}, {110,1,2}, {112,1,101}, {119,1,1},
        {510,2,0}, {9*S-4,1,1}, {10*S,1,1}
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        image(0);
        put(boot + bad[i].off, bad[i].value, bad[i].width);
        seal();
        pair(0);
        reject(LEN);
    }
    for (unsigned copy = 0; copy <= 12; copy += 12) {
        image(0);
        boot[112] = 0xff; /* mutable, excluded from checksum */
        store(copy, boot, sizeof boot);
        expect(LEN, 1, 0, LEN);
        boot[106] = 2; /* also excluded, but never acceptable */
        store(copy, boot, sizeof boot);
        reject(LEN);
        image(0);
        boot[sizeof boot - 1] ^= 1;
        store(copy, boot, sizeof boot);
        reject(LEN);
        image(0);
        boot[100] ^= 1;
        seal();
        store(copy, boot, sizeof boot);
        reject(LEN);
    }
    image(0);
    boot[9*S + 25] ^= 1; /* identical corruption with original checksums */
    pair(0);
    reject(LEN);
}

static void directories(void)
{
    image(0);
    assert(!ftruncate(writer, (off_t)DIR*S + S - 1));
    reject(LEN);
    image(0);
    assert(!ftruncate(writer, (off_t)LEN*S - 1));
    reject(LEN);
    image(0);
    put(boot + 96, ROOT + 1, 4); /* allocated, but the actual sector is blank */
    seal();
    pair(0);
    put(fat + (ROOT + 1) * 4, UINT32_MAX, 4);
    store(FAT, fat, S);
    reject(LEN);
    const uint32_t links[] = { 0, 1, ROOT, COUNT + 2, 0xfffffff7 };
    for (size_t i = 0; i < sizeof links / sizeof *links; ++i) {
        image(0);
        put(fat + ROOT * 4, links[i], 4);
        store(FAT, fat, S);
        reject(LEN);
    }
    const Field bad[] = {
        {0,1,0xff}, {1,1,12}, {32,1,0}, {33,1,1}, {52,4,0}, {56,8,1}, {64,1,0},
        {84,4,COUNT+2}, {84,4,ROOT}, {84,4,2}, {88,8,0}, {88,8,UINT64_MAX}, {96,1,0xff}
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        image(0);
        put(root + bad[i].off, bad[i].value, bad[i].width);
        store(DIR, root, S);
        reject(LEN);
    }
    image(0);
    store(DIR + 1, root, S);
    memset(root, 0, S);
    for (int i = 0; i < S; i += 32) root[i] = 0x05; /* deleted entries */
    store(DIR, root, S);
    expect(LEN, 1, 0, LEN);
}

static void fragmented_root(void)
{
    /* Cross a FAT sector boundary to the last legal cluster. */
    unsigned char deleted[S] = {0}, last[S] = {0};
    for (int i = 0; i < S; i += 32) deleted[i] = 0x05;
    image(0);
    const unsigned end = COUNT + 1;
    put(fat + ROOT * 4, end, 4);
    store(FAT, fat, S);
    put(last + (end % 128) * 4, UINT32_MAX, 4);
    store(FAT + end / 128, last, S);
    for (int i = 0; i < 4; ++i) store(DIR + i, deleted, S);
    store(LEN - 4, root, S);
    expect(LEN, 1, 0, LEN);
    put(root + 52, ROOT, 4); /* bitmap aliases the previous directory cluster */
    store(LEN - 4, root, S);
    reject(LEN);
    for (int i = 0; i < 4; ++i) store(LEN - 4 + i, deleted, S);
    put(last + (end % 128) * 4, ROOT, 4);
    store(FAT + end / 128, last, S);
    reject(LEN);
}

static void large_offsets(void)
{
    /* First byte of the root is beyond 4 GiB; no large allocation. */
    const uint32_t clusters = 32769, end = clusters + 1;
    const uint64_t length = 512 + (uint64_t)clusters * 256;
    image(0);
    assert(!ftruncate(writer, (off_t)(length * S)));
    put(boot + 72, length, 8);
    put(boot + 84, 512 - FAT, 4);
    put(boot + 88, 512, 4);
    put(boot + 92, clusters, 4);
    put(boot + 96, end, 4);
    boot[109] = 8;
    seal();
    pair(0);
    unsigned char last[S] = {0};
    put(last + (end % 128) * 4, UINT32_MAX, 4);
    store(FAT + end / 128, last, S);
    put(root + 56, (clusters + 7) / 8, 8);
    store(length - 256, root, S);
    expect(length, 1, 0, length);
    /* No end marker within the 64-sector read budget. */
    for (int i = 96; i < S; i += 32) root[i] = 0x05;
    store(length - 256, root, S);
    root[0] = root[32] = root[64] = 0x05;
    for (unsigned i = 1; i < 64; ++i) store(length - 256 + i, root, S);
    reject(length);
    root[S - 32] = 0;
    store(length - 256 + 63, root, S);
    expect(length, 1, 0, length);
}

int main(void)
{
    char name[] = "/tmp/usbssd-exfat-XXXXXX";
    writer = mkstemp(name);
    assert(writer >= 0);
    reader = open(name, O_RDONLY);
    assert(reader >= 0 && !unlink(name));
    assert(lseek(reader, 17, SEEK_SET) == 17);
    layouts();
    gpt_checks();
    boot_regions();
    directories();
    fragmented_root();
    large_offsets();
    assert(!close(reader) && !close(writer));
    printf("usbssd exFAT: %u candidate checks passed\n", checks);
    return 0;
}
