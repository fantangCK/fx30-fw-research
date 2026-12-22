/* gcc -Os -ffunction-sections -fdata-sections -Wl,--gc-sections test-og57-menu.c */
#define dlsym unused_menu_dlsym
#define RAMFX_SUBMENU
#define RAMFX_HD_OS
#define RAMFX_QEMU_PLAYBACK
#define RAMFX_CL_LMAT
#include "../modules/menu/native-menu.c"
#include <assert.h>
int main(void)
{
    assert(level_rows[LV_REC_RES][3].action == ACT_REC_PICK);
    assert(level_count[LV_OG] == 4);
    assert(!strcmp(level_rows[LV_OG][1].label,"4K OG+PB"));
    assert(!strcmp(level_rows[LV_OG][2].label,"5.7K OG Beta"));
#ifdef RAMFX_DIAGNOSTICS
    assert(level_count[LV_VERSION]==3 && level_count[LV_DIAG]==6);
#else
    assert(level_count[LV_VERSION]==2 && !level_count[LV_DIAG]);
#endif
#ifdef RAMFX_PB_EXACT
    for (int pb=-1; pb<=1; ++pb) {
        playback_state=pb;
        assert(playback_matches(0)==(pb==1));
        assert(playback_matches(1)==(pb<=0));
        playback_uncertain=1;
        assert(!playback_matches(0) && !playback_matches(1));
        playback_uncertain=0;
    }
#endif

    assert(level_rows[LV_OG][1].value == 1);
    assert(level_rows[LV_OG][2].action == ACT_OG_MODE);
    assert(level_rows[LV_OG][2].value == 2);
    assert(level_count[LV_CAT]==6 && level_count[LV_REC]==5);
    assert(level_rows[LV_RESET][0].action==ACT_CANCEL);
    assert(level_rows[LV_RESET][1].action==ACT_RESET);
    assert(level_rows[LV_VERSION][0].value == LV_FAN);
    assert(level_count[LV_FAN] == 4 && level_count[LV_FAN_CONFIRM] == 2);
    for (unsigned i=0; i<3; ++i) {
        assert(level_rows[LV_FAN][i].action == ACT_FAN);
        assert(level_rows[LV_FAN][i].value == i);
    }
    assert(level_rows[LV_FAN][3].action == ACT_OPEN);
    assert(level_rows[LV_FAN][3].value == LV_FAN_CONFIRM);
    assert(level_rows[LV_FAN_CONFIRM][0].action == ACT_CANCEL);
    assert(level_rows[LV_FAN_CONFIRM][1].action == ACT_FAN);
    assert(level_rows[LV_FAN_CONFIRM][1].value == 3);
    assert(mode_slot(RAMFX_OG_57K,1)==-1);
    assert(mode_block(1,0,0,NULL));
    for (unsigned level=0; level<LEVEL_COUNT; ++level) {
        assert(level_count[level] <= SLOT_COUNT);
        for (unsigned row=0; row<level_count[level]; ++row) {
            const char *label=level_rows[level][row].label;
            unsigned spaces=0;
            for (; *label; ++label) spaces+=*label==' ';
            assert(spaces<=2);
        }
    }
    unsigned count = 0;
    for (unsigned region=0; region<2; region++)
        for (unsigned format=6; format<=11; format++)
            for (unsigned rate=0; rate<=7; rate++) {
                struct ramfx_record_state v = {region,format,rate};
                int allowed4=region==1 && format==7 && rate==3;
#ifdef RAMFX_PB_TEST2
                allowed4 |= region==1 && format==7 && rate==1;
#endif
                assert(!mode_block(1,0,0,&v)==allowed4);
                assert(playback_record_ok(&v,0)==allowed4);
                assert(playback_record_ok(&v,1)==supports_og57(&v));
                assert(!mode_block(2,0,0,&v)==(region==1 && format==7 && rate==3));
                assert(!mode_block(3,0,0,&v)==(format==8 && rate==region));
                assert(mode_block(3,RAMFX_OG_S4K,0,&v));
                assert(mode_block(2,0,1,&v));
                if (supports_og57(&v)) {
                    assert(region==1 && format==7 && rate==3);
                    count++;
                }
            }
    assert(count == 1);
    puts("PASS OG slots and 96 recording combinations");
}

