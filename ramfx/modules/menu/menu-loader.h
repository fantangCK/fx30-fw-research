#ifndef RAMFX_MENU_LOADER_H
#define RAMFX_MENU_LOADER_H
#include "menu-runtime.h"
#include "menu-service.h"
const char *install(uintptr_t base, lookup_fn lookup, void *handle);
void *late_install_main(void *arg);
int start_late_install(uintptr_t base, lookup_fn lookup, void *handle);
#endif
