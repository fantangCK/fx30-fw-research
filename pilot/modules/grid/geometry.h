#pragma once
#include "../common/rect.h"
#include "../pilot_canvas/raster.h"
#include <string.h>
/* Config is serialized as bytes; no native pointers, padding or host floats. */
typedef struct {
    uint8_t guide,primary,secondary,safe,center,mask,alpha,color,width,dash,cols,rows,rotate;
    int8_t dx,dy;
    uint8_t a,b;
} Grid;
static inline Grid grid_default(void) {
    return (Grid){.guide=2,.alpha=3,.width=1,.cols=3,.rows=3,.a=3,.b=2};
}
static inline int grid_valid(const Grid *g) {
    return g && g->guide<=12 && g->primary<=12 && g->secondary<=12 && g->safe<=2 &&
        g->center<=1 && g->mask<=4 && g->alpha<=3 && g->color<=4 && g->width && g->width<=4 &&
        g->dash<=1 && g->cols && g->cols<=12 && g->rows && g->rows<=12 && g->rotate<=1 &&
        abs(g->dx)<=100 && abs(g->dy)<=100 && g->a && g->b;
}
static inline int grid_box(Rect v,const Grid *g,unsigned id,Rect *out) {
    static const uint16_t ratios[][2]={{0,0},{3,2},{4,3},{1,1},{5,4},{4,5},{185,100},
        {16,9},{9,16},{2,1},{235,100},{239,100}};
    if(!id || id>12 || !grid_valid(g)) return 0;
    unsigned a=id==12 ? g->a : ratios[id][0], b=id==12 ? g->b : ratios[id][1];
    if(!fit_rect(v,g->rotate?b:a,g->rotate?a:b,out)) return 0;
    out->x=v.x+(uint64_t)(v.w-out->w)*(100+g->dx)/200;
    out->y=v.y+(uint64_t)(v.h-out->h)*(100+g->dy)/200;
    return 1;
}
static inline void outline(Surface s,Rect r,uint16_t c,int w,int d) {
    int x=r.x,y=r.y,u=x+r.w-1,v=y+r.h-1;
    stroke(s,x,y,x,v,c,w,d); stroke(s,x,v,u,v,c,w,d);
    stroke(s,u,v,u,y,c,w,d); stroke(s,u,y,x,y,c,w,d);
}
static inline int grid_paint(Surface s,const Grid *g) {
    if(!s.data || s.w<2 || s.h<2 || s.w>640 || s.h>480 || !grid_valid(g)) return 0;
    static const uint16_t colors[]={0xfff0,0xff00,0x0ff0,0xf440,0x0000};
    uint16_t c=colors[g->color]|((15*(g->alpha+1)+2)/4);
    Rect v={0,0,s.w,s.h},a=v,b=v;
    int w=g->width,d=g->dash,k=g->guide;
    if((g->primary && !grid_box(v,g,g->primary,&a)) || (g->secondary && !grid_box(v,g,g->secondary,&b))) return 0;
    if(g->mask && g->primary) {
        uint16_t m=(15*g->mask+2)/4;
        fill_box(s,0,0,s.w,a.y,m); fill_box(s,0,a.y+a.h,s.w,s.h-a.y-a.h,m);
        fill_box(s,0,a.y,a.x,a.h,m); fill_box(s,a.x+a.w,a.y,s.w-a.x-a.w,a.h,m);
    }
    if(g->primary) outline(s,a,c,w,d);
    if(g->secondary) outline(s,b,c,w,1);
    if(g->safe) {
        unsigned pct=g->safe==1?90:80,sw=a.w*pct/100,sh=a.h*pct/100;
        if(sw && sh) outline(s,(Rect){a.x+(a.w-sw)/2,a.y+(a.h-sh)/2,sw,sh},c,1,1);
    }
    int x=a.x,y=a.y,u=x+a.w-1,vv=y+a.h-1,m=x+a.w/2,n=y+a.h/2;
    if(k==1 || k==2 || k==3 || k==7) {
        int cols=k==7?g->cols:3, rows=k==7?g->rows:3;
        for(int i=1;i<cols;i++) {
            int z=x+(k==2?(i==1?382:618)*a.w/1000:i*a.w/cols);
            stroke(s,z,y,z,vv,c,w,d);
        }
        for(int i=1;i<rows;i++) {
            int z=y+(k==2?(i==1?382:618)*a.h/1000:i*a.h/rows);
            stroke(s,x,z,u,z,c,w,d);
        }
    }
    if(k==3) { stroke(s,x,y,u,vv,c,w,d); stroke(s,u,y,x,vv,c,w,d); }
    if(k==4 || k==12) stroke(s,x,n,u,n,c,w,d);
    if(k==5 || k==12) stroke(s,m,y,m,vv,c,w,d);
    if(k==6 || g->center) {
        int rw=limit(a.w/2,0,12),rh=limit(a.h/2,0,12);
        stroke(s,m-rw,n,limit(m+rw,x,u),n,c,w,0); stroke(s,m,n-rh,m,limit(n+rh,y,vv),c,w,0);
    }
    if(k>=8 && k<=11) {
        /* Log spiral. Every quarter turn shrinks the radius by 1/phi.
         * Normalize its bounding box before the four mirror transforms. */
        double px[257],py[257],lo=0,hi=1,top=0,bottom=0;
        px[0]=1; py[0]=0;
        for(int i=1;i<=256;i++) {
            px[i]=0.9780506070*px[i-1]-0.0641048236*py[i-1];
            py[i]=0.0641048236*px[i-1]+0.9780506070*py[i-1];
            if(px[i]<lo) lo=px[i];
            if(py[i]<top) top=py[i];
            if(py[i]>bottom) bottom=py[i];
        }
        int prev_x=0,prev_y=0;
        for(int i=0;i<=256;i++) {
            int cx=(int)((px[i]-lo)*(u-x)/(hi-lo)+.5),cy=(int)((py[i]-top)*(vv-y)/(bottom-top)+.5);
            cx=k&1?u-cx:x+cx; cy=k&2?vv-cy:y+cy;
            if(i && (!d || i%6<4)) stroke(s,prev_x,prev_y,cx,cy,c,w,0);
            prev_x=cx; prev_y=cy;
        }
    }
    return 1;
}
