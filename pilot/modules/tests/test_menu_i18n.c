#include <assert.h>
#include <stdio.h>
#include "pilot_ui.h"
#include "localization.h"
static PilotMenuLang g_menu_lang;
#include "pilot_ui_option_language.inc"
#include "../../tools/menu_i18n.inc"
int main(void) {
    static const char *const choices[]={"Original","FL2/FL3","Fujifilm","Leica"};
    PilotUiOption look={.kind=PILOT_UI_OPT_ENUM,.label="Creative Look",.choices=choices,.choice_count=4};
    PilotUiOption os={.kind=PILOT_UI_OPT_ACTION,.label="1080P超采"};
    for (int i=0;i<4;i++) {
        int zh=i%2;
        g_menu_lang=zh?PILOT_LANG_ZH:PILOT_LANG_EN;
        PilotOptionText t=fx30_option_text("pilot_looks.so",&look);
        assert(!strcmp(t.label,zh?"创意外观":"Creative Look"));
        assert(!strcmp(t.choices[2],zh?"富士":"Fujifilm"));
        assert(!strcmp(fx30_option_text("pilot_opengate.so",&os).label,zh?"1080P超采":"HD Oversampling"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","Check",zh),zh?"检查":"Check"));
        assert(!strcmp(fx30_menu_text("pilot_playback.so","Playback blocked",zh),zh?"回放已禁用":"Playback blocked"));
        assert(!strcmp(fx30_menu_text("other.so","Check",zh),"Check"));
        assert(!strcmp(fx30_menu_text("pilot_checks.so","42 C",zh),"42 C"));
        assert(look.choices==choices && !strcmp(look.label,"Creative Look"));
    }
    puts("OK: bilingual FX30 submenu labels, choices and status switches");
}
