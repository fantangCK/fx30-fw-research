#ifndef RAMFX_MENU_RUNTIME_H
#define RAMFX_MENU_RUNTIME_H

#include "menu-types.h"
#include "menu-layout.h"
#include "menu-log.h"

#define LABEL_RID 0x02fffd00u
#define EMPTY_RID 0x02fffd01u
#define ACTION_RID 0x02fffd02u
#define PREVIEW_GID 0x4b7u
#define LIST_SCREEN 0x276u
#define SCREEN_NONE 0x407u
#define FIRST_GID 0x1fcu
#define STATE_COUNT 0x4b8u

extern text_rid_fn original_rid;
extern text_cstr_fn original_cstr;
extern ctrl_fn original_ctrl;
extern view_fn original_view;
extern event_fn original_confirm, original_shortcut, original_shortcut2, original_event;
extern leave_fn original_leave;
extern refresh_fn original_refresh;
extern setting_fn original_setting;
extern id_fn group_id, list_row_id, confirm_row_id;
extern focus_fn original_focus;
extern void *list_owner;
extern int list_closing;
extern void *view_owner;
extern uintptr_t app_base;
extern char action_text[SLOT_COUNT][32];
extern int cur_level;
extern unsigned quality_profile;
extern unsigned rec_items[SLOT_COUNT], rec_count, rec_next_format;
extern unsigned selected_slot, depth;
extern int playback_state, playback_uncertain;
extern struct ramfx_record_state rec_start;
extern const uint32_t stock_rids[9];
extern _Alignas(8) unsigned char descriptor[0x50 + SLOT_COUNT * 0x10];
extern _Alignas(8) unsigned char action_rows[SLOT_COUNT][0xa0];
extern _Alignas(8) unsigned char paint_rows[SLOT_COUNT][0xa0];
extern uintptr_t list_vtable[0xb8 / sizeof(uintptr_t)];
extern uintptr_t view_vtable[9];
extern uintptr_t settings_vtable[0x930 / sizeof(uintptr_t)];
extern _Alignas(8) unsigned char pages[0x407 * 0x58];
extern const uintptr_t slot_visibility[SLOT_COUNT];
extern struct level_frame history[LEVEL_COUNT];
extern char last_error[32];
extern char check_result[32];
extern unsigned look_names, look_help;

unsigned rows_at(int level);
int our_group(void);
void focus_row(void *ctrl, uint32_t slot);
void force_repaint(void);
int playback_matches(int is57);
int playback_record_ok(const struct ramfx_record_state *v, int is57);
int mode_slot(int og, int os);
void write_slot(uint32_t slot);
void restore_level(void *ctrl, const char *why);
void open_level(void *ctrl, const struct level_frame *caller, int level, const char *why);
struct level_frame capture_level(uint32_t slot);
int sync_raw_adc(int loading);
void ramfx_start_raw_adc_watchdog(void);
const char *set_og_playback(int enabled);
const char *mode_block(unsigned slot, int og, int os, const struct ramfx_record_state *v);
const void *presentation_setting(void *model, uint32_t gid);
void refresh_list(void *view, uint32_t flags);
void list_leave(void *ctrl, void *event);
void *list_ctrl(void *buf, void *a, void *b, void *c, uint32_t flags);
void *list_view(void *buf, void *a, void *b, uint32_t pool, uint32_t screen);
uint32_t shortcut(void *ctrl, void *event);
uint32_t shortcut2(void *ctrl, void *event);
uint32_t event_diag(void *ctrl, void *event);
void set_text(void *sprite, uint32_t rid);

#endif
