/* cp-test.c — QEMU guest memcpy-shim validation of CP memory access semantics.
 *
 * Validates the wildcard/pilot CP access patterns in the QEMU guest using a
 * plain mmap'd copy of cpapp-b.bin as the backing store. The shim interface
 * intentionally matches the wildcard sen_dma shape so CL engine logic can be
 * exercised unchanged in QEMU; on the camera only the implementation swaps.
 *
 * Coordinates: the guest's /cp/cpapp-b.bin is the QEMU-repacked image with a
 * constant -0x108000 shift vs true CP VAs (kit coordinates). All input
 * addresses here are kit true CP VAs; translation is offset = va - 0x108000.
 *
 * Output: CPTEST_* lines on stdout for console/imlog harvesting.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

#define SHIFT        0x108000u
#define CP_PAGE      4096u
#define ALIGN_MASK   0x3Fu
#define BACKING_SRC  "/cp/cpapp-b.bin"
#define BACKING_WORK "/tmp/cpmem.bin"

static unsigned char *g_img;
static size_t g_imglen;

/* wildcard-shaped transfer: dir 0 = cp->buf (read), 1 = buf->cp (write).
 * cp_va is a kit true CP VA. Returns 0 on success like sen_dma. */
static unsigned int senshim_xfer(unsigned int dir, unsigned long long cp_va,
                                 unsigned long long buf_physignored, void *buf, unsigned int len)
{
    (void)buf_physignored;
    if (cp_va < SHIFT) return 1;
    unsigned long long off = cp_va - SHIFT;
    if (off + len > g_imglen) return 2;
    if (len == 0 || len > CP_PAGE) return 3;
    if (dir == 0) memcpy(buf, g_img + off, len);
    else          memcpy(g_img + off, buf, len);
    return 0;
}

/* wildcard-shaped aligned span read: reads the 64B-aligned enclosing span */
static int cp_dma_read_span(unsigned int cp_va, unsigned int len, unsigned char *out)
{
    unsigned int al_start = cp_va & ~ALIGN_MASK;
    unsigned int al_end   = (cp_va + len + ALIGN_MASK) & ~ALIGN_MASK;
    unsigned int dma_len  = al_end - al_start;
    if (dma_len == 0 || dma_len > CP_PAGE) return -1;
    unsigned char tmp[CP_PAGE];
    if (senshim_xfer(0, al_start, 0, tmp, dma_len) != 0) return -2;
    memcpy(out, tmp + (cp_va - al_start), len);
    return 0;
}

static int cp_dma_write_contig(unsigned int cp_va, const unsigned char *src, unsigned int len)
{
    unsigned int al_start = cp_va & ~ALIGN_MASK;
    unsigned int al_end   = (cp_va + len + ALIGN_MASK) & ~ALIGN_MASK;
    unsigned int dma_len  = al_end - al_start;
    if (dma_len == 0 || dma_len > CP_PAGE) return -1;
    unsigned char tmp[CP_PAGE];
    if (senshim_xfer(0, al_start, 0, tmp, dma_len) != 0) return -2;
    memcpy(tmp + (cp_va - al_start), src, len);
    if (senshim_xfer(1, al_start, 0, tmp, dma_len) != 0) return -3;
    return 0;
}

static void hexout(const char *tag, const unsigned char *p, int n)
{
    printf("%s", tag);
    for (int i = 0; i < n; i++) printf("%02x", p[i]);
    printf("\n");
}

