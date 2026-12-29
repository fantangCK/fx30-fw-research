#include <assert.h>
#include <stdio.h>
#include "../lcdcal/editor.h"
static Calibration panel;
static int writes,fail,corrupt,stuck;
static int read_panel(Calibration *c) { *c=panel; return 1; }
static int write_panel(const Calibration *c) {
    ++writes;
    if(stuck) return 0;
    panel=*c;
    if(corrupt) { corrupt=0; panel.matrix[0]++; }
    if(fail) { fail=0; return 0; }
    return 1;
}
int main(void) {
    Editor e={0};
    assert(!lcd_begin(&e,read_panel,write_panel));
    for(int j=0;j<3;j++) {
        panel.matrix[4*j]=500+j;
        for(int i=0;i<=48;i++) panel.curve[j][i]=i*1280/48;
    }
    panel.matrix[1]=(uint16_t)-12;
    Calibration stock=panel;
    /* Invalid input, damaged transfer tables and coefficient overflow must
     * never publish a partially converted calibration. */
    int neutral[PARAMS]={0}; LcdTransform transfer;
    Calibration dest=stock, invalid=stock;
    assert(make_transform(neutral,&transfer));
    invalid.curve[2][48]=1281;
    assert(!lcd_convert(&invalid,neutral,&dest) && !memcmp(&dest,&stock,sizeof dest));
    invalid=stock; invalid.curve[2][0]=1;
    assert(!lcd_convert(&invalid,neutral,&dest) && !memcmp(&dest,&stock,sizeof dest));
    invalid=stock; invalid.matrix[8]=1023;
    int blue[PARAMS]={[BLUE]=7};
    assert(!lcd_convert(&invalid,blue,&dest) && !memcmp(&dest,&stock,sizeof dest));
    transfer.tone[1279]=1281;
    assert(!lcd_transform_base(&stock,&transfer,&dest) && !memcmp(&dest,&stock,sizeof dest));
    assert(!lcd_convert(&stock,neutral,&stock));
    for(int n=0;n<PARAMS;n++) for(int v=-7;v<=7;v+=14) {
        assert(lcd_begin(&e,read_panel,write_panel));
        e.params[n]=v;
        assert(lcd_preview(&e,0) && valid_base(&panel) && memcmp(&panel,&stock,sizeof panel));
        Calibration active=panel;
        assert(lcd_preview(&e,1) && !memcmp(&panel,&stock,sizeof panel));
        assert(lcd_preview(&e,0) && !memcmp(&panel,&active,sizeof panel));
        assert(lcd_end(&e,0) && !memcmp(&panel,&stock,sizeof panel));
    }
    assert(lcd_begin(&e,read_panel,write_panel));
    int n=writes; assert(lcd_preview(&e,0) && writes==n);
    e.params[TINT]=8; assert(!lcd_preview(&e,0) && writes==n);
    e.params[TINT]=1; corrupt=1; assert(!lcd_preview(&e,0) && !memcmp(&panel,&stock,sizeof panel));
    fail=1; assert(!lcd_preview(&e,0) && !memcmp(&panel,&stock,sizeof panel));
    assert(lcd_preview(&e,0) && lcd_end(&e,1) && !lcd_end(&e,1));
    /* Live -> playback: never accumulate a second transform on confirmed output. */
    Calibration confirmed=panel;
    n=writes;
    assert(lcd_begin(&e,read_panel,write_panel));
    assert(e.params[TINT]==1 && lcd_preview(&e,0) && writes==n);
    assert(lcd_preview(&e,1) && !memcmp(&panel,&stock,sizeof panel));
    assert(lcd_end(&e,0) && !memcmp(&panel,&confirmed,sizeof panel));
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[BLUE]=3;
    assert(lcd_preview(&e,0) && lcd_end(&e,0) && !memcmp(&panel,&confirmed,sizeof panel));
    assert(lcd_restore_stock(&e) && !memcmp(&panel,&stock,sizeof panel));
    /* A different brightness baseline can only be acquired after verified restore. */
    panel.matrix[0]++; Calibration bright=panel;
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[RED]=-2;
    assert(lcd_preview(&e,0) && lcd_restore_stock(&e) && !memcmp(&panel,&bright,sizeof panel));
    /* H2 -> H3 -> H4 / wake: restore first, rebase only the saved delta.
     * A pending edit must not silently become a confirmed adjustment. */
    panel=stock; bright.curve[1][10]+=4;
    int saved[PARAMS]={[GAMMA]=2};
    Calibration expected;
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[GAMMA]=2;
    assert(lcd_end(&e,1)); confirmed=panel;
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[TEMP]=4;
    assert(lcd_preview(&e,0) && lcd_pause(&e,41) && !memcmp(&panel,&stock,sizeof panel));
    n=writes;
    assert(!lcd_begin(&e,read_panel,write_panel) && !lcd_pause(&e,42));
    assert(!lcd_resume(&e,40,&stock) && !lcd_resume(&e,41,NULL));
    assert(!lcd_resume(&e,41,&bright) && writes==n); /* actual panel not ready */
    panel=bright;
    assert(lcd_resume(&e,41,&bright) && lcd_convert(&bright,saved,&expected));
    assert(!memcmp(&panel,&expected,sizeof panel) && writes==n+1 && !e.active && e.applied);
    assert(!lcd_resume(&e,41,&bright) && writes==n+1);
    assert(lcd_pause(&e,42) && !memcmp(&panel,&bright,sizeof panel));
    panel=stock;
    assert(lcd_resume(&e,42,&stock) && !memcmp(&panel,&confirmed,sizeof panel));
    assert(lcd_pause(&e,43)); fail=1;
    assert(!lcd_resume(&e,43,&stock) && !memcmp(&panel,&stock,sizeof panel));
    n=writes; assert(!lcd_resume(&e,43,&stock) && writes==n);
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[RED]=2;
    assert(lcd_preview(&e,0) && lcd_pause(&e,44) && !lcd_resume(&e,44,&stock));
    assert(!memcmp(&panel,&stock,sizeof panel));
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[TEMP]=1;
    assert(lcd_end(&e,1) && lcd_pause(&e,45) && lcd_restore_stock(&e));
    assert(!lcd_resume(&e,45,&stock)); /* explicit shutdown discards the ticket */
    puts("OK: confirmed-only pause, new verified baseline, one-shot resume and shutdown");
    Editor foreign={0};
    assert(lcd_begin(&foreign,read_panel,write_panel)); foreign.params[TINT]=1;
    assert(lcd_end(&foreign,1)); panel=stock; n=writes;
    assert(!lcd_restore_stock(&foreign) && foreign.blocked && writes==n);
    assert(!lcd_begin(&foreign,read_panel,write_panel) && writes==n);
    puts("OK: baseline reuse, A/B, cancel-to-confirmed, brightness turnover and foreign refusal");
    assert(lcd_begin(&e,read_panel,write_panel)); e.params[SAT]=2; assert(lcd_preview(&e,0));
    stuck=1; assert(!lcd_end(&e,0) && e.blocked);
    n=writes; assert(!lcd_preview(&e,0) && !lcd_begin(&e,read_panel,write_panel) && writes==n);
    puts("OK: LCDCal +/-7, stock, comparison, mismatch, recovery latch");
}
