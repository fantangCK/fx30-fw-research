#ifndef RAMFX_MENU_TYPES_H
#define RAMFX_MENU_TYPES_H

#include <stdint.h>
#include "../features.h"

/* ABI callback types shared by the native menu translation units. */
typedef void *(*lookup_fn)(void *, const char *);
typedef void (*text_rid_fn)(void *, uint32_t);
typedef void (*text_cstr_fn)(void *, const char *);
typedef void *(*ctrl_fn)(void *, void *, void *, void *, uint32_t);
typedef void *(*view_fn)(void *, void *, void *, uint32_t, uint32_t);
typedef uint32_t (*event_fn)(void *, void *);
typedef void (*leave_fn)(void *, void *);
typedef uint32_t *(*id_fn)(void);
typedef void (*focus_fn)(void *, uint32_t);
typedef void (*close_fn)(void *, void *);
typedef void (*refresh_fn)(void *, uint32_t);
typedef const void *(*setting_fn)(void *, uint32_t);

struct rowdef {
    const char *label;
    uint8_t action, value, avail;
};

struct level_frame {
    int level;
    uint32_t slot;
    unsigned count, format, items[6];
};

#endif