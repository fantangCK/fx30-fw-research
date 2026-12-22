#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "../modules/menu/diagnostics/look-check.inc"

static unsigned char cp[0x1330000];
static unsigned fail;
static int sample(void *ctx, unsigned a, unsigned char *out, unsigned n)
{
    (void)ctx;
    assert(!(a % 64) && n && !(n % 64) && n <= 1024 && a+n <= sizeof cp);
    assert((a >> 12) == ((a+n-1) >> 12));
    if (a == fail) return 0;
    memcpy(out, cp+a, n);
    return 1;
}

int main(int argc, char **argv)
{
    assert(argc == 3);
    FILE *image = fopen(argv[1], "rb"), *page = fopen(argv[2], "rb");
    assert(image && page);
    assert(fread(cp+0x108000,1,17220776,image) == 17220776);
    assert(fread(cp+0x1328000,1,4096,page) == 4096);
    fclose(image);
    fclose(page);
    assert(!check_look_tables(NULL, sample));
    assert(!strcmp(look_check_text, "MDCUG +++++ 00000000"));
    unsigned bad[] = {0xd29318,0x1043a6c,0x13285c8,0x1328d18,0x10b000+17279};
    for (unsigned i=0; i<5; i++) {
        cp[bad[i]] ^= 1;
        assert(!check_look_tables(NULL, sample));
        assert(look_check_text[6+i]=='X');
        cp[bad[i]] ^= 1;
    }
    fail=0x10c000;
    assert(!check_look_tables(NULL, sample));
    assert(!strcmp(look_check_text, "MDCUG ++++! 0010C000"));
    puts("PASS FX30 stock, 5 mismatches, read failure");
}

