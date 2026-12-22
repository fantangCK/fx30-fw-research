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
    assert(level_count[LV_OG] == 3);
    assert(level_rows[LV_OG][1].value == 1);
    assert(level_rows[LV_OG][2].action == ACT_OG_MODE);
    assert(level_rows[LV_OG][2].value == 2);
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
    unsigned count = 0;
    for (unsigned region=0; region<2; region++)
        for (unsigned format=6; format<=11; format++)
            for (unsigned rate=0; rate<=7; rate++) {
                struct ramfx_record_state v = {region,format,rate};
                if (supports_og57(&v)) {
                    assert(region==1 && format==7 && rate==3);
                    count++;
                }
            }
    assert(count == 1);
    puts("PASS OG slots and 96 recording combinations");
}
