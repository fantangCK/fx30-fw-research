/* SPDX-License-Identifier: GPL-3.0-only
 * FX30 implementation of Himpq/Pilot cb931dc extension contracts.
 * See ../nonvideo/NOTICE.md. No camera input hooks. Live pages use one UI
 * thread; playback callbacks are additionally serialized by the registry. */
#include "pilot_ui.h"
#include "pilot_sigma_ui.h"
#include "pilot_sigma_playback.h"
#include "snapshot.h"
#include "../pilot_canvas/input.h"
#include "../pilot_canvas/shared.h"
#include "../pilot_canvas/raster.h"
#include <stdio.h>
#include <string.h>
#include <pthread.h>
#define PUBLIC __attribute__((visibility("default")))
PILOT_DECLARE_MODULE_MODEL();
static FxMenuSnapshot snapshot;
static const PilotSharedCanvas *canvas;
static void (*grid_view)(Rect,uint64_t,int);
static SigmaUiPageV2 pages[16],*page;
static int page_count,focus,saved,owner=-1,offset,dirty,zh;
static uint64_t epoch,layer;
static Rect view;
static Touch touch;
static SigmaUiDrawOps ops;
static pthread_mutex_t registry=PTHREAD_MUTEX_INITIALIZER;
static const SigmaPbTool *tools[16],*active;
static uint32_t photo;
static SigmaPbView pb;
static int tool_count,pb_valid;
static void leave_tool(void) {
    if(active) active->leave();
    active=NULL; pb_valid=0; memset(&pb,0,sizeof pb);
}
static int add_tool(const SigmaPbTool *t) {
    if(!t || t->size!=sizeof *t || !t->id || !*t->id || !t->title || !t->enter || !t->leave || !t->snapshot || !t->activate) return -1;
    int rc=-1;
    pthread_mutex_lock(&registry);
    for(int i=0;i<tool_count;i++) if(!strcmp(t->id,tools[i]->id)) goto done;
    if(tool_count<16) { tools[tool_count++]=t; rc=0; }
done:
    pthread_mutex_unlock(&registry);
    return rc;
}
static void remove_tool(const SigmaPbTool *t) {
    pthread_mutex_lock(&registry);
    for(int i=0;i<tool_count;i++) if(t==tools[i]) {
        if(t==active) leave_tool();
        --tool_count;
        memmove(tools+i,tools+i+1,(tool_count-i)*sizeof *tools);
        break;
    }
    pthread_mutex_unlock(&registry);
}
static void select_tool(const SigmaPbTool *t) {
    int same=active==t;
    leave_tool();
    if(!same && t) { active=t; t->enter(photo); }
}
static int toggle_tool(const SigmaPbTool *t) {
    int rc=-1;
    pthread_mutex_lock(&registry);
    if(photo) for(int i=0;i<tool_count;i++) if(tools[i]==t) { select_tool(t); rc=0; break; }
    pthread_mutex_unlock(&registry);
    return rc;
}
PUBLIC const SigmaPbHost *sigma_playback_v1(void) {
    static const SigmaPbHost host={add_tool,remove_tool,toggle_tool};
    return &host;
}
PUBLIC int sigma_ui_register_page_v2(const SigmaUiPageV2 *p) {
    if(!p || p->struct_size<offsetof(SigmaUiPageV2,controls) || !p->id || !*p->id || !p->on_render) return 0;
    SigmaUiPageV2 copy={0};
    memcpy(&copy,p,p->struct_size>=sizeof copy?sizeof copy:offsetof(SigmaUiPageV2,controls));
    const SigmaUiControls *c=copy.controls;
    if(c && (!c->count || !c->bounds || !c->activate)) return 0;
    int i=0;
    while(i<page_count && strcmp(pages[i].id,p->id)) ++i;
    if(i==16 || page==pages+i) return 0;
    pages[i]=copy;
    if(i==page_count) ++page_count;
    return 1;
}
PUBLIC uint32_t sigma_ui_sdk_version_v1(void) { return PILOT_SIGMA_UI_SDK_VERSION; }
PUBLIC int sigma_ui_is_open_v1(void) { return !!epoch; }
PUBLIC const SigmaUiDrawOps *sigma_ui_draw_ops_v1(void) { return epoch?&ops:NULL; }
PUBLIC void sigma_ui_request_redraw_v1(const char *id) {
    if(!id || (page && !strcmp(id,page->id))) dirty=1;
}
static void back(void) {
    SigmaUiPageV2 *old=page;
    page=NULL; owner=-1; focus=saved; offset=0; dirty=1; touch.down=0;
    if(old && old->on_leave) old->on_leave(old->user);
}
PUBLIC void sigma_ui_close_v1(void) {
    if(!epoch) return;
    uint64_t old=epoch; epoch=0;
    pthread_mutex_lock(&registry);
    leave_tool(); photo=0;
    pthread_mutex_unlock(&registry);
    back(); canvas->destroy(layer); layer=0;
    if(grid_view) grid_view(view,old,0);
}
/* Only a verified frontend may provide the LCD viewport, font renderer and
 * generation. Do not assume the LCD's full rectangle is the image. */
