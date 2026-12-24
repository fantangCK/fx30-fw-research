/* Build on Linux with -fsanitize=undefined,bounds -fno-sanitize-recover=all.
 * Only a sparse temporary file is mapped. argv[1] is the stock av.bin. */
#ifdef RAMFX_AVDEC8K_TEST
#define RAMFX_DEC_FIXTURE
#else
#define RAMFX_PB_FIXTURE
#endif
#include "../modules/camera/og-menu/og4-playback.h"
#include <assert.h>

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *tmp = tmpfile();
    int av = open(argv[1], O_RDONLY);
    assert(tmp && av >= 0);
    struct pb_ctx c = {.fd = fileno(tmp)};
    for (unsigned i = 0; i <= PB_NPAGES; i++) {
        u32 off = i == PB_NPAGES ? PB_DATA_PAGE : pb_pages[i];
        u8 buf[AD_PAGE];
        assert(pread(av, buf, AD_PAGE, off) == AD_PAGE);
        assert(pwrite(c.fd, buf, AD_PAGE, AVCAM_PHYS + off) == AD_PAGE);
        void *m = mmap(NULL, AD_PAGE, PROT_READ | PROT_WRITE, MAP_SHARED, c.fd, AVCAM_PHYS + off);
        assert(m != MAP_FAILED);
        if (i == PB_NPAGES) c.data = m;
        else c.code[i] = m;
    }
    assert(pb_state(&c) == 0);
#ifdef RAMFX_AVDEC8K_TEST
    for (int target = 1; target >= 0; target--) {
        for (inject_failure=1; inject_failure<=5; inject_failure++) {
            assert(dec_change(&c,target)==-1);
            assert(!strncmp(pb_reason,"PB-E09",6));
            assert(pb_state(&c)==!target);
        }
        inject_failure=0;
        assert(dec_change(&c,target)==target);
        assert(dec_change(&c,target)==target);
        for (unsigned i=0; i<=PB_NPAGES; i++) {
            u32 off=i==PB_NPAGES ? PB_DATA_PAGE : pb_pages[i];
            u8 buf[AD_PAGE];
            assert(pread(av,buf,AD_PAGE,off)==AD_PAGE);
            if (target && i==1)
                for (unsigned j=0;j<4;j++)
                    memcpy(buf+(pb_sites_dec[j].off-off),pb_sites_dec[j].changed,4);
            if (target && i==PB_NPAGES) memcpy(buf+0x570,pb_data[0].changed,4);
            assert(pb_eq(buf,i==PB_NPAGES?c.data:c.code[i],AD_PAGE));
        }
    }
#ifdef RAMFX_PB_EXACT
    assert(geometry_change(&c,1,2)<0);
    assert(dec_change(&c,1)==1);
    for (int target=2; target>=1; target--) {
        for (inject_failure=1;inject_failure<=(int)COUNT(exact_words);inject_failure++) {
            assert(geometry_change(&c,3-target,target)==-1);
            assert(!strncmp(pb_reason,"PB-E09",6));
            assert(pb_state(&c)==3-target);
        }
        inject_failure=0;
        assert(geometry_change(&c,3-target,target)==target);
        if (target==2) assert(dec_change(&c,0)<0 && pb_state(&c)==2);
    }
    assert(dec_change(&c,0)==0);
    for (unsigned i=0;i<=PB_NPAGES;i++) {
        u32 off=i==PB_NPAGES ? PB_DATA_PAGE : pb_pages[i];
        u8 buf[AD_PAGE];
        assert(pread(av,buf,AD_PAGE,off)==AD_PAGE);
        assert(pb_eq(buf,i==PB_NPAGES?c.data:c.code[i],AD_PAGE));
    }
    assert(pb_normalize_stock(&c)==0 && pb_state(&c)==0);
    assert(dec_change(&c,1)==1);
    assert(geometry_change(&c,1,2)==2);
    *geometry_ptr(&c,0)=geometry_value(0,1);
    assert(pb_state(&c)==-1);
    assert(pb_normalize_stock(&c)==0);
    assert(pb_state(&c)==0);
    volatile u32 *unknown=geometry_ptr(&c,0);
    u32 saved=*unknown;
    *unknown=0xdeadbeef;
    assert(pb_normalize_stock(&c)==-1);
    assert(*unknown==0xdeadbeef);
    *unknown=saved;
    assert(pb_state(&c)==0);
    assert(dec_change(&c,1)==1);
    volatile u32 *dec0=(volatile u32 *)(c.code[DEC_PAGE]+(pb_sites_dec[0].off-pb_pages[DEC_PAGE]));
    *dec0=pb_word(pb_sites_dec[0].stock);
    assert(pb_state(&c)==-1);
    assert(pb_normalize_stock(&c)==0);
    assert(pb_state(&c)==0);
    for (unsigned i=0;i<=PB_NPAGES;i++) {
        u32 off=i==PB_NPAGES ? PB_DATA_PAGE : pb_pages[i];
        u8 buf[AD_PAGE];
        assert(pread(av,buf,AD_PAGE,off)==AD_PAGE);
        assert(pb_eq(buf,i==PB_NPAGES?c.data:c.code[i],AD_PAGE));
    }
    printf("PASS geometry %zu failures, verified restoration\n",2*COUNT(exact_words));
#endif
    c.code[1][0x17c] ^= 0x20;
    assert(dec_change(&c,1)==-1 && !strncmp(pb_reason,"PB-E07",6));
    c.code[1][0x17c] ^= 0x20;
    assert(pb_state(&c)==0);
    puts("PASS AVDEC8K 10 rollback cases, repeated On/Off, exact pages, mixed rejection");
#else
    for (int target = 1; target >= 0; target--) {
        for (int repeat = 0; repeat < 2; repeat++) {
            c.apply = target;
            assert(pb_run(&c) == 0 && pb_state(&c) == target);
        }
    }
    c.apply = 1;
    for (unsigned p = 0; p < PB_NPAGES; p++) assert(pb_code_pass1(&c,p));
    assert(pb_data_pass1(&c) && pb_write_code(&c) && pb_write_data(&c));
    assert(pb_undo(&c) && pb_state(&c) == 0);
    for (unsigned p = 0; p < PB_NPAGES; p++) {
        for (unsigned i = 0; i < pb_site_counts[p]; i++) {
            const struct pb_site *s = pb_site_tables[p]+i;
            volatile u32 *ptr = (volatile u32 *)(c.code[p]+(s->off-pb_pages[p]));
            *ptr = pb_word(s->changed);
            assert(pb_state(&c) == -1 && !strncmp(pb_reason,"PB-E07",6));
            *ptr = 0;
            assert(pb_state(&c) == -1 && !strncmp(pb_reason,"PB-E05",6));
            *ptr = pb_word(s->stock);
        }
    }
    c.code[1][0] ^= 1;
    assert(pb_state(&c) == -1 && !strcmp(pb_reason,"PB-E04 @217000"));
    c.code[1][0] ^= 1;
    c.data[0x57f] ^= 1;
    assert(pb_state(&c) == -1 && !strcmp(pb_reason,"PB-E06 @BF657F"));
    c.fd = -1;
    assert(pb_state(&c) == -1 && !strncmp(pb_reason,"PB-E02",6));
    fclose(tmp);
    close(av);
    puts("PASS stock, repeated transitions, undo, 19 mixed/unknown, guards, read failure");
#endif
}

