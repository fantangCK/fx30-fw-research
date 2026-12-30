/* Synthetic PS1008 layout: real partition starts and trailing gap, small
 * exFAT fixture instead of private sectors. CRC generator uses nibble steps. */
enum { DATA = 32768, DISK = DATA + LEN + 688 };
static unsigned char entries[32*S], headers[2][S];
static uint32_t fixture_crc(const unsigned char *p, size_t n)
{
    static const uint32_t lut[] = {
        0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,
        0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c
    };
    uint32_t c=UINT32_MAX;
    while (n--) {
        c ^= *p++;
        for (int i=0;i<2;i++) c=(c>>4)^lut[c&15];
    }
    return ~c;
}

static void seal_gpt(void)
{
    store(0,mbr,S);
    for (int i=0;i<2;i++) {
        unsigned char *h=headers[i];
        put(h+88,fixture_crc(entries,sizeof entries),4);
        put(h+16,0,4); put(h+16,fixture_crc(h,92),4);
        store(i ? DISK-1 : 1,h,S);
        store(i ? DISK-33 : 2,entries,sizeof entries);
    }
}

static void gpt_image(void)
{
    image(DATA);
    assert(!ftruncate(writer,(off_t)DISK*S));
    mbr[450]=0xee; put(mbr+454,1,4); put(mbr+458,UINT32_MAX,4);
    memset(headers,0,sizeof headers);
    for (int i=0;i<2;i++) {
        unsigned char *h=headers[i];
        memcpy(h,"EFI PART",8); put(h+8,0x10000,4); put(h+12,92,4);
        put(h+24,i ? DISK-1 : 1,8); put(h+32,i ? 1 : DISK-1,8);
        put(h+40,34,8); put(h+48,DISK-34,8); h[56]=0x11;
        put(h+72,i ? DISK-33 : 2,8); put(h+80,128,4); put(h+84,128,4);
    }
    memset(entries,0,sizeof entries);
    memcpy(entries,"\x16\xe3\xc9\xe3\x5c\x0b\xb8\x4d\x81\x7d\xf9\x2d\xf0\x02\x15\xae",16);
    memcpy(entries+128,"\xa2\xa0\xd0\xeb\xe5\xb9\x33\x44\x87\xc0\x68\xb6\xb7\x26\x99\xc7",16);
    entries[16]=0x22; entries[144]=0x33;
    put(entries+32,34,8); put(entries+40,DATA-1,8);
    put(entries+160,DATA,8); put(entries+168,DATA+LEN-1,8);
    seal_gpt();
}
