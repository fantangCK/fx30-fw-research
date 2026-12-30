/* Load the actual LCDCal DSO against the production 8-bit Canvas path.
 * Only the widget and module registration are simulated. */
#define _GNU_SOURCE
#define main old_menu_opd_main
/* The harness and dlopened module each declare the same SDK marker. */
#define pilot_module_model_fx30 canvas_fixture_model
#include "test_menu_opd.c"
#undef pilot_module_model_fx30
#undef main
#include "../pilot_canvas/rects.h"
#include "../lcdcal/reference.h"
static PilotUiOption *lcd_rows;
PilotStatus pilot_ui_register_options_v1(const char *name,PilotUiOption *o,size_t n)
{
#ifdef PILOT_LCDCAL_EMBED
    assert(!strcmp(name,"pilot_canvas.so") && n==7);
#else
    assert(!strcmp(name,"pilot_lcdcal.so") && n==7);
#endif
    lcd_rows=o;
    return PILOT_STATUS_OK;
}
static void choose_lcd(PilotUiOption *o,int value)
{
    o->value=value;
    o->on_change(o,NULL);
}
static PilotStatus missing(const PilotFileApi *file,const char *path,void *buf,size_t cap,size_t *n)
{
    (void)file;(void)path;(void)buf;(void)cap;*n=0;return PILOT_STATUS_NOT_FOUND;
}
int main(int argc,char **argv)
{
    PilotFileApi file={.struct_size=sizeof file,.read_bytes=missing};
    PilotApi api={.abi_version=PILOT_ABI_VERSION,.struct_size=sizeof api,.file=&file};
    assert(!pilot_module_init(&api));
#ifdef PILOT_LCDCAL_EMBED
    (void)argv; assert(argc==1);
#else
    assert(argc==2);
    void *mod=dlopen(argv[1],RTLD_NOW|RTLD_GLOBAL); assert(mod);
    PilotStatus (*start)(const PilotApi *)=dlsym(mod,"pilot_module_init");
    assert(start && !start(&api));
#endif
    assert(lcd_rows && !pilot_canvas_is_active_v1());
    g_lv_ui_available=1;
    PilotUiOption *chart=lcd_rows[3].sub_options;
    choose_lcd(chart+2,0); choose_lcd(chart,1);
    PilotUiOption *status=lcd_rows[6].sub_options+6;
    choose_lcd(status,1); assert(!strcmp(status->action_text,"Chart queued"));
    int lcd=0;
    assert(!pilot_canvas_attach_v2(&lcd,0));
    assert(visible && shown==25);
    choose_lcd(status,1); assert(!strcmp(status->action_text,"Sprite drawn"));
    CanvasSlot *slot=slots+1;
    for(int i=0;i<24;i++) assert(!memcmp(slot->current.rect[i+1].rgba,patches[i],4));
    FxCanvasRects submit=dlsym(RTLD_DEFAULT,FX_CANVAS_RECTS_SYMBOL); assert(submit);
    FxCanvasRect bad={639,0,2,2,{0,0,0,255}};
    uint64_t seq=slot->next.seq;
    assert(submit(slot->layer,&bad,1) && submit(slot->layer,&bad,FX_OPD_CAP+1));
    assert(slot->next.seq==seq);
    bad.x=0; assert(submit(0,&bad,1));
    choose_lcd(lcd_rows[4].sub_options,14);
    choose_lcd(chart+2,2);
    choose_lcd(status,1); assert(!strcmp(status->action_text,"Chart queued"));
    assert(!pilot_canvas_attach_v2(&lcd,0));
    assert(visible && shown==49);
    for(int i=0;i<24;i++) assert(!memcmp(slot->current.rect[1+2*i].rgba,patches[i],4));
    assert(memcmp(slot->current.rect[2].rgba,patches[0],4));
    PilotUiOption *actions=lcd_rows[6].sub_options;
    assert(lcd_rows[6].sub_count==7);
    choose_lcd(actions,1); pilot_canvas_attach_v2(&lcd,0);
    assert(visible && shown==50 && memcmp(slot->current.rect[1].rgba,patches[0],4));
    assert(slot->current.rect[28].x==175); /* +7 */
    /* MENU loses the presenter. The new LCD must resume the same editor. */
    uint64_t lease=slot->layer;
    int old_binds=binds;
    set_parent(instance,NULL); fx_canvas_frame(get_ws());
    pilot_canvas_attach_v2(&lcd,1); assert(binds==old_binds);
    choose_lcd(status,1); assert(!strcmp(status->action_text,"Chart queued"));
    pilot_canvas_attach_v2(&lcd,0);
    assert(visible && shown==50 && slot->layer==lease && binds==old_binds+1);
    assert(slot->current.rect[28].x==175 && memcmp(slot->current.rect[1].rgba,patches[0],4));
    assert(!dlsym(RTLD_DEFAULT,"pilot_fx30_lcd_nudge_v1"));
    choose_lcd(lcd_rows[4].sub_options,13);
    pilot_canvas_attach_v2(&lcd,0); assert(slot->current.rect[28].x==173);
    choose_lcd(chart+2,0); pilot_canvas_attach_v2(&lcd,0);
    for(int i=0;i<24;i++) assert(!memcmp(slot->current.rect[i+1].rgba,patches[i],4));
    choose_lcd(chart+2,2); pilot_canvas_attach_v2(&lcd,0);
    assert(shown==74 && memcmp(slot->current.rect[2].rgba,patches[0],4));
    choose_lcd(chart+2,1); choose_lcd(actions+2,1); pilot_canvas_attach_v2(&lcd,0);
    assert(slot->current.rect[28].x==161); /* neutral */
    choose_lcd(actions+1,1); pilot_canvas_attach_v2(&lcd,0);
    assert(shown==49 && memcmp(slot->current.rect[2].rgba,patches[0],4));
    choose_lcd(chart+6,1); choose_lcd(chart+5,0); pilot_canvas_attach_v2(&lcd,0);
    assert(shown==3 && slot->current.rect[2].x==320 && slot->current.rect[2].h==480);
    choose_lcd(status,1); assert(!strcmp(status->action_text,"Sprite drawn"));
    choose_lcd(chart,0); fx_canvas_frame(get_ws());
    assert(!visible && !pilot_canvas_is_active_v1());
#ifndef PILOT_LCDCAL_EMBED
    assert(!dlclose(mod));
#endif
    puts("OK: LCDCal DSO -> shared Canvas -> 8-bit original and split chart -> release");
}
