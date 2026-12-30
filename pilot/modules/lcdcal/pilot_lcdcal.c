// SPDX-License-Identifier: GPL-3.0-only
/* Default builds only transform the reference chart. The optional FX30
 * live experiment has its own build, menu, baseline and rollback path. */
#if defined(PILOT_LCDCAL_LIVE_LAB) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "pilot_ui.h"
#include "../pilot_canvas/shared.h"
#include "../pilot_canvas/rects.h"
#include "preview.h"
#include "source.h"
#include "../precapture/movie_input.h"
#include "../precapture/still_ap.h"
#include "reference.h"
#include "edit_input.h"
#include <stdio.h>
#include "profiles.inc"
#ifdef PILOT_LCDCAL_EMBED
#define LCD_OWNER "pilot_canvas.so"
#else
#define LCD_OWNER "pilot_lcdcal.so"
PILOT_DECLARE_MODULE_MODEL();
#endif

static const PilotSharedCanvas *canvas;
static PilotCanvasLayer layer;
static const char *const modes[]={"Original","Adjusted","Split A/B"};
static const char *const types[]={"24 Patches","Grayscale","RGB Bars","Solid"};
static const char *const solids[]={"White","Black","Gray","Red","Green","Blue"};
static const char *const targets[]={"Cancel","Copy to A","Copy to B","Copy to C"};
static const char *const reload_choices[]={"Cancel","Discard and reload"};
static const char *const defaults[]={"Cancel","Reset draft"};
static const char *const names[]={"A","B","C"};
static const char *const steps[]={"-7","-6","-5","-4","-3","-2","-1","0","+1","+2","+3","+4","+5","+6","+7"};
static void change(PilotUiOption *,void *);
#define PICK(s,a) {.label=s,.kind=PILOT_UI_OPT_ENUM,.choices=a,.choice_count=sizeof(a)/sizeof *(a),.on_change=change}
#define ACTION(s,t) {.label=s,.kind=PILOT_UI_OPT_ACTION,.action_text=t,.on_change=change}
#define PAGE(s,a,n) {.label=s,.kind=PILOT_UI_OPT_SUBMENU,.sub_options=a,.sub_count=n}
static PilotUiOption tuning[PARAMS]={
    PICK("Temperature",steps),PICK("Tint",steps),PICK("Saturation",steps),PICK("Contrast",steps),
    PICK("Gamma",steps),PICK("Red",steps),PICK("Green",steps),PICK("Blue",steps)
};
enum { SHOW, TYPE, VIEW, GRAY_TEST, RGB_TEST, SOLID, FULL };
static PilotUiOption chart[]={
    {.label="Show Chart",.kind=PILOT_UI_OPT_BOOL,.on_change=change},
    PICK("Chart Type",types),PICK("Display Mode",modes),ACTION("Grayscale Test","Show"),
    ACTION("RGB Test","Show"),PICK("Solid Test",solids),
    {.label="Full Screen Chart",.kind=PILOT_UI_OPT_BOOL,.on_change=change}
};
enum { START, UNDO, ZERO, RELOAD, COPY, DEFAULTS, STATUS };
static PilotUiOption commands[]={
    ACTION("Try Changes","Start"),ACTION("Discard Changes","Last saved"),
    ACTION("Reset Tuning","Zero"),PICK("Reload Profile",reload_choices),
    PICK("Copy Profile",targets),PICK("Restore Defaults",defaults),
    ACTION("Calibration Status","Chart only")
};
/* Both pages share one result. Always identify the origin of the numbers. */
static PilotUiOption scope[]={
#ifdef PILOT_LCDCAL_LIVE_LAB
    ACTION("Last Scene Sample","--"),
#else
    {.label="Full LCD",.kind=PILOT_UI_OPT_ACTION,.action_text="Not supported"},
#endif
    ACTION("Check LCD Source","Read only"),
    {.label="Matrix 0 (Q9)",.kind=PILOT_UI_OPT_ACTION,.action_text="--"},
    {.label="Curve 0 [24]",.kind=PILOT_UI_OPT_ACTION,.action_text="--"},
    {.label="Simulated Changes",.kind=PILOT_UI_OPT_ACTION,.action_text="--"}
};
#ifdef PILOT_LCDCAL_LIVE_LAB
static PilotUiOption photo_menu[]={
    ACTION("Check Single Photo","Read only"),ACTION("Probe Status","Off"),
    ACTION("Stop Probe","Stop"),PAGE("Source Simulation",scope,sizeof scope/sizeof *scope)
};
#else
#define photo_menu scope
#endif
static PilotApi observer;
static LcdReadCp cp_reader;
static void clear_check(const char *message)
{
#ifdef PILOT_LCDCAL_LIVE_LAB
    scope[0].action_text="--";
#endif
    scope[1].action_text=message;
    for(int i=2;i<=4;i++) scope[i].action_text="--";
}
static int lcd_standby(uintptr_t base)
{
    if(fx_movie_input_read(&observer,base,NULL)!=FX_MOVIE_STANDBY) return 0;
    /* Reject HDMI and forced output. These model hints cannot prove privacy. */
    static const struct { uint32_t desc,id,cell,expected; } fields[]={
        {0x4a4e870,0x2e4,0x82310e0,0}, {0x4a5d4d8,0xd22,0x8347764,1},
        {0x4a63130,0x1056,0x8369880,0}
    };
    for(size_t i=0;i<sizeof fields/sizeof *fields;i++) {
        uint64_t desc[5]; uint32_t value;
        if(observer.memory_read(base+fields[i].desc,desc,sizeof desc) || desc[0]!=fields[i].id ||
           desc[3]!=fields[i].cell-0x8220540 || desc[4]!=4 ||
           observer.memory_read(base+fields[i].cell,&value,sizeof value) || value!=fields[i].expected) return 0;
    }
    return 1;
}
typedef struct { int m0,m1,c0,c1,changed; } Simulation;
static int simulate(const Calibration *src,const int *params,Simulation *out)
{
    Calibration dst;
    if(!lcd_convert(src,params,&dst)) return 0;
    int changed=0;
    for(int i=0;i<9;i++) changed+=src->matrix[i]!=dst.matrix[i];
    for(int c=0;c<3;c++) for(int i=0;i<49;i++) changed+=src->curve[c][i]!=dst.curve[c][i];
    *out=(Simulation){coefficient(src->matrix[0]),coefficient(dst.matrix[0]),
                      src->curve[0][24],dst.curve[0][24],changed};
    return 1;
}
static void display_simulation(const Simulation *s)
{
    static char matrix[24],mid[24],changes[24];
    snprintf(matrix,sizeof matrix,"%d -> %d",s->m0,s->m1);
    snprintf(mid,sizeof mid,"%d -> %d",s->c0,s->c1);
    snprintf(changes,sizeof changes,"%d / 156",s->changed);
    scope[1].action_text="Simulated only";
    scope[2].action_text=matrix; scope[3].action_text=mid; scope[4].action_text=changes;
}
static void check_source(const Profile *p,uintptr_t base)
{
    Calibration src;
    Simulation s;
    if(!cp_reader || !observer.memory_read) { clear_check("No reader"); return; }
    if(!p->state) { clear_check("Invalid profile"); return; }
    if(!lcd_standby(base)) { clear_check("Check STBY/LCD"); return; }
    if(!lcd_read_source(cp_reader,&src) || !lcd_standby(base)) { clear_check("Source rejected"); return; }
    if(!simulate(&src,p->edit,&s)) { clear_check("Invalid tuning"); return; }
#ifdef PILOT_LCDCAL_LIVE_LAB
    scope[0].action_text="Menu sample";
#endif
    display_simulation(&s);
}
#ifdef PILOT_LCDCAL_LIVE_LAB
static const char *const live_choices[]={"Cancel","Try for 3s"};
static PilotUiOption live_menu[]={
    ACTION("Check Still View","Read only"),PICK("Full LCD Red",live_choices),
    ACTION("Trial Status","Off"),ACTION("Stop Trial","Stop"),
    ACTION("Check Movie View","Read only"),PAGE("Source Simulation",scope,sizeof scope/sizeof *scope)
};
#else
#define live_menu scope
#endif
enum { SLOT, LIVE, PHOTO, CHART, ADJUST, SAVE, MORE };
static PilotUiOption opts[]={
    PICK("Profile",names),PAGE("Live View Calibration",live_menu,sizeof live_menu/sizeof *live_menu),
    PAGE("Photo Calibration",photo_menu,sizeof photo_menu/sizeof *photo_menu),
    PAGE("Reference Chart",chart,sizeof chart/sizeof *chart),PAGE("Adjust Colors",tuning,PARAMS),
    ACTION("Save Profile","Save"),PAGE("More Options",commands,sizeof commands/sizeof *commands)
};
#undef PICK
#undef PAGE
#undef ACTION

