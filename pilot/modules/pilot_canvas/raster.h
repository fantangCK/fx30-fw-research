#pragma once
#include <stdint.h>
#include <stdlib.h>
/* Tightly packed straight RGBA4444. All coordinates local to the target. */
typedef struct { uint16_t *data; int w,h; } Surface;
static inline uint16_t rgba4(uint32_t p) {
    return (p>>8&0xf000)|(p>>4&0xf00)|(p&0xf0)|(p>>28);
}
static inline int limit(int v,int lo,int hi) { return v<lo ? lo : v>hi ? hi : v; }
static inline void fill_box(Surface s,int x,int y,int w,int h,uint16_t color)
{
    if(w<=0 || h<=0 || x>=s.w || y>=s.h || x<=-w || y<=-h) return;
    int r=(int64_t)x+w>s.w?s.w:x+w, b=(int64_t)y+h>s.h?s.h:y+h;
    for(int j=y<0?0:y;j<b;j++) for(int i=x<0?0:x;i<r;i++) s.data[j*s.w+i]=color;
}
static inline void stroke_blend(Surface s,int x,int y,int u,int v,uint16_t color,int width,int dashed,
    uint16_t (*blend)(uint16_t,uint16_t,int),int mode)
{
    if(width<1 || width>8 || x<0 || x>=s.w || u<0 || u>=s.w || y<0 || y>=s.h || v<0 || v>=s.h) return;
    int dx=abs(u-x),sx=x<u?1:-1,dy=-abs(v-y),sy=y<v?1:-1,err=dx+dy;
    for(int n=0;;n++) {
        if(!dashed || n%12<7) {
            if(!blend) fill_box(s,x-width/2,y-width/2,width,width,color);
            else for(int j=0;j<width;j++) for(int i=0;i<width;i++) {
                int xx=x-width/2+i,yy=y-width/2+j;
                if(xx>=0 && xx<s.w && yy>=0 && yy<s.h) {
                    uint16_t *p=s.data+yy*s.w+xx;
                    *p=blend(*p,color,mode);
                }
            }
        }
        if(x==u && y==v) break;
        int e=2*err;
        if(e>=dy) { err+=dy; x+=sx; }
        if(e<=dx) { err+=dx; y+=sy; }
    }
}
static inline void stroke(Surface s,int x,int y,int u,int v,uint16_t color,int width,int dashed) {
    stroke_blend(s,x,y,u,v,color,width,dashed,NULL,0);
}
