#ifndef RAMFX_STILL_ABI_H
#define RAMFX_STILL_ABI_H
#include <stdint.h>
typedef uint32_t *(*id_fn)(void);
typedef uint32_t (*get_fn)(void);
typedef void (*set_fn)(uint32_t);
static inline int still_mode(uintptr_t base)
{
    return *((id_fn)(base + 0x293c9e4))() == 0;
}
#endif