int main(void)
{
    printf("CPTEST_START\n");
    fflush(stdout);

    /* stage backing: copy image to a writable tmpfs file */
    int fi = open(BACKING_SRC, O_RDONLY);
    if (fi < 0) { printf("CPTEST_FAIL stage=open_src\n"); return 1; }
    struct stat st;
    if (fstat(fi, &st) != 0) { printf("CPTEST_FAIL stage=stat\n"); return 1; }
    g_imglen = (size_t)st.st_size;
    int fo = open(BACKING_WORK, O_RDWR | O_CREAT | O_TRUNC, 0600);
    if (fo < 0) { printf("CPTEST_FAIL stage=open_work\n"); return 1; }
    char blk[65536];
    size_t left = g_imglen;
    while (left) {
        ssize_t r = read(fi, blk, left < sizeof(blk) ? left : sizeof(blk));
        if (r <= 0) { printf("CPTEST_FAIL stage=copy_read\n"); return 1; }
        if (write(fo, blk, r) != r) { printf("CPTEST_FAIL stage=copy_write\n"); return 1; }
        left -= (size_t)r;
    }
    close(fi);
    g_img = mmap(NULL, g_imglen, PROT_READ | PROT_WRITE, MAP_SHARED, fo, 0);
    close(fo);
    if (g_img == MAP_FAILED) { printf("CPTEST_FAIL stage=mmap\n"); return 1; }
    printf("CPTEST_BACKING len=%#lx\n", (unsigned long)g_imglen);

    /* T1: geometry table anchor (kit VA 0xcb57c0, qemu-shifted backing) */
    {
        static const unsigned char expect[16] = {
            0x20,0x08,0x00,0x00,0x00,0x00,0x21,0x00,0xb7,0x02,0x96,0x01,0x30,0x08,0x00,0x00 };
        unsigned char got[16];
        if (cp_dma_read_span(0xcb57c0, 16, got) != 0) {
            printf("CPTEST_T1_FAIL rc=read\n");
        } else if (memcmp(got, expect, 16) != 0) {
            printf("CPTEST_T1_FAIL rc=mismatch\n");
            hexout("CPTEST_T1_GOT ", got, 16);
        } else {
            printf("CPTEST_T1_PASS geometry-anchor\n");
        }
    }

    /* T2: read-modify-write cycle on the geometry table (restored immediately) */
    {
        unsigned int va = 0xcb57c0;
        unsigned char orig[32], pat[32], verify[32];
        for (int i = 0; i < 32; i++) pat[i] = (unsigned char)(0xa5 ^ i);
        int stage = 0;
        if (cp_dma_read_span(va, 32, orig) != 0) stage = 1;
        if (!stage && cp_dma_write_contig(va, pat, 32) != 0) stage = 2;
        if (!stage && cp_dma_read_span(va, 32, verify) != 0) stage = 3;
        if (!stage && memcmp(verify, pat, 32) != 0) stage = 4;
        /* restore no matter what */
        int restore_rc = cp_dma_write_contig(va, orig, 32);
        unsigned char after[32];
        (void)cp_dma_read_span(va, 32, after);
        if (stage) {
            printf("CPTEST_T2_FAIL stage=%d\n", stage);
        } else if (restore_rc != 0 || memcmp(after, orig, 32) != 0) {
            printf("CPTEST_T2_FAIL stage=restore\n");
        } else {
            printf("CPTEST_T2_PASS rmw-cycle\n");
        }
    }

    /* T3: alignment edge cases — unaligned 3-byte write spanning a 64B boundary */
    {
        unsigned int va = (0xcb57c0 & ~ALIGN_MASK) + ALIGN_MASK - 1; /* ends +1 into next unit */
        unsigned char orig[3], pat[3] = {0x11, 0x22, 0x33}, verify[3];
        int ok = 1;
        if (cp_dma_read_span(va, 3, orig) != 0) ok = 0;
        if (ok && cp_dma_write_contig(va, pat, 3) != 0) ok = 0;
        if (ok && cp_dma_read_span(va, 3, verify) != 0) ok = 0;
        if (ok) ok = memcmp(verify, pat, 3) == 0;
        (void)cp_dma_write_contig(va, orig, 3);
        printf(ok ? "CPTEST_T3_PASS align-edge\n" : "CPTEST_T3_FAIL\n");
    }

    /* T4: bounds enforcement — out-of-range VA must be rejected */
    {
        unsigned char dummy[16];
        unsigned int rc = senshim_xfer(0, 0x1000, 0, dummy, 16); /* below shift window */
        printf(rc != 0 ? "CPTEST_T4_PASS bounds\n" : "CPTEST_T4_FAIL bounds\n");
    }

    munmap(g_img, g_imglen);
    printf("CPTEST_DONE\n");
    fflush(stdout);
    return 0;
}
