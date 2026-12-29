// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <stdint.h>
/* UI thread only. The host must validate focus before dispatch. These are
 * semantic actions, not Sony key codes. Never start editing on a stray key. */
enum LcdEditAction {
    LCD_EDIT_PREV=1, LCD_EDIT_NEXT, LCD_EDIT_STEP, LCD_EDIT_COMPARE_DOWN,
    LCD_EDIT_COMPARE_UP, LCD_EDIT_ZERO, LCD_EDIT_CANCEL, LCD_EDIT_CONFIRM
};
uint64_t pilot_fx30_lcd_edit_id_v1(void);
int pilot_fx30_lcd_event_v1(uint64_t id,int action,int delta);
