#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <link.h>
extern char *program_invocation_short_name;
#include "../features.h"
#include "menu-loader.h"
extern int ramfx_og4_init(uintptr_t base);
#define RAMFX_SERVICE_RESULT "/tmp_wbshd/readcheck_result.txt"
#define APPFW_INIT_OFFSET 0x16ef760u
#ifdef RAMFX_SERVICE
#include "menu-service.h"
#include <fcntl.h>
#include <unistd.h>
#include "menu-runtime.h"
#include <stddef.h>
#include <string.h>
/* service and appFw mapping helpers; included by native-menu.c to preserve the current ABI build. */
static void *service_pin_handle;
static void *service_nodelete_handle;

static int path_is_appfw(const char *path)
{
    size_t n = path ? strlen(path) : 0;
    return n >= 8 && strcmp(path + n - 8, "appFw.so") == 0;
}

static char *skip_spaces(char *p)
{
    while (*p == ' ')
        p++;
    return p;
}

static char *skip_token(char *p)
{
    while (*p && *p != ' ' && *p != '\n')
        p++;
    return p;
}

static unsigned long long service_hexnum(const char **pp)
{
    unsigned long long value = 0;
    const char *p = *pp;
    for (;;) {
        unsigned digit;
        if (*p >= '0' && *p <= '9')
            digit = (unsigned)(*p - '0');
        else if ((*p | 0x20) >= 'a' && (*p | 0x20) <= 'f')
            digit = (unsigned)((*p | 0x20) - 'a') + 10;
        else
            break;
        value = (value << 4) | digit;
        p++;
    }
    *pp = p;
    return value;
}

static int parse_maps_line(char *line, unsigned long long *start,
                           unsigned long long *end, unsigned long long *offset,
                           char *path, size_t path_size)
{
    const char *p = line;
    *start = service_hexnum(&p);
    if (*p != '-')
        return 0;
    p++;
    *end = service_hexnum(&p);
    p = skip_spaces((char *)p);
    p = skip_spaces(skip_token((char *)p));          /* permissions */
    *offset = service_hexnum(&p);
    p = skip_spaces((char *)p);
    p = skip_spaces(skip_token((char *)p));          /* device */
    p = skip_spaces(skip_token((char *)p));          /* inode */
    if (!*p || *p == '\n')
        return 0;
    size_t n = strcspn(p, "\n");
    if (!n || n >= path_size)
        return 0;
    memcpy(path, p, n);
    path[n] = 0;
    return 1;
}

static int find_appfw_mapping(uintptr_t *base_out, char *path_out, size_t path_size)
{
    FILE *maps = fopen("/proc/self/maps", "r");
    if (!maps)
        return 0;
    char line[1024];
    int found = 0;
    while (!found && fgets(line, sizeof(line), maps)) {
        unsigned long long start = 0, end = 0, offset = 0;
        char path[512] = {0};
        if (parse_maps_line(line, &start, &end, &offset, path, sizeof(path)) &&
            offset == 0 && end > start && path_is_appfw(path)) {
            *base_out = (uintptr_t)start;
            snprintf(path_out, path_size, "%s", path);
            found = 1;
        }
    }
    fclose(maps);
    return found;
}

/* One exclusive RAM result. A partial record must never pass as complete.
 * Later fields override early ones in the loader's last-key-wins parser. */
static int result_fd=-1;
static void checkpoint(const char *msg){
    if(result_fd<0)return;
    size_t left=strlen(msg);
    while(left){
        ssize_t n=write(result_fd,msg,left);
        if(n<=0)return;
        left-=(size_t)n;
        msg+=n;
    }
}

static void write_service_result(const char *outcome, const char *reason,
                                 uintptr_t base, const char *appfw_path,
                                 const char *self_path, const char *pin_state,
                                 int puremem_rc)
{
    const char *process = program_invocation_short_name ? program_invocation_short_name : "unknown";
    char report[2048];
    int len = snprintf(report, sizeof(report),
        "euid %u\n"
        "pid %d\n"
        "process %s\n"
        "self %s\n"
        "appfw %s\n"
        "appfw_base 0x%llx\n"
        "pin %s\n"
        "install %s\n"
        "reason %s\n"
        "puremem %d\n"
        "== done\n",
        (unsigned)geteuid(), (int)getpid(), process,
        self_path ? self_path : "-", appfw_path ? appfw_path : "-",
        (unsigned long long)base, pin_state ? pin_state : "none",
        outcome, reason ? reason : "none", puremem_rc);
    if (len < 0)
        return;
    if ((size_t)len >= sizeof(report))
        len = (int)sizeof(report) - 1;
    int fd = result_fd;
    if (fd >= 0) {
        int done = 0;
        while (done < len) {
            ssize_t n = write(fd, report + done, (size_t)(len - done));
            if (n <= 0)
                break;
            done += (int)n;
        }
        close(fd);
        result_fd=-1;
    }
    MENU_LOG("FX30_RAMFX_SERVICE install=%s reason=%s pin=%s result=%s\n",
            outcome, reason ? reason : "none", pin_state ? pin_state : "none",
            fd >= 0 ? "written" : "not-written");
}

