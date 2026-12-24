#ifndef RAMFX_MENU_RECORDING_H
#define RAMFX_MENU_RECORDING_H
#include "menu-runtime.h"
void record_notice(unsigned slot, const char *reason);
void finish_action(void *ctrl, unsigned slot, const char *reason);
void record_commit(void *ctrl, unsigned slot, unsigned format, unsigned rate);
void record_choose_format(void *ctrl, const struct level_frame *caller, unsigned format);
const char *reset_look(void);
const char *restore_video(void);
const char *prepare_pair(int is57);
const char *select_pair(int is57);
#ifdef RAMFX_OG_PROXY_EXPERIMENT
const char *ramfx_proxy_hd_set(int apply);
int ramfx_proxy_hd_state(uintptr_t base);
const char *ramfx_proxy_hd_check(uintptr_t base);
const char *ramfx_proxy_hd_sync(int report, int *applied);
#endif
#endif
