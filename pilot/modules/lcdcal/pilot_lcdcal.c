// SPDX-License-Identifier: GPL-3.0-only
/* FX30 LCDCal: only the pixels of our reference chart are transformed.
 * No panel setters, image pipeline, firmware writes or background state. */
#include "pilot_ui.h"
#include "../pilot_canvas/shared.h"
#include "../pilot_canvas/rects.h"
#include "preview.h"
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
enum { SHOW, TYPE, VIEW, GRAY_TEST, RGB_TEST, SOLID };
static PilotUiOption chart[]={
    {.label="Show Chart",.kind=PILOT_UI_OPT_BOOL,.on_change=change},
    PICK("Chart Type",types),PICK("Display Mode",modes),ACTION("Grayscale Test","Show"),
    ACTION("RGB Test","Show"),PICK("Solid Test",solids)
};
enum { START, UNDO, ZERO, RELOAD, COPY, DEFAULTS, STATUS };
static PilotUiOption commands[]={
    ACTION("Try Changes","Start"),ACTION("Discard Changes","Last saved"),
    ACTION("Reset Tuning","Zero"),PICK("Reload Profile",reload_choices),
    PICK("Copy Profile",targets),PICK("Restore Defaults",defaults),
    {.label="Calibration Status",.kind=PILOT_UI_OPT_ACTION,.action_text="Chart only"}
};
/* These are information pages, not panel controls. Do not let a user mistake
 * a successful chart submission for live or playback calibration. */
static PilotUiOption scope[]={
    {.label="Full LCD",.kind=PILOT_UI_OPT_ACTION,.action_text="Not supported"},
    {.label="Adjustment Scope",.kind=PILOT_UI_OPT_ACTION,.action_text="Chart only"}
};
enum { SLOT, LIVE, PHOTO, CHART, ADJUST, SAVE, MORE };
static PilotUiOption opts[]={
    PICK("Profile",names),PAGE("Live View Calibration",scope,2),PAGE("Photo Calibration",scope,2),
    PAGE("Reference Chart",chart,sizeof chart/sizeof *chart),PAGE("Adjust Colors",tuning,PARAMS),
    ACTION("Save Profile","Save"),PAGE("More Options",commands,sizeof commands/sizeof *commands)
};
#undef PICK
#undef PAGE
#undef ACTION

/* Trial undo restores the working copy, including the previous chart type. */
static struct {
    uint64_t id;
    int slot,mode,view,type,solid,field,before[PARAMS];
} session;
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
    out[n++]=(FxCanvasRect){140,120,360,240,{17,17,17,255}};
    static const uint8_t colors[][4]={
        {255,255,255,255},{0,0,0,255},{128,128,128,255},
        {255,0,0,255},{0,255,0,255},{0,0,255,255}
    };
    static const int counts[]={24,16,3,1};
    int type=chart[TYPE].value;
    for(int i=0;i<counts[type];i++) {
        FxCanvasRect r={142+i%6*60,122+i/6*60,56,56,{0}};
        if(!type) memcpy(r.rgba,patches[i],4);
        else if(type==1) {
            uint8_t y=17*i;
            r=(FxCanvasRect){144+22*i,124,22,232,{y,y,y,255}};
        } else {
            int w=type==2?120:360;
            r=(FxCanvasRect){140+w*i,120,w,240,{0}};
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
    if(session.id) count+=edit_strip(rects+count,p->edit);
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
    session.id=0;
}
static int redraw(void)
{
    Profile *p=&profiles[opts[SLOT].value];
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
        chart[TYPE].value=chart[SOLID].value=opts[CHART].value=0;
        chart[VIEW].value=1;
        redraw(); commands[STATUS].action_text="Draft reset"; return;
    }
    if(o==chart+GRAY_TEST || o==chart+RGB_TEST || o==chart+SOLID) {
        chart[TYPE].value=o==chart+GRAY_TEST?1:o==chart+RGB_TEST?2:3;
        chart[SHOW].value=1;
    }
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
    opts[LIVE].action_text=opts[PHOTO].action_text="Not supported";
    chart[VIEW].value=1;
    for(int i=0;i<3;i++) load_profile(i);
    change(opts,NULL);
    return pilot_ui_register_options(LCD_OWNER,opts,sizeof opts/sizeof *opts);
}
