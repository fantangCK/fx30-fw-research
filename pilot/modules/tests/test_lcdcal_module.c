#include <assert.h>
#include <stdio.h>
#include "../lcdcal/pilot_lcdcal.c"
static int writes, corrupt, read_error, stale, busy, draws, destroyed, available=1;
static char disk[3][160];
static int slot(const char *path) {
    for(int i=0;i<3;i++) if(!strcmp(path,paths[i])) return i;
    assert(0); return -1;
}
static PilotStatus load(const PilotFileApi *fs,const char *name,void *buf,size_t cap,size_t *n) {
    (void)fs; char *p=disk[slot(name)];
    if(read_error) return PILOT_STATUS_IO;
    if(!*p) return PILOT_STATUS_NOT_FOUND;
    *n=strlen(p); assert(*n<=cap); memcpy(buf,p,*n); return PILOT_STATUS_OK;
}
static PilotStatus save(const PilotFileApi *fs,const char *name,const void *buf,size_t n) {
    (void)fs; char *p=disk[slot(name)]; assert(n<sizeof disk[0]); ++writes;
    memcpy(p,buf,n); p[n]=0; if(corrupt) p[0]='!'; return PILOT_STATUS_OK;
}
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *rows,size_t n) {
    assert(!strcmp(name,"pilot_lcdcal.so") && n==7 && rows==opts); return PILOT_STATUS_OK;
}
static PilotStatus create(uint64_t *h) { if(busy) return PILOT_STATUS_CONFLICT; *h=23; return PILOT_STATUS_OK; }
static PilotStatus destroy(uint64_t h) { assert(h==23); ++destroyed; return PILOT_STATUS_OK; }
static int split;
static FxCanvasRect submitted[CHART_MAX+EDIT_RECTS]; static size_t count;
PilotStatus pilot_fx30_canvas_rects_v1(uint64_t h,const FxCanvasRect *r,size_t n) {
    assert(h==23 && (n>0 && n<=CHART_MAX+EDIT_RECTS));
    if(stale) { stale=0; return PILOT_STATUS_NOT_FOUND; }
    ++draws; split=0; count=n; memcpy(submitted,r,n*sizeof *r);
    for(size_t i=1;i<n;i++) {
        assert(r[i].rgba[3]==255 && r[i].x+r[i].w<=640 && r[i].y+r[i].h<=480);
        if((n==49 || n==49+EDIT_RECTS) && i<=48 && i%2 && memcmp(r[i].rgba,r[i+1].rgba,4)) split++;
    }
    return PILOT_STATUS_OK;
}
const PilotSharedCanvas *pilot_shared_canvas_v1(void) {
    static const PilotSharedCanvas api={.create=create,.destroy=destroy}; return available?&api:NULL;
}
static void select_row(PilotUiOption *o,int n) { o->value=n; o->on_change(o,NULL); }
int main(void) {
    PilotFileApi file={.struct_size=sizeof file,.read_bytes=load,.write_bytes=save};
    PilotApi api={.struct_size=sizeof api,.abi_version=PILOT_ABI_VERSION,.file=&file};
    strcpy(disk[0],"{\"version\": 1, \"lcd\": [0, 0, 0, 0, 0, 0, 0, 0]}");
    strcpy(disk[2],"{\"version\":1,\"lcd\":[8,0,0,0,0,0,0,0]}");
    assert(pilot_module_init(NULL)==PILOT_STATUS_INVALID_ARGUMENT);
    assert(!pilot_module_init(&api) && !draws && !writes);
    const char *labels[]={"Profile","Live View Calibration","Photo Calibration","Reference Chart","Adjust Colors","Save Profile","More Options"};
    for(int i=0;i<7;i++) assert(!strcmp(opts[i].label,labels[i]));
    for(int i=1;i<=2;i++) {
        assert(opts[i].kind==PILOT_UI_OPT_SUBMENU && opts[i].sub_count);
        assert(!strcmp(opts[i].action_text,"Read only"));
        PilotUiOption *info=opts[i].sub_options;
        assert(opts[i].sub_count==5 && !info[0].on_change && info[1].on_change);
        assert(!strcmp(info[0].action_text,"Not supported"));
        select_row(info+1,1);
        assert(!strcmp(info[1].action_text,"No reader") && !draws && !writes);
    }
    assert(opts[3].sub_count==7 && opts[3].sub_options==chart);
    assert(opts[4].sub_count==8 && opts[4].sub_options==tuning);
    assert(opts[6].sub_count==7 && opts[6].sub_options==commands);
    for(int i=0;i<PARAMS;i++) assert(tuning[i].kind==PILOT_UI_OPT_ENUM && tuning[i].choice_count==15);
    select_row(tuning+BLUE,0); assert(!draws && !writes && profiles[0].edit[BLUE]==-7);
    select_row(commands+UNDO,1); assert(tuning[BLUE].value==7 && !writes);
    available=0; select_row(chart+VIEW,2); select_row(chart+SHOW,1); assert(!layer && !chart[SHOW].value);
    available=1; busy=1; select_row(chart+VIEW,2); select_row(chart+SHOW,1); assert(!layer && !chart[SHOW].value);
    busy=0; select_row(chart+VIEW,2); select_row(chart+SHOW,1); assert(draws==1 && !split);
    stale=1; select_row(tuning,14); assert(draws==2 && split && !writes);
    select_row(chart+VIEW,0); assert(!split);
    select_row(chart+VIEW,2); assert(split);
    for(int i=0;i<PARAMS;i++) { select_row(tuning+i,i); assert(tuning[i].value==i); }
    select_row(opts+SAVE,1); assert(writes==1 && !strcmp(opts[SAVE].action_text,"SD only"));
    select_row(commands+ZERO,1); assert(tuning[0].value==7 && !split && writes==1);
    select_row(commands+UNDO,1); assert(tuning[0].value==0 && tuning[7].value==7);
    select_row(opts,1); assert(tuning[0].value==7);
    select_row(tuning+RED,14); select_row(opts+SAVE,1); assert(writes==2 && disk[1][0]);
    select_row(opts,2); select_row(opts+SAVE,1); assert(writes==2); /* invalid file */
    select_row(commands+START,1);
    assert(!session.id && !strcmp(commands[START].action_text,"Invalid profile"));
    select_row(opts,0); read_error=1; select_row(opts+SAVE,1); assert(writes==2); read_error=0;
    strcpy(disk[0],disk[1]); select_row(opts+SAVE,1); assert(writes==2); /* external edit */
    select_row(commands+RELOAD,1); assert(tuning[RED].value==14);
    corrupt=1; select_row(tuning,10); select_row(opts+SAVE,1);
    assert(writes==3 && !strcmp(opts[SAVE].action_text,"Save failed"));
    select_row(commands+UNDO,1); assert(tuning[0].value==7);
    select_row(chart+SHOW,0); assert(!layer && destroyed && writes==3);
    select_row(opts,1); /* B: retain an unsaved edit on cancel, not just last saved */
    select_row(tuning,10);
    select_row(commands+START,1);
    uint64_t gen=pilot_fx30_lcd_edit_id_v1();
    assert(gen && opts[CHART].value==2 && layer);
    assert(!pilot_fx30_lcd_event_v1(gen+1,LCD_EDIT_CONFIRM,0) && writes==3);
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_NEXT,0));
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_STEP,17) && tuning[TINT].value==14);
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_STEP,-20) && tuning[TINT].value==0);
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_COMPARE_DOWN,0) && opts[CHART].value==1);
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_COMPARE_UP,0) && opts[CHART].value==2);
    for(int mode=0;mode<=3;mode++) {
        if(mode) select_row(chart+VIEW,mode-1);
        if(mode<=1) select_row(chart+SHOW,mode);
        assert(session.id==gen && opts[CHART].value==mode && tuning[TINT].value==0 && writes==3);
        assert(!!layer==!!mode);
    }
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_ZERO,0) && tuning[RED].value==7);
    select_row(commands+UNDO,1);
    assert(!pilot_fx30_lcd_edit_id_v1() && !layer && tuning[RED].value==14 && tuning[0].value==10 && writes==3);
    select_row(commands+START,1); assert(!pilot_fx30_lcd_event_v1(gen,LCD_EDIT_ZERO,0));
    gen=pilot_fx30_lcd_edit_id_v1();assert(gen);
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_PREV,0));
    assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_STEP,1) && tuning[BLUE].value==8);
    corrupt=0; assert(pilot_fx30_lcd_event_v1(gen,LCD_EDIT_CONFIRM,0));
    assert(writes==4 && !layer && profiles[1].saved[BLUE]==1 && !pilot_fx30_lcd_edit_id_v1());
    select_row(commands+START,1); select_row(tuning,0); select_row(opts,0);
    assert(!pilot_fx30_lcd_edit_id_v1() && !layer && profiles[1].edit[0]==3);
    select_row(opts,1); busy=1; select_row(commands+START,1);
    assert(!pilot_fx30_lcd_edit_id_v1() && !layer && writes==4);
    busy=0;select_row(commands+START,1); select_row(tuning,0); read_error=1;
    select_row(opts+SAVE,1); assert(pilot_fx30_lcd_edit_id_v1() && writes==4);
    read_error=0;select_row(commands+UNDO,1);assert(!layer && tuning[0].value==10);
    select_row(commands+UNDO,1);
    assert(!strcmp(commands[START].action_text,"Start"));
    select_row(commands+START,1); gen=session.id;
    busy=stale=1;
    assert(!pilot_fx30_lcd_event_v1(gen,LCD_EDIT_STEP,1));
    assert(!session.id && !layer && tuning[0].value==10 && writes==4);
    assert(!strcmp(opts[SAVE].action_text,"Save"));
    assert(!strcmp(commands[START].action_text,"Canvas busy"));
    busy=0; select_row(opts,2); select_row(commands+START,1);
    select_row(opts,1); assert(!strcmp(commands[START].action_text,"Start"));
    select_row(commands+START,1); int previous=tuning[TEMP].value;
    select_row(tuning+BLUE,14); assert(session.field==BLUE && profiles[1].edit[BLUE]==7);
    select_row(chart+VIEW,2); assert(split && session.id);
    select_row(commands+UNDO,1); assert(!session.id && !layer && profiles[1].edit[BLUE]==1);
    select_row(commands+START,1); busy=stale=1;
    select_row(tuning,1); assert(!session.id && !strcmp(commands[START].action_text,"Canvas busy"));
    assert(tuning[TEMP].value==previous && writes==4);
    busy=0; select_row(chart+VIEW,0); select_row(chart+GRAY_TEST,1);
    assert(count==17 && chart[SHOW].value && chart[TYPE].value==1);
    for(int i=0;i<16;i++) for(int c=0;c<3;c++) assert(submitted[i+1].rgba[c]==17*i);
    select_row(chart+RGB_TEST,1); assert(count==4 && chart[TYPE].value==2);
    for(int i=0;i<3;i++) for(int c=0;c<3;c++) assert(submitted[i+1].rgba[c]==(i==c?255:0));
    select_row(chart+SOLID,1); assert(count==2 && submitted[1].rgba[0]==0 && chart[TYPE].value==3);
    select_row(chart+VIEW,2); assert(count==3 && submitted[1].w*2==360);
    select_row(chart+6,1);
    assert(count==3 && submitted[1].w==320 && submitted[2].x==320 && submitted[2].h==480);
    for(int type=0;type<4;type++) {
        select_row(chart+TYPE,type);
        assert(submitted[0].w==640 && submitted[0].h==480);
        for(size_t i=1;i<count;i+=2) {
            assert(submitted[i].x+submitted[i].w==submitted[i+1].x);
            assert(submitted[i].w==submitted[i+1].w && submitted[i].y==submitted[i+1].y);
        }
    }
    select_row(commands+START,1); select_row(chart+6,0); select_row(commands+UNDO,1);
    assert(chart[6].value==1 && submitted[0].w==640);
    select_row(chart+TYPE,0); assert(count==49 && writes==4);
    select_row(tuning,11); select_row(commands+RELOAD,0);
    assert(layer && tuning[TEMP].value==11 && writes==4 && commands[RELOAD].kind==PILOT_UI_OPT_ENUM);
    select_row(commands+DEFAULTS,0); assert(layer && tuning[TEMP].value==11);
    select_row(commands+DEFAULTS,1); assert(!layer && !chart[6].value && tuning[TEMP].value==7 && writes==4);
    select_row(commands+UNDO,1); assert(tuning[TEMP].value==10);
    select_row(commands+COPY,3); assert(opts[SLOT].value==1 && writes==4); /* bad C */
    strcpy(disk[0],disk[1]); select_row(opts,0); select_row(commands+RELOAD,1);
    select_row(tuning,0); select_row(opts,1); select_row(commands+COPY,1);
    assert(opts[SLOT].value==1 && profiles[0].edit[TEMP]==-7); /* dirty A */
    select_row(opts,0); select_row(commands+UNDO,1); select_row(opts,1);
    select_row(tuning+BLUE,0); select_row(commands+COPY,1);
    assert(opts[SLOT].value==0 && profiles[0].edit[BLUE]==-7 && profiles[0].saved[BLUE]==1 && writes==4);
    select_row(commands+UNDO,1); assert(tuning[BLUE].value==8 && writes==4);
    puts("OK: seven rows, guarded live/photo pages, grayscale, RGB, solid, draft copy and defaults");
    puts("OK: direct LCD pickers, saved vs trial undo, preview modes preserve draft and lost Canvas rollback");
    puts("OK: LCDCal module, Canvas chart/compare, independent JSON presets and write guards");
}
