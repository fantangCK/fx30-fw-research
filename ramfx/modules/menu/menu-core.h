#ifndef RAMFX_MENU_CORE_H
#define RAMFX_MENU_CORE_H

#include "menu-types.h"

/* Exported interposition entry point. The implementation is intentionally
 * isolated in menu-core.c; native-menu.c is only the legacy source marker. */
void *dlsym(void *handle, const char *name);

#endif
