#define _GNU_SOURCE
#include <dlfcn.h>
#include <sys/mman.h>
#include <pthread.h>
#ifndef RAMFX_LATE_INSTALL_SECONDS
#define RAMFX_LATE_INSTALL_SECONDS 20
#endif
#include "menu-loader.h"
#include "menu-actions.h"
#include "menu-render.h"
#include <string.h>
#include <unistd.h>
/* Runtime menu install and late-loader helpers; included by native-menu.c. */
const char *install(uintptr_t base, lookup_fn lookup, void *handle)
{
    static const uint32_t header[] = {0x2f, 0x020061c4, 12, 0};
    static const uintptr_t empty_row[3] = {0};
    static const uint32_t template_prefix[] = {0x021c6446, 0x021c7a02, 0xffffffff, 0x276};
    uint32_t *group = (void *)(base + 0x3d340d0);
    uintptr_t *row = (void *)(base + 0x3d34200);
    uintptr_t *slot = (void *)(base + 0x48123d0 + PREVIEW_GID * 8);
    uintptr_t *text = (void *)(base + 0x47d0d48);
    const unsigned char *stock = (void *)(base + 0x43a86b0);
#ifdef RAMFX_SUBMENU
    uintptr_t *pages_got = (void *)(base + 0x46fa2e8);
    uintptr_t *confirm_got = (void *)(base + 0x4789590);
    uintptr_t *shortcut_got = (void *)(base + 0x478f638);
    uintptr_t *shortcut2_got = (void *)(base + 0x4717d80);
    uintptr_t *setting_got = (void *)(base + 0x470cc70);
    const uintptr_t *vtable = (void *)(base + 0x45cd668);
    const uintptr_t *stock_view_vtable = (void *)(base + 0x440c918);
    const uintptr_t *stock_settings_vtable = (void *)(base + 0x431a878);
    const unsigned char *stock_setting = (void *)(base + 0x43a5f40);
    if (*pages_got != base + 0x3d37850 ||
        *(const uintptr_t *)(*pages_got + LIST_SCREEN * 0x58) != base + 0x20a1f78 ||
        *(const uintptr_t *)(*pages_got + LIST_SCREEN * 0x58 + 8) != base + 0x2005e50 ||
        *confirm_got != base + 0x247892c || *shortcut_got != base + 0x2479028 ||
        *shortcut2_got != base + 0x2478ba0 ||
        *(const uintptr_t *)(base + 0x4701fb0) != (uintptr_t)vtable ||
        *(const uintptr_t *)(base + 0x476f090) != (uintptr_t)stock_view_vtable ||
        *(const uintptr_t *)(base + 0x4728e38) != base + 0x44c58f0 ||
        *setting_got != (uintptr_t)stock_settings_vtable ||
        stock_view_vtable[4] != base + 0x20a2094 ||
        stock_settings_vtable[4] != base + 0x1dbcee0 ||
        vtable[4] != base + 0x2478484 || vtable[5] != base + 0x2477bf8 ||
        /* ldr x2,[x0,#72]; cbz x2,...: GID lookup in the 0x276 list model. */
        *(const uint32_t *)(base + 0x1c95338) != 0xf9402402 ||
        *(const uint32_t *)(base + 0x1c9533c) != 0xb4000102)
        return "list_preimage";
    if (*(const uintptr_t *)(base + 0x471bae8) != base + 0x78a7ee0 ||
        *(const uintptr_t *)(base + 0x4783120) != base + 0x480fe10 ||
        *(const uintptr_t *)(base + 0x480fe10 + FIRST_GID * 8) != (uintptr_t)stock_setting ||
        *(const uintptr_t *)(base + 0x48123d0 + FIRST_GID * 8) ||
        *(const uintptr_t *)(base + 0x43a8180 + 0x58) != (uintptr_t)stock_setting ||
        *(const uint32_t *)(base + 0x43a8180 + 0x50) != FIRST_GID ||
        *(const uint32_t *)stock_setting != stock_rids[0] ||
        *(const uintptr_t *)(stock_setting + 0x38) != base + 0x43bc158 ||
        *(const uint32_t *)(base + 0x43bc15c) != 0x0204e07c ||
        *(const uint32_t *)(base + 0x43bc164) != 0x021c7c6c ||
        *(const uint32_t *)(base + 0x43bc1f4) != 0x0204e6d8 ||
        *(const uint32_t *)(base + 0x43bc1fc) != 0x021c7c6d ||
        *(const uint32_t *)(stock_setting + 0x9c) != 0x4ba)
        return "status_preimage";
    for (size_t i = 0; i < 9; ++i) {
        const uintptr_t *entry = (const void *)(base + 0x43a8180 + 0x50 + i * 0x10);
        uintptr_t setting = *(const uintptr_t *)(base + 0x480fe10 + (FIRST_GID + i) * 8);
        if (entry[0] != FIRST_GID + i || !setting || entry[1] != setting ||
            *(const uint32_t *)setting != stock_rids[i])
            return "action_preimage";
    }
#endif

    if (memcmp(group, header, sizeof(header)) || memcmp(row, empty_row, sizeof(empty_row)))
        return "row_preimage";
    if (*slot || *(const uintptr_t *)(base + 0x47543b0) != base + 0x48123d0)
        return "gid_preimage";
    if (memcmp(stock, template_prefix, sizeof(template_prefix)) ||
        *(const uintptr_t *)(base + 0x4759ad0) != base + 0x3d27e88)
        return "table_preimage";

    const char *rid_name = "_ZN2ux6gfxeng10TextSprite9setStringEj";
    const char *cstr_name = "_ZN2ux6gfxeng10TextSprite9setStringEPKc";
    original_rid = (text_rid_fn)lookup(handle, rid_name);
    original_cstr = (text_cstr_fn)lookup(handle, cstr_name);
    if (!original_rid)
        original_rid = (text_rid_fn)lookup(RTLD_DEFAULT, rid_name);
    if (!original_cstr)
        original_cstr = (text_cstr_fn)lookup(RTLD_DEFAULT, cstr_name);
    if (!original_rid || !original_cstr)
        return "text_symbol";
    if (*text != (uintptr_t)original_rid && *text != base + 0x1591ce0)
        return "text_preimage";

    long page_size = sysconf(_SC_PAGESIZE);
    if (page_size <= 0 || (page_size & (page_size - 1)) != 0)
        return "page_size";
    uintptr_t page = (uintptr_t)group & ~(uintptr_t)(page_size - 1);
    if ((uintptr_t)(row + 3) > page + (uintptr_t)page_size)
        return "row_range";
    if (mprotect((void *)page, (size_t)page_size, PROT_READ | PROT_WRITE) != 0)
        return "row_protection";
#ifdef RAMFX_SUBMENU
    const uintptr_t got_pages[] = {
        (uintptr_t)pages_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)confirm_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)shortcut_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)shortcut2_got & ~(uintptr_t)(page_size - 1),
        (uintptr_t)setting_got & ~(uintptr_t)(page_size - 1),
    };
    for (size_t i = 0; i < 5; i++) {
        if (mprotect((void *)got_pages[i], page_size, PROT_READ | PROT_WRITE) != 0) {
            while (i)
                mprotect((void *)got_pages[--i], page_size, PROT_READ);
            mprotect((void *)page, page_size, PROT_READ);
            return "list_protection";
        }
    }