__attribute__((constructor)) void ramfx_service_constructor(void)
{
    result_fd=open(RAMFX_SERVICE_RESULT,O_WRONLY|O_CREAT|O_EXCL,0600);
    if(result_fd<0)return;
    checkpoint("ramfxmenu 1 for ILME-FX30 6.01\ninstall INCOMPLETE\nreason constructor\n");

    uintptr_t base = 0;
    char appfw_path[512] = {0};
    const char *self_path = NULL;
    const char *pin_state = "none";
    int puremem_rc = -999;

    if (!program_invocation_short_name || strcmp(program_invocation_short_name, "im.elf")) {
        write_service_result("REJECTED", "not_imelf", 0, NULL, NULL, pin_state, puremem_rc);
        return;
    }
    checkpoint("reason mapping\n");
    if (!find_appfw_mapping(&base, appfw_path, sizeof(appfw_path))) {
        write_service_result("REJECTED", "appfw_not_mapped", 0, NULL, NULL, pin_state, puremem_rc);
        return;
    }

    checkpoint("reason app_handle\n");
    void *app_handle = dlopen(appfw_path, RTLD_LAZY | RTLD_LOCAL | RTLD_NOLOAD);
    /* Application_System_Init is only the startup-time trigger in the preload
     * design.  In service mode the event has already passed, so the pinned
     * file offset is the anchor; resolving the name is actively wrong here
     * because another preloaded object can provide an earlier interposing
     * symbol.  Verify that the pinned runtime address belongs to the same
     * appFw mapping instead. */
    void *init = (void *)(base + APPFW_INIT_OFFSET);
    Dl_info init_info;
    memset(&init_info, 0, sizeof(init_info));
    if (!dladdr(init, &init_info) || !init_info.dli_fbase ||
        (uintptr_t)init_info.dli_fbase != base) {
        MENU_LOG("FX30_RAMFX_SERVICE_DEBUG init=%p fbase=%p base=0x%lx app=%p path=%s\n",
                init, init_info.dli_fbase, (unsigned long)base, app_handle, appfw_path);
        write_service_result("REJECTED", "appfw_init_preimage", base, appfw_path, NULL,
                             pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }

    Dl_info self_info;
    memset(&self_info, 0, sizeof(self_info));
    if (!dladdr((void *)ramfx_service_constructor, &self_info) || !self_info.dli_fname) {
        write_service_result("REJECTED", "self_path", base, appfw_path, NULL, pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }
    self_path = self_info.dli_fname;

    /* One extra reference is enough for the single dlclose in libJiritsu.  It
     * is taken before install(): if installation is rejected, closing this
     * handle restores the ordinary one-shot lifecycle and nothing remains. */
    checkpoint("reason pin\n");
    service_pin_handle = dlopen(self_path, RTLD_LAZY | RTLD_LOCAL);
    if (!service_pin_handle) {
        write_service_result("REJECTED", "self_pin", base, appfw_path, self_path,
                             pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }
    pin_state = "self-reference";

    void *lookup_handle = app_handle ? app_handle : RTLD_DEFAULT;
    checkpoint("reason install_menu\n");
    const char *why = install(base, dlsym, lookup_handle);
    if (why) {
        dlclose(service_pin_handle);
        service_pin_handle = NULL;
        write_service_result("REJECTED", why, base, appfw_path, self_path, pin_state, puremem_rc);
        if (app_handle)
            dlclose(app_handle);
        return;
    }

    /* NODELETE is a second, independent guard for the menu's whole lifetime.
     * The handle is intentionally never closed.  Even if this flags call is
     * not honoured, the extra reference above already survives libJiritsu's
     * one dlclose. */
    checkpoint("reason nodelete\n");
    service_nodelete_handle = dlopen(self_path, RTLD_LAZY | RTLD_LOCAL | RTLD_NODELETE);
    if (service_nodelete_handle)
        pin_state = "self-reference+nodelete";

    puremem_rc = ramfx_og4_init(app_base);
#ifndef RAMFX_OG_MSC_TEST
    if (!puremem_rc) {
        (void)sync_raw_adc(1);
        ramfx_start_raw_adc_watchdog();
    }
#endif
    write_service_result("PUBLISHED", puremem_rc ? "profile_failed" : "profile_ready", base, appfw_path, self_path, pin_state, puremem_rc);
    if (app_handle)
        dlclose(app_handle);
}
#endif
