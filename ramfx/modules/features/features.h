#ifndef RAMFX_FEATURES_H
#define RAMFX_FEATURES_H
#include <stdint.h>
uint32_t ramfx_raw_available(uintptr_t base);
int ramfx_raw_selected(uintptr_t base, uint32_t value);
int ramfx_raw_select(uintptr_t base, uint32_t value);
uint32_t ramfx_burst_available(uintptr_t base);
int ramfx_burst_selected(uintptr_t base, uint32_t value);
int ramfx_burst_select(uintptr_t base, uint32_t value);
int ramfx_cl_current(void);
void ramfx_cl_select(int pack);
int ramfx_og_active(void);
int ramfx_og_region(void);
int ramfx_og_quality(int choice, int apply);
const char *ramfx_og_select(int enable);
int ramfx_os_state(void);
const char *ramfx_os_select(int enable);
#endif
