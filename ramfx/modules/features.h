#ifndef RAMFX_FEATURES_H
#define RAMFX_FEATURES_H
#include <stdint.h>
unsigned ramfx_fan_get(uintptr_t base);
const char *ramfx_fan_select(uintptr_t base, unsigned value);
const char *ramfx_fan_restore(uintptr_t base);
#ifdef RAMFX_DIAGNOSTICS
enum still_fan_op { STILL_READ, STILL_OFF, STILL_ON, STILL_RESET };
const char *ramfx_still_fan(uintptr_t base, enum still_fan_op op, int *level);
int ramfx_still_fan_pending(void);
#endif
uint32_t ramfx_still_format(uintptr_t base);
uint32_t ramfx_raw_available(uintptr_t base);
int ramfx_raw_selected(uintptr_t base, uint32_t value);
int ramfx_raw_select(uintptr_t base, uint32_t value);
uint32_t ramfx_burst_available(uintptr_t base);
int ramfx_burst_selected(uintptr_t base, uint32_t value);
int ramfx_burst_select(uintptr_t base, uint32_t value);
int ramfx_cl_current(void);
int ramfx_cl_select(int pack);
#ifdef RAMFX_LOOK_TONE
int ramfx_tone_transaction(void *, int,
    int (*)(void *, unsigned, unsigned char *, unsigned),
    int (*)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
#endif
#ifdef RAMFX_LOOK_CHECK
const char *ramfx_check_looks(void);
#endif
#if defined(RAMFX_CL_RB_TEST) || defined(RAMFX_DIAGNOSTICS)
const char *ramfx_cl_failure(void);
void ramfx_cl_reset_failure(void);
void ramfx_cl_mark_success(void);
#endif
int ramfx_cl_transaction(void *ctx, int pack, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                         int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
int ramfx_cl_reconcile(void *ctx, int (*read_window)(void *, unsigned, unsigned char *, unsigned),
                       int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
int ramfx_cl_sync(void);
int ramfx_og_active(void);
enum { RAMFX_OG_STOCK, RAMFX_OG_S4K, RAMFX_OG_HS_AP, RAMFX_OG_57K };
int ramfx_og_mode(void);
const char *ramfx_og_select_profile(uintptr_t base, unsigned mode);
const char *ramfx_og_select_current(uintptr_t base);
const char *ramfx_og_current_label(uintptr_t base);
int ramfx_hs_active(void);
const char *ramfx_hs_select(uintptr_t base, int enable);
int ramfx_og_region(void);
int ramfx_og_quality(int choice, int apply);
const char *ramfx_og_select(int enable);
int ramfx_os_state(void);
const char *ramfx_os_select(int enable);
const char *ramfx_os_select_current(uintptr_t base, int enable);
unsigned ramfx_quality_match(int og, int os, unsigned format, unsigned region, unsigned rate);
unsigned ramfx_quality_current(uintptr_t base);
const char *ramfx_quality_title(unsigned profile);
unsigned ramfx_quality_count(unsigned profile);
const char *ramfx_quality_label(unsigned profile, unsigned slot);
int ramfx_quality_selected(uintptr_t base, unsigned profile, unsigned slot);
const char *ramfx_quality_apply(uintptr_t base, unsigned profile, unsigned slot);
int ramfx_hs200m_sync(void);
int ramfx_hs200m_current(void);
const char *ramfx_hs_quality_420(uintptr_t base);
struct ramfx_record_state { unsigned region,format,rate; };
unsigned ramfx_record_resolution(unsigned format);
unsigned ramfx_record_equivalent(unsigned format,unsigned resolution);
unsigned ramfx_record_formats(unsigned resolution,unsigned *out);
unsigned ramfx_record_rates(unsigned format,unsigned region,unsigned *out);
int ramfx_record_rate_ok(unsigned format,unsigned region,unsigned rate);
int ramfx_record_read(uintptr_t base,struct ramfx_record_state *out);
const char *ramfx_record_resolution_label(unsigned resolution);
const char *ramfx_record_format_label(unsigned format);
const char *ramfx_record_rate_label(unsigned rate);
const char *ramfx_record_apply(uintptr_t base,const struct ramfx_record_state *start,unsigned format,unsigned rate);
const char *ramfx_adc14_select(unsigned mode);
const char *ramfx_adc14_status(void);
int ramfx_adc14_force(unsigned mode);
int ramfx_adc14_change(unsigned mode);
#endif
