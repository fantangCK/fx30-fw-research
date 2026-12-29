#include <assert.h>
#include "../grid/pilot_grid.c"
static int draws,released,writes,fail,stale;
static Rect expected={0,60,640,360};
static GridBook disk;
static PilotStatus read_file(const PilotFileApi *fs,const char *name,void *buf,size_t cap,size_t *n) {
    assert(fs && !strcmp(name,"grid.bin") && cap>=sizeof disk);
    memcpy(buf,&disk,sizeof disk); *n=sizeof disk;
    return fail?PILOT_STATUS_SYSTEM:PILOT_STATUS_OK;
}
static PilotStatus write_file(const PilotFileApi *fs,const char *name,const void *buf,size_t n) {
    assert(fs && !strcmp(name,"grid.bin") && n==sizeof disk);
    memcpy(&disk,buf,n); ++writes; return PILOT_STATUS_OK;
}
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *rows,size_t n) {
    assert(!strcmp(name,"pilot_grid.so") && n==6 && rows==opts);
    return PILOT_STATUS_OK;
}
static PilotStatus create(uint64_t *out) { *out=123; return PILOT_STATUS_OK; }
static PilotStatus destroy(uint64_t h) { assert(h==123); ++released; return PILOT_STATUS_OK; }
static PilotStatus draw(uint64_t h,const PilotCanvasLayerFrame *f,PilotCanvasLayerDrawFn fn,void *user) {
    static uint16_t p[640*480];
    assert(h==123 && f->x==(int)expected.x && f->y==(int)expected.y && f->width==expected.w && f->height==expected.h);
    if(stale) { stale=0; return PILOT_STATUS_NOT_FOUND; }
    memset(p,0,sizeof p); fn(p,f->width,f->height,user); ++draws;
    if(current.guide==2 && !current.primary) assert(p[expected.w*382/1000]);
    return PILOT_STATUS_OK;
}
const PilotSharedCanvas *pilot_shared_canvas_v1(void) {
    static const PilotSharedCanvas api={.create=create,.destroy=destroy,.draw=draw}; return &api;
}
static void choose(PilotUiOption *o,int value) { o->value=value; o->on_change(o,NULL); }
int main(void) {
    static const PilotFileApi file={.struct_size=sizeof file,.read_bytes=read_file,.write_bytes=write_file};
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api,.file=&file};
    assert(!pilot_module_init(&api) && current.guide==2 && !writes);
    for(size_t i=0;i<sizeof opts/sizeof *opts;i++)
        assert(strcmp(opts[i].label,"Safe Area") && strcmp(opts[i].label,"Center Mark"));
    assert(opts[0].kind==PILOT_UI_OPT_ENUM && opts[0].choice_count==4 && !draws);
    for(int i=2;i<=4;i++) assert(opts[i].kind==PILOT_UI_OPT_SUBMENU && opts[i].sub_count<=7);
    choose(opts,1); assert(draws==1 && grid_layer && !strcmp(opts[STATUS].action_text,"LCD 16:9"));
    expected=(Rect){0,27,640,426}; choose(opts,2); assert(draws==2);
    expected=(Rect){0,0,640,480}; choose(opts,3); assert(draws==3);
    stale=1; choose(opts+STATUS,1); assert(draws==4 && grid_layer);
    choose(opts,0); assert(!grid_layer);
    Rect v={0,60,640,360}; expected=v;
    pilot_grid_view_v1(v,2,0); assert(opts[0].choice_count==5);
    choose(opts,4); pilot_grid_view_v1(v,2,0); assert(draws==5);
    pilot_grid_view_v1(v,1,1); assert(grid_layer);
    pilot_grid_view_v1(v,2,1); assert(!grid_layer && !strcmp(opts[STATUS].action_text,"Paused"));
    pilot_grid_view_v1(v,2,0); assert(draws==6 && grid_layer);
    pilot_grid_view_v1((Rect){0},3,0); assert(!grid_layer && !strcmp(opts[STATUS].action_text,"No image viewport"));
    choose(opts,1); assert(grid_layer && opts[0].choice_count==4);
    choose(opts+1,0); assert(!grid_layer && !strcmp(opts[STATUS].action_text,"Select guide or frame"));
    choose(opts+1,5); assert(current.guide==8 && !writes);
    choose(presets+EDIT,1); assert(writes==1 && grid_book_valid(&disk));
    choose(presets,1); assert(current.guide==2);
    choose(presets,0); assert(current.guide==8);
    fail=1; choose(presets+EDIT,2); choose(presets+EDIT,1);
    assert(!strcmp(presets[RESULT].action_text,"Save failed") && book.presets[0].grid.guide==8);
    assert(opts[1].choice_count==10);
    for(size_t i=0;i<opts[1].choice_count;i++) {
        choose(opts+1,i); assert(current.guide!=1 && current.guide!=3 && current.guide!=6);
    }
    book.presets[2].grid.guide=3; book.presets[2].grid.safe=2; book.presets[2].grid.center=1;
    choose(presets,2);
    assert(current.guide==3 && opts[1].value==10 && opts[1].choice_count==11);
    choose(frames,4); assert(current.primary==4 && current.guide==3);
    choose(opts+1,1); assert(current.guide==2 && opts[1].choice_count==10);
    choose(frames+2,2); assert(current.mask==2 && current.safe==2 && current.center==1);
    choose(style,2); assert(current.color==2);
    choose(presets+PARAMETER,3); choose(presets+ADJUST,2);
    assert(current.dx==5 && !strcmp(presets[VALUE].action_text,"5"));
    choose(opts,0); assert(!grid_layer && released>0);
    puts("OK: Grid one-screen menu, manual LCD guides, verified viewport, rebind and G1 presets");
}
