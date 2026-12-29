/* Only the fixture builder can write. Probe an independent O_RDONLY fd. */
enum { S = 512, LEN = 4096, PART = 2048, FAT = 24, HEAP = 32,
       COUNT = (LEN - HEAP) / 4, ROOT = 5, DIR = HEAP + (ROOT - 2) * 4 };
static const uint32_t serial = 0xfedcba98;
static unsigned char boot[12*S], mbr[S], fat[S], root[S];
static int writer, reader;

static void put(unsigned char *p, uint64_t v, int n)
{
    while (n--) { *p++ = (unsigned char)v; v >>= 8; }
}

static void store(uint64_t lba, const void *data, size_t bytes)
{
    assert(pwrite(writer, data, bytes, (off_t)(lba * S)) == (ssize_t)bytes);
}

static void seal(void)
{
    uint32_t sum = 0;
    for (int i = 0; i < 11*S; ++i) {
        if (i == 106 || i == 107 || i == 112) continue;
        sum = (sum >> 1) + ((sum & 1) ? 0x80000000u : 0) + boot[i];
    }
    for (int i = 11*S; i < 12*S; i += 4) put(boot + i, sum, 4);
}

static void pair(unsigned first)
{
    store(first, boot, sizeof boot);
    store(first + 12, boot, sizeof boot);
}

static void image(unsigned first)
{
    assert(!ftruncate(writer, 0));
    assert(!ftruncate(writer, (off_t)(first + LEN) * S));
    memset(mbr, 0, S);
    mbr[450] = 7;
    put(mbr + 454, first, 4);
    put(mbr + 458, LEN, 4);
    put(mbr + 510, 0xaa55, 2);
    if (first) store(0, mbr, S);
    memset(boot, 0, sizeof boot);
    memcpy(boot, "\xeb\x76\x90" "EXFAT   ", 11);
    put(boot + 64, first, 8);
    put(boot + 72, LEN, 8);
    put(boot + 80, FAT, 4);
    put(boot + 84, HEAP - FAT, 4);
    put(boot + 88, HEAP, 4);
    put(boot + 92, COUNT, 4);
    put(boot + 96, ROOT, 4);
    put(boot + 100, serial, 4);
    boot[105] = 1;
    boot[108] = 9;
    boot[109] = 2;
    boot[110] = 1;
    boot[111] = 0x80;
    for (int i = 1; i <= 9; ++i) put(boot + i*S - 2, 0xaa55, 2);
    seal();
    pair(first);
    memset(fat, 0, S);
    memset(fat, 0xff, 6 * 4);
    fat[0] = 0xf8;
    put(fat + 3 * 4, 4, 4);
    store(first + FAT, fat, S);
    memset(root, 0, S);
    root[0] = 0x83;
    root[32] = 0x81;
    put(root + 52, 2, 4);
    put(root + 56, (COUNT + 7) / 8, 8);
    root[64] = 0x82;
    put(root + 84, 3, 4);
    put(root + 88, 3000, 8);
    store(first + DIR, root, S);
}
