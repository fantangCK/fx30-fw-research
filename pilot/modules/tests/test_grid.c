#include <assert.h>
#include <stdio.h>
#include "../grid/geometry.h"
int main(void) {
    Rect view={0,60,640,360},r;
    assert(fit_rect(view,1,1,&r) && r.x==140 && r.y==60 && r.w==360 && r.h==360);
    assert(fit_rect(view,9,16,&r) && r.x==219 && r.w==202);
    assert(fit_rect((Rect){12,8,600,400},3,2,&r) && r.x==12 && r.y==8 && r.w==600 && r.h==400);
    assert(!fit_rect(view,1,0,&r) && !fit_rect(view,1,UINT32_MAX,&r));
    Grid g=grid_default(); g.primary=7; g.rotate=1; g.dx=100;
    assert(grid_box(view,&g,g.primary,&r) && r.w==202 && r.x==438);
    static uint16_t pixels[640*360+2];
    Surface s={pixels+1,640,360}; pixels[0]=pixels[640*360+1]=0xabcd;
    g=grid_default();
    for(int i=1;i<=12;i++) {
        memset(s.data,0,640*360*2); g.guide=i;
        assert(grid_paint(s,&g));
        int count=0;
        for(int j=0;j<640*360;j++) count+=!!s.data[j];
        assert(count>10 && count<640*360 && pixels[0]==0xabcd && pixels[640*360+1]==0xabcd);
    }
    g.guide=0; g.primary=3; g.secondary=8; g.safe=2; g.center=1; g.mask=2;
    memset(s.data,0,640*360*2);
    assert(grid_paint(s,&g) && s.data[0]==8 && s.data[180*640+320]);
    g.a=0; assert(!grid_paint(s,&g));
    puts("OK: Grid, ratios, offset, rotation, spiral, dual frame and matte");
}
