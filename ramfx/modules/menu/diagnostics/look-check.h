#ifndef RAMFX_LOOK_CHECK_H
#define RAMFX_LOOK_CHECK_H
extern char look_check_text[32];
int check_look_tables(void *ctx, int (*read_line)(void *, unsigned, void *, unsigned));
#endif