/* Trial undo restores the working copy, including the previous chart type. */
static struct {
    uint64_t id;
    int slot,mode,view,type,solid,full,field,before[PARAMS];
} session;
#ifdef PILOT_LCDCAL_LIVE_LAB
#include "live.inc"
#endif
/* One layer for the reference and the eight adjustment indicators. The
 * neutral notch is fixed. Preserve all 24 sRGB patches during comparison. */
enum { CHART_MAX=49, EDIT_RECTS=1+PARAMS*3 };
static size_t edit_strip(FxCanvasRect *out,const int *p)
{
    size_t n=0;
    out[n++]=(FxCanvasRect){140,360,360,34,{17,17,17,255}};
    for(int i=0;i<PARAMS;i++) {
        int x=145+44*i;
        uint8_t level=session.field==i?235:87;
        out[n++]=(FxCanvasRect){x,375,36,2,{level,level,level,255}};
        out[n++]=(FxCanvasRect){x+17,372,2,8,{150,150,150,255}};
        FxCanvasRect knob={x+16+2*p[i],369,4,14,{255,255,255,255}};
        if(i>=RED) for(int c=0;c<3;c++) knob.rgba[c]=i-RED==c?255:104;
        if(opts[CHART].value==1) knob.rgba[0]=knob.rgba[1]=knob.rgba[2]=100;
        out[n++]=knob;
    }
    return n;
}
/* One background plus at most 48 split patches, in 640x480 LCD space. */
static size_t chart_rects(FxCanvasRect out[49],const LcdTransform *t,int mode)
{
    size_t n=0;
    int full=chart[FULL].value;
    int x=full?0:140, y=full?0:120, w=full?640:360, h=full?480:240;
    out[n++]=(FxCanvasRect){x,y,w,h,{17,17,17,255}};
    static const uint8_t colors[][4]={
        {255,255,255,255},{0,0,0,255},{128,128,128,255},
        {255,0,0,255},{0,255,0,255},{0,0,255,255}
    };
    static const int counts[]={24,16,3,1};
    int type=chart[TYPE].value;
    for(int i=0;i<counts[type];i++) {
        FxCanvasRect r={142+i%6*60,122+i/6*60,56,56,{0}};
        if(!type) {
            if(full) r=(FxCanvasRect){10+i%6*104,8+i/6*116,100,112,{0}};
            memcpy(r.rgba,patches[i],4);
        } else if(type==1) {
            uint8_t y=17*i;
            r=full?(FxCanvasRect){40*i,0,40,480,{y,y,y,255}}:
                   (FxCanvasRect){144+22*i,124,22,232,{y,y,y,255}};
        } else {
            /* Even boundaries preserve equal halves and cover every pixel. */
            int left=2*(w*i/(2*counts[type])),right=2*(w*(i+1)/(2*counts[type]));
            r=(FxCanvasRect){x+left,y,right-left,h,{0}};
            memcpy(r.rgba,colors[type==2?i+3:chart[SOLID].value],4);
        }
        if(mode==3) r.w/=2;
        if(mode!=2) out[n++]=r;
        if(mode==1) continue;
        if(mode==3) r.x+=r.w;
        FxCanvasRect original=r;
        for(int c=0;c<3;c++) r.rgba[c]=lcd_channel(t,original.rgba,c);
        out[n++]=r;
    }
    return n;
}
static void stop_chart(const char *msg)
{
    if(layer) canvas->destroy(layer);
    layer=0; opts[CHART].value=0; commands[STATUS].action_text=msg;
}
static void refresh(void)
{
    Profile *p=profiles+opts[SLOT].value;
    if(!opts[CHART].value) { stop_chart(p->state?"Chart only":"Invalid profile"); return; }
    LcdTransform t;
    if(!make_transform(p->edit,&t)) { stop_chart("Invalid tuning"); return; }
    if(!canvas) canvas=pilot_shared_canvas();
    FxCanvasRects submit=dlsym(RTLD_DEFAULT,FX_CANVAS_RECTS_SYMBOL);
    if(!canvas || !canvas->create || !canvas->destroy || !submit) { stop_chart("No Canvas"); return; }
    FxCanvasRect rects[CHART_MAX+EDIT_RECTS];
    size_t count=chart_rects(rects,&t,opts[CHART].value);
    if(session.id && !chart[FULL].value) count+=edit_strip(rects+count,p->edit);
    for(int retry=0;retry<2;retry++) {
        if(!layer && (canvas->create(&layer) || !layer)) { stop_chart("Canvas busy"); return; }
        int (*retain)(uint64_t,int)=dlsym(RTLD_DEFAULT,"pilot_fx30_canvas_static_v1");
        if(retain) retain(layer,1);
        PilotStatus rc=submit(layer,rects,count);
        if(rc==PILOT_STATUS_NOT_FOUND) { layer=0; continue; }
        if(rc) { stop_chart("Chart failed"); return; }
        commands[STATUS].action_text="Chart queued";
        return;
    }
    stop_chart("No Canvas");
}
static void edit_finish(int cancel)
{
    Profile *p=&profiles[session.slot];
    if(cancel) memcpy(p->edit,session.before,sizeof session.before);
    opts[CHART].value=session.mode;
    chart[VIEW].value=session.view;
    chart[TYPE].value=session.type;
    chart[SOLID].value=session.solid;
    chart[FULL].value=session.full;
    session.id=0;
}
static int redraw(void)
{
    Profile *p=&profiles[opts[SLOT].value];
    clear_check("Read only");
    int requested=opts[CHART].value;
    refresh();
    int failed=session.id && requested && !layer;
    if(failed) {
        /* Canvas busy or lost: undo only the draft, do not retry in a loop. */
        const char *reason=commands[STATUS].action_text;
        edit_finish(1);
        stop_chart(reason);
    }
    chart[SHOW].value=!!opts[CHART].value;
    if(chart[SHOW].value) chart[VIEW].value=opts[CHART].value-1;
    opts[CHART].action_text=commands[STATUS].action_text;
    /* Publish menu values only after any failed draft has been rolled back. */
    for(int i=0;i<PARAMS;i++) tuning[i].value=p->edit[i]+7;
    opts[SAVE].action_text=!p->state?"Invalid profile":
        memcmp(p->saved,p->edit,sizeof p->edit)?"Edited":"Save";
    commands[START].action_text=failed?commands[STATUS].action_text:session.id?"Editing":"Start";
    commands[UNDO].action_text=session.id?"Before trial":"Last saved";
    return !failed;
}
static void edit_start(void)
{
    static uint64_t next_id;
    if(session.id) return;
    Profile *p=&profiles[opts[SLOT].value];
    if(!p->state) { commands[START].action_text="Invalid profile"; return; }
    if(!++next_id) ++next_id;
    session.id=next_id; session.slot=opts[SLOT].value;
    session.mode=opts[CHART].value; session.field=0;
    session.view=chart[VIEW].value; session.type=chart[TYPE].value; session.solid=chart[SOLID].value;
    session.full=chart[FULL].value;
    memcpy(session.before,p->edit,sizeof session.before);
    opts[CHART].value=2;
    redraw();
}
__attribute__((visibility("default")))
uint64_t pilot_fx30_lcd_edit_id_v1(void) { return session.id; }
__attribute__((visibility("default")))
int pilot_fx30_lcd_event_v1(uint64_t id,int action,int delta)
{
    if(!id || session.id!=id || session.slot!=opts[SLOT].value) return 0;
    Profile *p=&profiles[session.slot];
    switch(action) {
    case LCD_EDIT_PREV: case LCD_EDIT_NEXT:
        session.field=(session.field+(action==LCD_EDIT_NEXT?1:PARAMS-1))%PARAMS;
        break;
    case LCD_EDIT_STEP: {
        int *v=&p->edit[session.field];
        int64_t next=(int64_t)*v+delta;
        *v=next>7?7:next< -7?-7:(int)next;
        break;
    }
    case LCD_EDIT_COMPARE_DOWN: case LCD_EDIT_COMPARE_UP:
        opts[CHART].value=action==LCD_EDIT_COMPARE_DOWN?1:2;
        break;
    case LCD_EDIT_ZERO: memset(p->edit,0,sizeof p->edit); break;
    case LCD_EDIT_CANCEL: edit_finish(1); break;
    case LCD_EDIT_CONFIRM:
        if(!save_profile(session.slot)) { opts[SAVE].action_text="Save failed"; return 0; }
        edit_finish(0); break;
    default: return 0;
    }
    if(!redraw()) return 0;
    if(action==LCD_EDIT_CONFIRM) opts[SAVE].action_text="SD only";
    return 1;
}
static void change(PilotUiOption *o,void *unused)
{
    (void)unused;
    if((unsigned)opts[SLOT].value>=3) opts[SLOT].value=0;
    int slot=opts[SLOT].value;
    Profile *p=profiles+slot;
    if(o->kind==PILOT_UI_OPT_ACTION) o->value=0;
#ifdef PILOT_LCDCAL_LIVE_LAB
    if(live_action(o,p)) return;
#endif
    if(o==scope+1) { check_source(p,fx_photo_appfw_base()); return; }
    if(o==commands+STATUS) {
        if(layer) {
            int (*drawn)(uint64_t)=dlsym(RTLD_DEFAULT,"pilot_fx30_canvas_drawn_v1");
            o->action_text=drawn && drawn(layer)?"Sprite drawn":"Chart queued";
            opts[CHART].action_text=o->action_text;
        }
        return;
    }
    if(o==commands+RELOAD) {
        int confirmed=o->value; o->value=0;
        if(confirmed!=1) return;
        if(session.id) edit_finish(1);
        int loaded=load_profile(slot);
        redraw(); commands[STATUS].action_text=loaded?"Loaded":"Read failed";
        return;
    }
    if(o==commands+COPY) {
        int choice=o->value; o->value=0;
        if(choice<1 || choice>3) return;
        Profile *target=profiles+choice-1;
        const char *reason=NULL;
        if(session.id) reason="Finish trial";
        else if(p==target) reason="Same profile";
        else if(!p->state || !target->state) reason="Invalid profile";
        else if(memcmp(target->edit,target->saved,sizeof target->edit)) reason="Unsaved target";
        if(reason) { commands[STATUS].action_text=reason; return; }
        /* Copy into memory only. The ordinary Save still checks the disk. */
        memcpy(target->edit,p->edit,sizeof p->edit);
        opts[SLOT].value=choice-1;
        redraw();
        commands[STATUS].action_text=choice==1?"Draft A":choice==2?"Draft B":"Draft C";
        return;
    }
    if(o==commands+DEFAULTS) {
        int reset=o->value; o->value=0;
        if(reset!=1) return;
        if(session.id) edit_finish(1);
        memset(p->edit,0,sizeof p->edit);
        chart[FULL].value=chart[TYPE].value=chart[SOLID].value=opts[CHART].value=0;
        chart[VIEW].value=1;
        redraw(); commands[STATUS].action_text="Draft reset"; return;
    }
    if(o==chart+GRAY_TEST || o==chart+RGB_TEST || o==chart+SOLID) {
        chart[TYPE].value=o==chart+GRAY_TEST?1:o==chart+RGB_TEST?2:3;
        chart[SHOW].value=1;
    }
    if(chart[FULL].value!=1) chart[FULL].value=0;
    if((unsigned)chart[TYPE].value>=4) chart[TYPE].value=0;
    if((unsigned)chart[SOLID].value>=6) chart[SOLID].value=0;
    if((unsigned)chart[VIEW].value>=3) chart[VIEW].value=1;
    opts[CHART].value=chart[SHOW].value?chart[VIEW].value+1:0;
    if(o==commands+START) { edit_start(); return; }
    /* Viewing the original or hiding the chart must not discard the draft. */
    if(session.id && slot!=session.slot) edit_finish(1);
    if(o==opts+SAVE) {
        if(session.id) pilot_fx30_lcd_event_v1(session.id,LCD_EDIT_CONFIRM,0);
        else opts[SAVE].action_text=save_profile(slot)?"SD only":"Save failed";
        return;
    }
    if(o==commands+UNDO) {
        if(session.id) { pilot_fx30_lcd_event_v1(session.id,LCD_EDIT_CANCEL,0); return; }
        memcpy(p->edit,p->saved,sizeof p->edit);
    }
    if(o==commands+ZERO) memset(p->edit,0,sizeof p->edit);
    for(int i=0;i<PARAMS;i++) if(o==tuning+i && (unsigned)o->value<15) {
        session.field=i;
        p->edit[i]=o->value-7;
    }
    redraw();
}
#ifdef PILOT_LCDCAL_EMBED
PilotStatus fx_lcdcal_init(const PilotApi *api)
#else
__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
#endif
{
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api) return PILOT_STATUS_INVALID_ARGUMENT;
    files=api->file;
    observer=(PilotApi){.abi_version=api->abi_version,.struct_size=sizeof observer,
                       .feature_flags=api->feature_flags,.memory_read=api->memory_read};
    cp_reader=(api->feature_flags&PILOT_FEATURE_CP_MEMORY) && api->cp_mem &&
        api->cp_mem->struct_size>=offsetof(PilotCpMemApi,write)?api->cp_mem->read:NULL;
    opts[PHOTO].action_text="Read only";
#ifdef PILOT_LCDCAL_LIVE_LAB
    cp_patch=cp_reader && api->cp_mem->struct_size>=offsetof(PilotCpMemApi,write_async)?api->cp_mem->patch:NULL;
    opts[LIVE].action_text="3s lab";
#else
    opts[LIVE].action_text="Read only";
#endif
    chart[VIEW].value=1;
    for(int i=0;i<3;i++) load_profile(i);
    change(opts,NULL);
    return pilot_ui_register_options(LCD_OWNER,opts,sizeof opts/sizeof *opts);
}