PUBLIC int pilot_fx30_sigma_open_v1(Rect v,uint64_t gen,uint32_t uid,int chinese,const SigmaUiDrawOps *draw) {
    static uint64_t last;
    if(!canvas || !snapshot || epoch || !gen || gen<=last || !v.w || !v.h || v.w>640 || v.h>480 ||
       v.x>640-v.w || v.y>480-v.h || !draw || draw->struct_size<sizeof ops || !draw->fill_rect ||
       !draw->draw_rect || !draw->draw_text || !draw->draw_hline || !draw->measure_text) return 0;
    if(grid_view) grid_view(v,gen,1);
    if(canvas->create(&layer)) { if(grid_view) grid_view(v,gen,0); return 0; }
    view=v; last=epoch=gen; ops=*draw; zh=!!chinese; dirty=1; offset=0;
    pthread_mutex_lock(&registry); photo=uid; pthread_mutex_unlock(&registry);
    return 1;
}
static int modules(void) {
    int n=0; FxMenuRow row;
    while(n<16 && snapshot(n,-1,&row)) n++;
    return n;
}
static int row_count(void) {
    if(photo) return active?limit(pb.count,0,SIGMA_PB_MAX_ROWS):tool_count;
    if(page) return page->controls?limit(page->controls->count(page->user),0,256):0;
    FxMenuRow r;
    if(owner>=0) return snapshot(owner,-1,&r)?limit(r.options,0,256):0;
    return modules()+page_count;
}
static int bounds(int i,SigmaUiRect *b) {
    if(page) return page->controls && page->controls->bounds(i,b,page->user);
    *b=(SigmaUiRect){16,48+48*(i-offset),608,46}; return 1;
}
static int activate(int i) {
    if(photo) {
        if(!active) { if(i<0 || i>=tool_count) return 0; saved=i; select_tool(tools[i]); focus=offset=0; }
        else if(pb_valid && (pb.kind==SIGMA_PB_LIST || pb.kind==SIGMA_PB_RETRY)) active->activate(pb.kind==SIGMA_PB_RETRY?-1:i);
        else return 0;
    } else if(page) {
        if(i<0 || !page->controls) return 0;
        page->controls->activate(i,page->user);
    } else if(owner<0 && i>=0) {
        int n=modules();
        if(i>=n+page_count) return 0;
        saved=i; focus=offset=0;
        if(i<n) owner=i;
        else {
            page=&pages[i-n];
            if(page->on_enter) page->on_enter(page->user);
            if(page && page->controls && page->controls->initial) focus=page->controls->initial(page->user);
        }
    } else return 0; /* Writes remain in the original MenuUI. */
    return 1;
}
static int navigate(const SigmaUiEvent *e) {
    int a=e->action;
    if(page && page->on_event && page->on_event(e,page->user)) return 1;
    if(a==SIGMA_UI_ACT_MENU) return -1;
    if(a==SIGMA_UI_ACT_BACK || a==SIGMA_UI_ACT_LEFT) {
        if(page && page->controls && page->controls->back && page->controls->back(page->user)) return 1;
        if(active) { leave_tool(); focus=saved; offset=0; return 1; }
        if(!page && owner<0) return -1;
        back(); return 1;
    }
    int n=row_count();
    focus=n?limit(focus,0,n-1):0;
    SigmaUiRect b;
    if(a==SIGMA_UI_ACT_OK || a==SIGMA_UI_ACT_RIGHT) {
        if(n && !bounds(focus,&b)) return 0;
        return activate(n?focus:-1);
    }
    if(!n) return 0;
    if(a>=SIGMA_UI_ACT_TOUCH_DOWN && a<=SIGMA_UI_ACT_TOUCH_UP) {
        int result=gesture(&touch,a-SIGMA_UI_ACT_TOUCH_DOWN,e->x,e->y,e->ts_ms);
        if(result==INPUT_DRAG && !page && abs(e->y-touch.y)>=24) {
            focus=limit(focus+(touch.y-e->y)/24,0,n-1); touch.y=e->y;
        }
        if(result!=INPUT_TAP) return result!=INPUT_PASS;
        for(int i=0;i<n;i++) if(bounds(i,&b) && b.w>0 && b.h>0 && e->x>=b.x && e->y>=b.y &&
            e->x<(int64_t)b.x+b.w && e->y<(int64_t)b.y+b.h && (page || (i>=offset && i<offset+9))) {
            focus=i; return activate(i);
        }
        return 0;
    }
    int delta=a==SIGMA_UI_ACT_UP?-1:a==SIGMA_UI_ACT_DOWN?1:
        (a==SIGMA_UI_ACT_DIAL_NAV || a==SIGMA_UI_ACT_DIAL_VAL)?limit(e->delta,-n,n):0;
    if(!delta) return 0;
    for(int i=focus+delta;i>=0 && i<n;i+=delta>0?1:-1) if(bounds(i,&b)) { focus=i; return 1; }
    return 0;
}
PUBLIC int pilot_fx30_sigma_event_v1(InputFocus f,const SigmaUiEvent *e) {
    if(!e || e->struct_size<sizeof *e || !e->action || e->action>SIGMA_UI_ACT_TOUCH_UP || input_owner(f,epoch,0)!=SIGMA) return 0;
    int playback=!!photo;
    if(playback) pthread_mutex_lock(&registry);
    int rc=navigate(e);
    if(playback) pthread_mutex_unlock(&registry);
    if(rc<0) sigma_ui_close_v1();
    else if(rc) dirty=1;
    return !!rc;
}
static void paint(uint16_t *dst,uint16_t w,uint16_t h,void *arg) {
    const uint32_t *src=arg;
    for(int i=0;i<w*h;i++) dst[i]=rgba4(src[i]);
}
PUBLIC int pilot_fx30_sigma_render_v1(uint64_t gen,uint32_t *pixels,size_t count) {
    if(!epoch || epoch!=gen || !pixels || count<640*480) return 0;
    if(!dirty && !photo && !(page && page->needs_redraw && page->needs_redraw(page->user))) return 1;
    dirty=0;
    SigmaUiDrawCtx ctx={pixels,640,480,0,0,640,480};
    ops.fill_rect(&ctx,0,0,640,480,0xec15202a);
    if(page) {
        page->on_render(&ctx,&ops,page->user);
        SigmaUiRect b;
        if(page && focus>=0 && focus<row_count() && bounds(focus,&b)) ops.draw_rect(&ctx,b.x,b.y,b.w,b.h,2,0xffedbc68);
    } else {
        if(photo) pthread_mutex_lock(&registry);
        if(active) {
            if(active->snapshot(&pb,!pb_valid,zh)) pb_valid=pb.count>=0 && pb.count<=SIGMA_PB_MAX_ROWS;
            if(!pb_valid) memset(&pb,0,sizeof pb);
            pb.headline[sizeof pb.headline-1]=0;
        }
        int n=row_count(); focus=n?limit(focus,0,n-1):0; offset=limit(offset,focus-8,focus);
        ops.draw_text(&ctx,24,12,active?pb.headline:photo?(zh?"回放工具":"Playback"):
            owner>=0?(zh?"选项 · 只读":"Options / read only"):(zh?"模块 · 已注册 / 下次启动":"Modules / registered / next boot"),1,0xffffff);
        for(int i=offset;i<n && i<offset+9;i++) {
            FxMenuRow r={0}; SigmaUiRect b; bounds(i,&b);
            if(active) {
                snprintf(r.label,sizeof r.label,"%.79s",pb.rows[i].label);
                snprintf(r.value,sizeof r.value,"%.31s",pb.rows[i].value);
            } else if(photo) snprintf(r.label,sizeof r.label,"%s",tools[i]->title);
            else if(owner>=0) { if(!snapshot(owner,i,&r)) continue; }
            else if(snapshot(i,-1,&r)) snprintf(r.value,sizeof r.value,"%s / %s",r.registered?"+":"?",r.enabled?"ON":"OFF");
            else { const SigmaUiPageV2 *p=pages+i-modules(); snprintf(r.label,sizeof r.label,"%s",p->title?p->title:p->id); }
            if(i==focus) ops.fill_rect(&ctx,b.x,b.y,b.w,b.h,0xff285772);
            ops.draw_text(&ctx,24,b.y+12,r.label,1,0xffffff);
            ops.draw_text(&ctx,420,b.y+12,r.value,1,0xbbe7ef);
        }
        if(photo) pthread_mutex_unlock(&registry);
    }
    if(!epoch || epoch!=gen) return 0;
    if(canvas->draw(layer,&(PilotCanvasLayerFrame){0,0,640,480,255},paint,pixels)) {
        sigma_ui_close_v1(); return 0;
    }
    return 1;
}
PUBLIC PilotStatus pilot_module_init(const PilotApi *api) {
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api) return PILOT_STATUS_INVALID_ARGUMENT;
    canvas=pilot_shared_canvas();
    snapshot=dlsym(RTLD_DEFAULT,"pilot_fx30_menu_snapshot_v1");
    grid_view=dlsym(RTLD_DEFAULT,"pilot_grid_view_v1");
    return canvas && snapshot?PILOT_STATUS_OK:PILOT_STATUS_DISABLED;
}
