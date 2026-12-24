#ifndef RAMFX_LOOK_ENGINE_H
#define RAMFX_LOOK_ENGINE_H
int ramfx_tone_transaction(void *ctx, int pack,
    int (*read)(void *, unsigned, unsigned char *, unsigned),
    int (*replace)(void *, unsigned, const unsigned char *, const unsigned char *, unsigned));
#endif