#endif

    memcpy(descriptor, stock, 0x50);
    const uint32_t label = LABEL_RID, empty = EMPTY_RID, none = SCREEN_NONE;
#ifdef RAMFX_SUBMENU
    const uint32_t screen = LIST_SCREEN;
#else
    const uint32_t screen = none, count = 0;
#endif
    const uintptr_t null_ptr = 0;
    memcpy(descriptor, &label, sizeof(label));
    memcpy(descriptor + 4, &empty, sizeof(empty));
    memcpy(descriptor + 0xc, &screen, sizeof(screen));
    memcpy(descriptor + 0x30, &null_ptr, sizeof(null_ptr));
    memset(descriptor + 0x39, 1, 9);
#ifndef RAMFX_SUBMENU
    memcpy(descriptor + 0x44, &count, sizeof(count));
#endif

#ifdef RAMFX_SUBMENU
    for (uint32_t i = 0; i < SLOT_COUNT; ++i) {
        unsigned char *action_row = action_rows[i];
        uint32_t rid = ACTION_RID + i, id = FIRST_GID + i;
        const uint32_t wildcard = 0x4ba;
        uintptr_t setting = (uintptr_t)action_row, visible = slot_visibility[i];
        /* Match the stock action-only descriptor shape, not the Wi-Fi option shape. */
        memcpy(action_row, (const void *)(base + 0x43f8590), 0x38);
        memcpy(action_row, &rid, sizeof(rid));
        memcpy(action_row + 0xc, &empty, sizeof(empty));
        memcpy(action_row + 0x14, &wildcard, sizeof(wildcard));
        memcpy(action_row + 0x20, &none, sizeof(none));
        memset(action_row + 0x2b, 1, 9);
        memcpy(action_row + 0x50, &visible, sizeof(visible));
        /* The inline descriptor enumerates the row; the paint lookup supplies availability. */
        memcpy(action_row + 0x9c, stock_setting + 0x9c, sizeof(uint32_t));
        memcpy(descriptor + 0x50 + i * 0x10, &id, sizeof(id));
        memcpy(descriptor + 0x58 + i * 0x10, &setting, sizeof(setting));
        memcpy(paint_rows[i], action_row, sizeof(action_rows[i]));
    }
    cur_level = LV_CAT;
    for (uint32_t i = 0; i < SLOT_COUNT; ++i)
        if (i < level_count[LV_CAT])
            write_slot(i);
    { uint32_t n = SLOT_COUNT; memcpy(descriptor + 0x44, &n, sizeof(n)); }

    memcpy(pages, (const void *)*pages_got, sizeof(pages));
    original_ctrl = (ctrl_fn)(base + 0x2005e50);
    original_view = (view_fn)(base + 0x20a1f78);
    original_confirm = (event_fn)*confirm_got;
    original_shortcut = (event_fn)*shortcut_got;
    original_shortcut2 = (event_fn)*shortcut2_got;
    original_refresh = (refresh_fn)stock_view_vtable[4];
    original_setting = (setting_fn)stock_settings_vtable[4];
    original_leave = (leave_fn)vtable[5];
    original_event = (event_fn)vtable[4];
    original_focus = (focus_fn)(base + 0x1c95338);
    group_id = (id_fn)(base + 0x29338e8);
    list_row_id = (id_fn)(base + 0x2933938);
    confirm_row_id = (id_fn)(base + 0x2933988);
    memcpy(list_vtable, vtable, sizeof(list_vtable));
    list_vtable[5] = (uintptr_t)list_leave;
    list_vtable[4] = (uintptr_t)event_diag;
    memcpy(view_vtable, stock_view_vtable, sizeof(view_vtable));
    view_vtable[4] = (uintptr_t)refresh_list;
    memcpy(settings_vtable, stock_settings_vtable, sizeof(settings_vtable));
    settings_vtable[4] = (uintptr_t)presentation_setting;
    app_base = base;
    const uintptr_t ctrl_hook = (uintptr_t)list_ctrl, view_hook = (uintptr_t)list_view;
    memcpy(pages + LIST_SCREEN * 0x58, &view_hook, sizeof(view_hook));
    memcpy(pages + LIST_SCREEN * 0x58 + 8, &ctrl_hook, sizeof(ctrl_hook));
    *confirm_got = (uintptr_t)confirm;
    *shortcut_got = (uintptr_t)shortcut;
    *shortcut2_got = (uintptr_t)shortcut2;
    *setting_got = (uintptr_t)(settings_vtable);
    *pages_got = (uintptr_t)pages;
    for (size_t i = 0; i < 5; i++)
        if (mprotect((void *)got_pages[i], page_size, PROT_READ) != 0)
            MENU_LOG("FX30_RAMFX_MENU warning=got_protection_restore_failed\n");
