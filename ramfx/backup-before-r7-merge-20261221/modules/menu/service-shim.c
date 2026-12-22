/* QEMU-only service lifecycle shim.
 *
 * The real service channel writes the menu library as /tmp/jiritsu/libJit.so,
 * dlopen()s it once inside im.elf and then dlclose()s libJiritsu's handle.
 * This preload helper reproduces that load/close lifecycle inside QEMU so the
 * service build's constructor and self-pinning can be tested without USB. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#if defined(__GLIBC__) && defined(__aarch64__)
__asm__(".symver pthread_create,pthread_create@GLIBC_2.17");
__asm__(".symver pthread_detach,pthread_detach@GLIBC_2.17");
#endif

extern char *program_invocation_short_name;

#ifndef RAMFX_SERVICE_SHIM_SECONDS
#define RAMFX_SERVICE_SHIM_SECONDS 20
#endif

static void *service_shim_main(void *arg)
{
    (void)arg;
    sleep(RAMFX_SERVICE_SHIM_SECONDS);
    fprintf(stderr, "FX30_RAMFX_SERVICE_SHIM LOAD seconds=%d\n", RAMFX_SERVICE_SHIM_SECONDS);
    void *handle = dlopen("/simulation/ramfx-service.so", RTLD_LAZY | RTLD_LOCAL);
    if (!handle) {
        fprintf(stderr, "FX30_RAMFX_SERVICE_SHIM ERROR %s\n", dlerror());
        return NULL;
    }
    dlclose(handle);
    fprintf(stderr, "FX30_RAMFX_SERVICE_SHIM OUTER_CLOSED\n");
    return NULL;
}

__attribute__((constructor)) static void service_shim_constructor(void)
{
    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf"))
        return;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, service_shim_main, NULL);
    if (!rc)
        rc = pthread_detach(thread);
    fprintf(stderr, "FX30_RAMFX_SERVICE_SHIM %s rc=%d\n", rc ? "START_FAILED" : "ARMED", rc);
}
