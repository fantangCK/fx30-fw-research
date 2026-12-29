/* FX30 Grid. Manual LCD references are not measured image bounds. All public
 * view and menu calls are serialized on the UI thread. No camera setters. */
#include "pilot_ui.h"
#include "profiles.h"
#include "../pilot_canvas/shared.h"
#include <stdio.h>
PILOT_DECLARE_MODULE_MODEL();
static const PilotFileApi *storage;
static GridBook book;
static Grid current;
static Rect view;
static uint64_t grid_layer,view_epoch;
static int hidden;
static const PilotSharedCanvas *canvas;
static const char *names[3];
/* Keep G1 wire IDs stable. Sony basic guides are not new FX30 menu choices.
 * A legacy profile retains its exact drawing until a different guide is selected. */
static const uint8_t guide_ids[]={0,2,4,5,7,8,9,10,11,12};
static const char *const guides[]={"None","Golden","Horizontal","Vertical","Rows / cols","Spiral TL","Spiral TR","Spiral BL","Spiral BR","Symmetry","Saved guide"};
_Static_assert(sizeof guides/sizeof *guides==sizeof guide_ids+1,"guide choices");
static const char *const formats[]={"None","3:2","4:3","1:1","5:4","4:5","1.85:1","16:9","9:16","2:1","2.35:1","2.39:1","Custom"};
static const char *const masks[]={"Off","25%","50%","75%","100%"};
static const char *const opacity[]={"25%","50%","75%","100%"},*const colors[]={"White","Yellow","Cyan","Red","Black"};
static const char *const params[]={"Width","Columns","Rows","X offset","Y offset","Aspect W","Aspect H"};
static const char *const commands[]={"Cancel","Save A/B/C","Reset current"};
static const char *const steps[]={"Cancel","Decrease","Increase"};
static const char *const ranges[]={"Off","LCD 16:9","LCD 3:2","LCD 4:3","Auto image"};
static inline int grid_load(const PilotFileApi *file,GridBook *out) {
    uint8_t buf[sizeof *out+1];
    size_t n=0;
    if(!file || file->struct_size<offsetof(PilotFileApi,write_bytes) || !file->read_bytes ||
       file->read_bytes(file,"grid.bin",buf,sizeof buf,&n)!=PILOT_STATUS_OK || n!=sizeof *out) return 0;
    GridBook b; memcpy(&b,buf,sizeof b);
    if(!grid_book_valid(&b)) return 0;
    *out=b;
    return 1;
}
static inline int grid_save(const PilotFileApi *file,GridBook *b) {
    GridBook check;
    b->check=grid_check(b);
    return grid_book_valid(b) && file && file->struct_size>=offsetof(PilotFileApi,append_bytes) &&
       file->write_bytes && file->read_bytes && file->write_bytes(file,"grid.bin",b,sizeof *b)==PILOT_STATUS_OK &&
       grid_load(file,&check) && !memcmp(b,&check,sizeof check);
}
static void change(PilotUiOption *,void *);
#define CHOICE(label_,array) {.label=label_,.kind=PILOT_UI_OPT_ENUM,.choices=array,.choice_count=sizeof(array)/sizeof*(array),.on_change=change}
#define SWITCH(label_) {.label=label_,.kind=PILOT_UI_OPT_BOOL,.on_change=change}
#define PAGE(title,rows) {.label=title,.kind=PILOT_UI_OPT_SUBMENU,.sub_options=rows,.sub_count=sizeof(rows)/sizeof *(rows)}
#define INFO(title,text) {.label=title,.kind=PILOT_UI_OPT_ACTION,.action_text=text,.on_change=change}
static PilotUiOption frames[]={
    CHOICE("Frame",formats),CHOICE("Second Frame",formats),CHOICE("Matte",masks),SWITCH("Rotate Ratio")
};
static PilotUiOption style[]={
    CHOICE("Line Color",colors),CHOICE("Opacity",opacity),SWITCH("Dashed")
};
enum { EDIT=1, RESULT, PARAMETER, VALUE, ADJUST };
static PilotUiOption presets[]={
    CHOICE("Profile",names),CHOICE("Edit Profile",commands),INFO("Profile Status","Ready"),
    CHOICE("Parameter",params),INFO("Current Value",""),CHOICE("Adjust",steps)
};
/* Six rows plus the SDK's module switch fit in one native LCD page. */
enum { STATUS=5, AUTO_VIEW=4 };
static PilotUiOption opts[]={
    CHOICE("Reference Area",ranges),CHOICE("Guides",guides),PAGE("Framing",frames),
    PAGE("Line Style",style),PAGE("Presets and Tuning",presets),INFO("Grid Status","Off")
};
static const struct { PilotUiOption *row; uint8_t *field; } bindings[]={
    {frames,&current.primary},{frames+1,&current.secondary},{frames+2,&current.mask},{frames+3,&current.rotate},
    {style,&current.color},{style+1,&current.alpha},{style+2,&current.dash}
};
static void sync_values(void) {
    for(size_t i=0;i<sizeof bindings/sizeof *bindings;i++) bindings[i].row->value=*bindings[i].field;
    size_t i=0;
    while(i<sizeof guide_ids && guide_ids[i]!=current.guide) ++i;
    opts[1].value=(int)i;
    opts[1].choice_count=sizeof guide_ids+(i==sizeof guide_ids);
    static char value[12];
    int values[]={current.width,current.cols,current.rows,current.dx,current.dy,current.a,current.b};
    if((unsigned)presets[PARAMETER].value<sizeof values/sizeof *values) {
        snprintf(value,sizeof value,"%d",values[presets[PARAMETER].value]);
        presets[VALUE].action_text=value;
    }
}
static void close_layer(void) {
    if(grid_layer) { canvas->destroy(grid_layer); grid_layer=0; }
}
static void paint(uint16_t *p,uint16_t w,uint16_t h,void *ctx) {
    *(int *)ctx=grid_paint((Surface){p,w,h},&current);
}
static void refresh(void) {
    /* Auto is offered only while a real provider is available. If lost,
     * keep the selection visible and wait rather than guessing a ratio. */
    unsigned mode=opts[0].value;
    opts[0].choice_count=AUTO_VIEW+(view_epoch || mode==AUTO_VIEW);
    Rect area=view;
    const char *status="Off";
    if(!mode || mode>AUTO_VIEW) goto stop;
    if(hidden) { status="Paused"; goto stop; }
    if(mode==AUTO_VIEW) {
        if(!view_epoch) { status="No image viewport"; goto stop; }
    } else {
        static const uint8_t ratios[][2]={{16,9},{3,2},{4,3}};
        const uint8_t *ratio=ratios[mode-1];
        if(!fit_rect((Rect){0,0,640,480},ratio[0],ratio[1],&area)) { status="Invalid ratio"; goto stop; }
    }
    if(!current.primary && !current.secondary && !current.safe && !current.center &&
       (!current.guide || (current.guide==7 && current.rows==1 && current.cols==1))) {
        status="Select guide or frame"; goto stop;
    }
    if(!canvas) canvas=pilot_shared_canvas();
    if(!canvas) { status="Canvas unavailable"; goto stop; }
    PilotCanvasLayerFrame frame={area.x,area.y,area.w,area.h,255};
    /* A fixed LCD reference survives a new widget. Measured image bounds
     * belong to the viewport provider and must not cross epochs. */
    int (*retain)(uint64_t,int)=dlsym(RTLD_DEFAULT,"pilot_fx30_canvas_static_v1");
    for(int attempt=0;attempt<2;attempt++) {
        if(!grid_layer && canvas->create(&grid_layer)) { status="Canvas busy"; break; }
        if(retain) retain(grid_layer,mode!=AUTO_VIEW);
        int valid=0;
        PilotStatus rc=canvas->draw(grid_layer,&frame,paint,&valid);
        if(rc==PILOT_STATUS_NOT_FOUND) { grid_layer=0; status="Canvas unavailable"; continue; }
        if(rc) status=rc==PILOT_STATUS_RANGE ? "Canvas limit" : "Canvas unavailable";
        else if(!valid) status="Invalid ratio";
        else { opts[STATUS].action_text=mode==AUTO_VIEW?"Image queued":ranges[mode]; return; }
        break;
    }
stop:
    close_layer(); opts[STATUS].action_text=status;
}
/* Never infer this rectangle from the host widget (it also contains HUD). */
__attribute__((visibility("default")))
void pilot_grid_view_v1(Rect next,uint64_t epoch,int occluded) {
    static uint64_t latest;
    if(epoch && epoch<latest) return;
    if(epoch) latest=epoch;
    if(next.w<2 || next.h<2 || next.w>640 || next.h>480 || next.x>640-next.w || next.y>480-next.h) epoch=0;
    if(view_epoch==epoch && !memcmp(&view,&next,sizeof view) && hidden==!!occluded) return;
    if(view_epoch!=epoch) close_layer();
    view=next; view_epoch=epoch; hidden=!!occluded; refresh();
}
static void change(PilotUiOption *o,void *user) {
    (void)user;
    if(o->kind==PILOT_UI_OPT_ENUM && (unsigned)o->value>=o->choice_count) return;
    unsigned id=presets[0].value;
    if(id>=3) return;
    Grid before=current;
    if(o->kind==PILOT_UI_OPT_ACTION) o->value=0;
    if(o==presets) {
        current=book.presets[id].grid;
        presets[RESULT].action_text="Ready";
    } else if(o==presets+EDIT) {
        int cmd=o->value; o->value=0;
        if(cmd==1) {
            GridBook candidate=book;
            candidate.presets[id].grid=current;
            if(grid_save(storage,&candidate)) { book=candidate; presets[RESULT].action_text="Saved"; }
            else presets[RESULT].action_text="Save failed";
            return;
        }
        if(cmd==2) current=grid_default();
    } else if(o==presets+ADJUST) {
        int cmd=o->value; o->value=0;
        if(cmd==1 || cmd==2) {
            int by=cmd==1?-1:1;
            switch(presets[PARAMETER].value) {
            case 0: current.width=limit(current.width+by,1,4); break;
            case 1: current.cols=limit(current.cols+by,1,12); break;
            case 2: current.rows=limit(current.rows+by,1,12); break;
            case 3: current.dx=limit(current.dx+by*5,-100,100); break;
            case 4: current.dy=limit(current.dy+by*5,-100,100); break;
            case 5: current.a=limit(current.a+by,1,255); break;
            case 6: current.b=limit(current.b+by,1,255); break;
            }
        }
    } else {
        if(o==opts+1 && (unsigned)o->value<sizeof guide_ids) current.guide=guide_ids[o->value];
        for(size_t i=0;i<sizeof bindings/sizeof *bindings;i++)
            if(o==bindings[i].row) *bindings[i].field=o->value;
    }
    sync_values();
    int changed=memcmp(&before,&current,sizeof before)!=0;
    if(changed && o!=presets) presets[RESULT].action_text="Edited";
    if(o==opts || o==opts+STATUS || changed) refresh();
}
__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api) {
    if(!api || api->abi_version<PILOT_ABI_VERSION || api->struct_size<sizeof *api) return PILOT_STATUS_INVALID_ARGUMENT;
    storage=api->file; canvas=pilot_shared_canvas();
    if(!grid_load(storage,&book)) book=grid_defaults();
    for(int i=0;i<3;i++) names[i]=book.presets[i].name;
    current=book.presets[0].grid; sync_values(); refresh();
    return pilot_ui_register_options("pilot_grid.so",opts,sizeof opts/sizeof *opts);
}
