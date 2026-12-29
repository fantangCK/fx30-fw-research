// SPDX-License-Identifier: GPL-3.0-only
/* No camera API. Simulated, serialized display callbacks only. */
#include <assert.h>
#include <stdio.h>
#include "../lcdcal/panel_session.h"

static Calibration panel;
static int writes, corrupt, stuck;
static int get(Calibration *v) { *v=panel; return 1; }
static int put(const Calibration *v) {
    ++writes;
    if(stuck) return 0;
    panel=*v;
    if(corrupt) { panel.curve[2][47]--; corrupt=0; }
    return 1;
}
static int same(const Calibration *v) { return !memcmp(&panel,v,sizeof panel); }
static const LcdFrame live={1,0,0x440D420,0x4589D28,1,1};
static const LcdFrame still[]={
    {2,0x20,0x440D300,0x45EF9B8,1,1},
    {3,0x23,0x440EBC0,0x45F1578,1,1},
    {4,0x25,0x440EB78,0x45F27F8,1,1}
};
static const int red[PARAMS]={[RED]=6}, neutral[PARAMS]={0};

static void cycle(const Calibration *stock) {
    LcdPanel s={0}; panel=*stock;
    Calibration adjusted=*stock;
    adjusted.matrix[0]=573; /* Q9 512 x 1.12, other channels and all curves untouched */
    for(int i=0;i<4;i++) {
        const LcdFrame *f=i?still+i-1:&live;
        assert(lcd_open(&s,f,i?LCD_PHOTO:LCD_LIVE,stock,get,put));
        int n=writes;
        uint32_t seq=lcd_stage(&s,red,100);
        assert(seq && !lcd_stage(&s,neutral,101) && writes==n);
        assert(lcd_present(&s,f,1) && same(&adjusted) && writes==n+1);
        assert(s.display.receipt.generation==seq && s.display.receipt.status==LCD_MATCH);
        assert(lcd_present(&s,f,2) && writes==n+1);
        assert(lcd_stage(&s,red,100)==seq+1 && lcd_present(&s,f,3) && writes==n+1);
        assert(lcd_stage(&s,neutral,100) && lcd_present(&s,f,4) && same(stock));
        assert(lcd_stage(&s,red,100) && lcd_present(&s,f,5) && same(&adjusted));
        assert(!lcd_present(&s,f,100) && same(stock) && !s.editor.active);
        assert(!lcd_present(&s,f,101) && writes==n+4);
    }
    puts("OK: live + three still views, Red +6: 512 -> 573 -> 512; comparison and expiry");
}
int main(int argc,char **argv) {
    (void)argv;
    Calibration stock={.matrix={512,0,0,0,512,0,0,0,512}};
    for(int c=0;c<3;c++) for(int i=0;i<49;i++) stock.curve[c][i]=1280*i/48;
    if(argc==2) { /* Optional private fixture, piped in; never saved as a default. */
        assert(fread(&stock,1,sizeof stock,stdin)==sizeof stock && getchar()==EOF);
    }
    cycle(&stock);
    LcdPanel s={0}; int n=writes;
    LcdFrame wrong=still[0]; wrong.controller=still[1].controller;
    assert(!lcd_open(&s,&wrong,LCD_PHOTO,&stock,get,put));
    wrong=still[0]; wrong.sid=0x21;
    assert(!lcd_open(&s,&wrong,LCD_PHOTO,&stock,get,put));
    wrong=live; wrong.foreground=0;
    assert(!lcd_open(&s,&wrong,LCD_LIVE,&stock,get,put));
    wrong=live; wrong.private_lcd=0;
    assert(!lcd_open(&s,&wrong,LCD_LIVE,&stock,get,put));
    assert(!lcd_open(&s,&live,LCD_PHOTO,&stock,get,put));
    assert(!lcd_open(&s,still,LCD_LIVE,&stock,get,put));
    panel.curve[0][1]++;
    assert(!lcd_open(&s,&live,LCD_LIVE,&stock,get,put) && writes==n);
    panel=stock;
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    assert(lcd_stage(&s,red,10) && !lcd_present(&s,still,1) && writes==n);
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    uint32_t seq=lcd_stage(&s,red,10);
    s.display.slot[seq&1].generation--;
    assert(!lcd_present(&s,&live,1) && writes==n);
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    seq=lcd_stage(&s,red,10);
    s.display.slot[seq&1].value.mix[0]--;
    assert(!lcd_present(&s,&live,1) && writes==n);
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    assert(lcd_stage(&s,red,10)); corrupt=1;
    assert(!lcd_present(&s,&live,1) && same(&stock) && !s.editor.blocked);
    assert(s.display.receipt.status==LCD_MISMATCH);
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    assert(lcd_stage(&s,red,10) && lcd_present(&s,&live,1));
    wrong=live; wrong.foreground=0;
    assert(!lcd_present(&s,&wrong,2) && same(&stock));
    assert(lcd_open(&s,still,LCD_PHOTO,&stock,get,put));
    assert(lcd_stage(&s,red,10) && lcd_present(&s,still,1));
    assert(lcd_close(&s,still) && same(&stock));
    assert(lcd_open(&s,&live,LCD_LIVE,&stock,get,put));
    assert(lcd_stage(&s,red,10) && lcd_present(&s,&live,1));
    LcdPanel lost=s; n=writes;
    wrong=live; wrong.private_lcd=0;
    assert(!lcd_present(&lost,&wrong,2) && lost.editor.blocked && writes==n);
    lost=s; wrong=live; wrong.epoch++;
    assert(!lcd_present(&lost,&wrong,2) && lost.editor.blocked && writes==n);
    lost=s; panel.curve[1][23]++;
    assert(!lcd_present(&lost,&live,2) && lost.editor.blocked && writes==n);
    panel.curve[1][23]--;
    lost=s; lost.display.receipt.generation++;
    assert(!lcd_present(&lost,&live,2) && same(&stock) && writes==n+1);
    panel=s.editor.last;
    stuck=1;
    assert(!lcd_close(&s,&live) && s.editor.blocked);
    n=writes;
    assert(!lcd_open(&s,&live,LCD_LIVE,&stock,get,put) && !lcd_stage(&s,red,20) && writes==n);
    puts("OK: foreground pair, route, epoch, torn publication, full readback, restore latch");
}
