#ifndef RAMFX_CL_H
#define RAMFX_CL_H
int ramfx_cl_current(void);
int ramfx_cl_transaction(void *ctx, int pack, int (*read_window)(void *, unsigned, unsigned char *, unsigned), int (*replace_window)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
int ramfx_cl_reconcile(void *ctx, int (*read_window)(void *, unsigned, unsigned char *, unsigned), int (*replace_window)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
const char *ramfx_cl_failure(void);
void ramfx_cl_mark_success(void);
void ramfx_cl_reset_failure(void);
#endif