#endif
    /* Publish the count only after initializing every RAM descriptor. */
    *text = (uintptr_t)set_text;
    *slot = (uintptr_t)descriptor;
    row[0] = PREVIEW_GID;
    row[2] = (uintptr_t)descriptor;
    __atomic_store_n(&group[2], 13, __ATOMIC_RELEASE);
    if (mprotect((void *)page, (size_t)page_size, PROT_READ) != 0)
        MENU_LOG("FX30_RAMFX_MENU warning=relro_restore_failed\n");
    return NULL;
}

#ifdef RAMFX_SERVICE
/* Service-mode loader: the camera writes this file as /tmp/jiritsu/libJit.so,
 * dlopen()s it once in the service-hosting im.elf process and then dlclose()s
 * its own handle.  The constructor therefore performs a late install directly
 * and keeps one extra handle to itself open.  Without that extra reference the
 * menu callbacks would point at memory the service loader is about to unmap. */
#define RAMFX_SERVICE_RESULT "/tmp_wbshd/readcheck_result.txt"
#define APPFW_INIT_OFFSET 0x16ef760u

#include "menu-service.h"
struct late_install_request {
    uintptr_t base;
    lookup_fn lookup;
    void *handle;
};

static struct late_install_request late_request;

void *late_install_main(void *arg)
{
    struct late_install_request *request = arg;
    sleep(RAMFX_LATE_INSTALL_SECONDS);
    const char *why = install(request->base, request->lookup, request->handle);
    MENU_LOG("FX30_RAMFX_MENU %s reason=%s gid=0x4b7 submenu=actions mode=late%d\n",
            why ? "REJECTED" : "PUBLISHED", why ? why : "none", RAMFX_LATE_INSTALL_SECONDS);
    return NULL;
}

int start_late_install(uintptr_t base, lookup_fn lookup, void *handle)
{
    late_request.base = base;
    late_request.lookup = lookup;
    late_request.handle = handle;
    pthread_t thread;
    int rc = pthread_create(&thread, NULL, late_install_main, &late_request);
    if (!rc)
        rc = pthread_detach(thread);
    if (!rc)
        MENU_LOG("FX30_RAMFX_MENU LATE_ARMED seconds=%d\n", RAMFX_LATE_INSTALL_SECONDS);
    else
        MENU_LOG("FX30_RAMFX_MENU REJECTED reason=late_thread rc=%d\n", rc);
    return rc;
}
#endif



