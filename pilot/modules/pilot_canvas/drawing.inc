/* FX30 compatibility surface. An opaque token, never a client-supplied
 * widget or pointer, identifies a generation in the shared slot pool. */
#include "raster.h"
#include "font.h"
typedef struct { uint64_t id; Surface image; unsigned depth; } Drawing;
static Drawing drawings[2];
static pthread_mutex_t drawing_lock=PTHREAD_MUTEX_INITIALIZER;
static Drawing *drawing(PilotCanvas *c) {
    for(int i=0;i<2;i++) if(c && drawings[i].id==(uintptr_t)c) return drawings+i;
    return NULL;
}
static uint16_t blend4(uint16_t a,uint16_t b,int mode) {
    if(mode==PILOT_CANVAS_BLEND_NONE) return b;
    unsigned k=b&15,alpha=k*15+(a&15)*(15-k);
    if(!alpha) return 0;
    unsigned v=mode==PILOT_CANVAS_BLEND_ADD?(unsigned)limit((a&15)+k,0,15):(alpha+7)/15;
    for(int i=4;i<=12;i+=4) {
        int x=(a>>i)&15,y=(b>>i)&15;
        v|=(mode==PILOT_CANVAS_BLEND_ADD?(unsigned)limit(x+y,0,15):
            (x*(a&15)*(15-k)+y*k*15+alpha/2)/alpha)<<i;
    }
    return v;
}
CANVAS_PUBLIC PilotStatus pilot_canvas_probe_v1(void) {
    pthread_mutex_lock(&fx_opd_lock);
    int ok=presenter_ready();
    pthread_mutex_unlock(&fx_opd_lock);
    return ok?PILOT_STATUS_OK:PILOT_STATUS_DISABLED;
}
CANVAS_PUBLIC PilotCanvas *pilot_canvas_create_v1(uint16_t w,uint16_t h,PilotCanvasBackend type) {
    if(!w || w>640 || !h || h>480 || (unsigned)type>1) return NULL;
    uint64_t id=0;
    pthread_mutex_lock(&drawing_lock);
    for(int i=0;i<2;i++) if(!drawings[i].id) {
        uint16_t *p=calloc((size_t)w*h,2);
        if(p && !shared_create(&id)) drawings[i]=(Drawing){id,{p,w,h},0};
        else free(p);
        break;
    }
    pthread_mutex_unlock(&drawing_lock);
    return (PilotCanvas *)(uintptr_t)id;
}
CANVAS_PUBLIC void pilot_canvas_destroy_v1(PilotCanvas *c) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d) { shared_destroy(d->id); free(d->image.data); *d=(Drawing){0}; }
    pthread_mutex_unlock(&drawing_lock);
}
static PilotStatus flush_drawing(Drawing *d) {
    if(!d) return PILOT_STATUS_NOT_FOUND;
    if(d->depth) return PILOT_STATUS_OK;
    Surface s=d->image;
    return shared_blit(d->id,&(PilotCanvasLayerFrame){0,0,s.w,s.h,255},s.data,s.w);
}
CANVAS_PUBLIC PilotStatus pilot_canvas_commit_v1(PilotCanvas *c) {
    pthread_mutex_lock(&drawing_lock);
    PilotStatus ret=flush_drawing(drawing(c));
    pthread_mutex_unlock(&drawing_lock);
    return ret;
}
CANVAS_PUBLIC void pilot_canvas_begin_batch_v1(PilotCanvas *c) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d && d->depth<UINT32_MAX) d->depth++;
    pthread_mutex_unlock(&drawing_lock);
}
CANVAS_PUBLIC void pilot_canvas_end_batch_v1(PilotCanvas *c) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d && d->depth && !--d->depth) flush_drawing(d);
    pthread_mutex_unlock(&drawing_lock);
}
CANVAS_PUBLIC void pilot_canvas_fill_rect_v1(PilotCanvas *c,int x,int y,int w,int h,uint32_t color,PilotCanvasBlend mode) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d && w>0 && h>0) {
        Surface s=d->image;
        uint16_t p=rgba4(color);
        if(!mode) fill_box(s,x,y,w,h,p);
        else for(int j=y<0?0:y;j<s.h && j<(int64_t)y+h;j++)
            for(int i=x<0?0:x;i<s.w && i<(int64_t)x+w;i++) {
                uint16_t *dst=s.data+j*s.w+i;
                *dst=blend4(*dst,p,mode);
            }
    }
    pthread_mutex_unlock(&drawing_lock);
}
CANVAS_PUBLIC void pilot_canvas_clear_v1(PilotCanvas *c,uint32_t color) {
    pilot_canvas_fill_rect_v1(c,0,0,640,480,color,0);
}
CANVAS_PUBLIC void pilot_canvas_line_v1(PilotCanvas *c,int x,int y,int u,int v,uint32_t color,int width,PilotCanvasBlend mode) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d) stroke_blend(d->image,x,y,u,v,rgba4(color),width,0,mode?blend4:NULL,mode);
    pthread_mutex_unlock(&drawing_lock);
}
CANVAS_PUBLIC void pilot_canvas_blit_v1(PilotCanvas *c,int x,int y,const void *src,uint16_t w,uint16_t h,size_t stride,PilotCanvasBlend mode) {
    if(!src || !w || !h || stride<w*4u || stride>SIZE_MAX/h || x<=-(int)w || y<=-(int)h) return;
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d) for(int j=y<0?-y:0;j<h && y<d->image.h-j;j++) {
        for(int i=x<0?-x:0;i<w && x<d->image.w-i;i++) {
            uint32_t p;
            memcpy(&p,(const uint8_t *)src+j*stride+i*4,4);
            uint16_t *dst=d->image.data+(y+j)*d->image.w+x+i;
            *dst=blend4(*dst,rgba4(p),mode);
        }
    }
    pthread_mutex_unlock(&drawing_lock);
}
static void lines(Surface s,int pad,int cols,int rows,uint16_t color) {
    if(pad<0 || pad>s.w/2 || pad>s.h/2 || cols>640 || rows>480) return;
    int w=s.w-2*pad,h=s.h-2*pad;
    for(int i=0;i<cols;i++) fill_box(s,pad+i*(w-1)/(cols>1?cols-1:1),pad,1,h,color);
    for(int i=0;i<rows;i++) fill_box(s,pad,pad+i*(h-1)/(rows>1?rows-1:1),w,1,color);
}
CANVAS_PUBLIC void pilot_canvas_draw_grid_v1(PilotCanvas *c,int pad,int cols,int rows,uint32_t color) {
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d && color) lines(d->image,pad,cols,rows,rgba4(color));
    pthread_mutex_unlock(&drawing_lock);
}
CANVAS_PUBLIC PilotStatus pilot_chart_draw_v1(PilotCanvas *c,const PilotChartDesc *chart) {
    if(!chart || !chart->ys || chart->count<2 || chart->count>640 || chart->y_max<=chart->y_min ||
        (chart->xs && chart->x_max<=chart->x_min) || chart->line_thickness>8) return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d) {
        Surface s=d->image;
        if(chart->grid_color) lines(s,0,chart->grid_x_lines,chart->grid_y_lines,rgba4(chart->grid_color));
        int u=0,v=0;
        for(int i=0;i<chart->count;i++) {
            int x=chart->xs?(limit(chart->xs[i],chart->x_min,chart->x_max)-chart->x_min)*(s.w-1)/(chart->x_max-chart->x_min):i*(s.w-1)/(chart->count-1);
            int y=(chart->y_max-limit(chart->ys[i],chart->y_min,chart->y_max))*(s.h-1)/(chart->y_max-chart->y_min);
            if(i) stroke(s,u,v,x,y,rgba4(chart->line_color),limit(chart->line_thickness,1,8),0);
            u=x; v=y;
        }
    }
    pthread_mutex_unlock(&drawing_lock);
    return d?PILOT_STATUS_OK:PILOT_STATUS_NOT_FOUND;
}
CANVAS_PUBLIC void pilot_canvas_draw_osd_text_v1(PilotCanvas *c,int x,int y,int scale,uint32_t fg,uint32_t bg,const char *text) {
    if(!text || x<0 || y<0 || x>=640 || y>=480 || scale<1 || scale>16) return;
    pthread_mutex_lock(&drawing_lock);
    Drawing *d=drawing(c);
    if(d) {
        Surface s=d->image;
        int length=0;
        while(length<32 && text[length]) ++length;
        if(bg) fill_box(s,x,y,length*6*scale,7*scale,rgba4(bg));
        for(int i=0;i<length;i++) {
            const uint8_t *bits=glyph(text[i]);
            for(int j=0;j<7;j++) for(int k=0;k<5;k++) if(bits[j]&(16>>k))
                fill_box(s,x+(6*i+k)*scale,y+j*scale,scale,scale,rgba4(fg));
        }
    }
    pthread_mutex_unlock(&drawing_lock);
}
/* Legacy overlay producer still goes through the two-slot owner. */
static uint64_t overlay;
static pthread_mutex_t overlay_lock=PTHREAD_MUTEX_INITIALIZER;
CANVAS_PUBLIC PilotStatus pilot_canvas_overlay_clear_v1(void) {
    pthread_mutex_lock(&overlay_lock);
    PilotStatus rc=overlay?shared_destroy(overlay):PILOT_STATUS_OK;
    overlay=0;
    pthread_mutex_unlock(&overlay_lock);
    return rc;
}
CANVAS_PUBLIC PilotStatus pilot_canvas_overlay_set_rgba4444_v1(const uint16_t *p,uint16_t sw,uint16_t sh,
        int x,int y,int w,int h,uint8_t alpha) {
    if(!p || (uintptr_t)p%2 || !sw || !sh || w<1 || h<1 || w>640 || h>480 || x<0 || y<0 || x>640-w || y>480-h)
        return PILOT_STATUS_INVALID_ARGUMENT;
    uint16_t *scaled=malloc((size_t)w*h*2);
    if(!scaled) return PILOT_STATUS_SYSTEM;
    for(int j=0;j<h;j++) for(int i=0;i<w;i++) scaled[j*w+i]=p[(size_t)(j*sh/h)*sw+i*sw/w];
    pthread_mutex_lock(&overlay_lock);
    int first=!overlay;
    PilotStatus rc=first?shared_create(&overlay):PILOT_STATUS_OK;
    if(!rc) rc=shared_blit(overlay,&(PilotCanvasLayerFrame){x,y,w,h,alpha},scaled,w);
    if(rc && (first || rc==PILOT_STATUS_NOT_FOUND)) {
        if(overlay) shared_destroy(overlay);
        overlay=0;
    }
    pthread_mutex_unlock(&overlay_lock);
    free(scaled);
    return rc;
}
