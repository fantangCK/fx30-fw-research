#define _GNU_SOURCE
#include "../../sdk/pilot_compat.h"
#include "../../sdk/pilot_mod_util.h"
#include "pilot_ui.h"
#include "pilot_fn.h"
#include "targets/a6700_fn.h"
#include "localization.h"

PILOT_MODULE_META("menu_ui", "0.6.0", "ui_registry=1")

#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define PILOT_MENU_TITLE_DEFAULT "Pilot"
#define PILOT_UI_DESC_STRING \
    "An a6700 Firmware AP module trying to provide\n" \
    "an auto reload RAM Patch framework without\n" \
    "Jiritsu USB connection."

#define PILOT_GROUP_ID 0x535u
#define PILOT_ITEM_ID_BASE 0x1F00u
#define PILOT_SUBITEM_ID_BASE 0x1F10u
#define PILOT_LIST_SCREEN_ID 0x293u
#define PILOT_DETAIL_SCREEN_ID 0x1C3u
#define SCREEN_REP_MENU 0x2FFu
#define SCREEN_NONE 0x42Bu

#define PILOT_RID_MENU_LABEL 0x02FFFF00u
#define PILOT_RID_PAGE_TITLE 0x02FFFF01u
#define PILOT_RID_DETAIL_TOGGLE 0x02FFFF02u
#define PILOT_RID_DETAIL_ACTION 0x02FFFF03u
#define PILOT_RID_SLOT_BASE 0x02FFFF10u
#define PILOT_RID_LIST_ITEM_BASE 0x02FFFF20u
#define PILOT_RID_SUBITEM_BASE 0x02FFFF40u
#define PILOT_RID_EMPTY 0x02FFFFFEu

#define PILOT_TEXT_SLOTS_MAX 4u
#define PILOT_LIST_ITEMS_MAX 16u
#define PILOT_SUBITEM_MAX 16u
#define PILOT_MODULE_CATALOG_MAX 64u
#define PILOT_MODULE_ACTIVE_MAX 32u
#define PILOT_MODULE_NAME_CAPACITY 65u
#define PILOT_MANIFEST_CAPACITY 8192u
#define PILOT_ROOT_MODULES_PER_PAGE 14u
#define PILOT_PAGE_STACK_MAX 8u

/* ILCE-6700 2.00 appFw.so offsets */
#define APPFW_GOT_MENU_TABLE 0x4EA8A68ull
#define APPFW_MENU_TABLE_OFF 0x44B8AB0ull
#define APPFW_MENU_TABLE_SIZE 0xF908ull
#define APPFW_CUSTOM_GROUP_OFF 0xDE68ull /* 0x44C6918 - 0x44B8AB0 */
#define APPFW_CUSTOM_SLOT12_OFF 0xDF98ull /* 0x44C6A48 - 0x44B8AB0 */
#define APPFW_CUSTOM_STOCK_COUNT 12u

/* Non-setting row template: 0x4BF0090（上一版 Pilot 行已确认在菜单中显示）。
 * 之前试 0x4C0F878 导致整个 Pilot 行消失，回退。*/
#define APPFW_STOCK_DESC_293_OFF 0x4BF0090ull
#define APPFW_STOCK_ITEM_DESC_OFF 0x4BF8828ull
#define APPFW_DESC_SIZE 0x60ull
#define APPFW_ITEM_ENTRY_SIZE 0x10ull
#define APPFW_ITEM_DESC_SIZE 0xB0ull
#define APPFW_VISIBILITY_OK_OFF 0x2351858ull
#define APPFW_GOT_NONSETTING_TREE 0x4EA32E0ull
#define APPFW_NONSETTING_TREE_OFF 0x8394BE0ull
#define APPFW_TREE_INSERT_OFF 0x236C014ull

#define APPFW_GOT_PAGE_TABLE 0x4E48818ull
#define APPFW_PAGE_TABLE_OFF 0x44CA518ull
#define APPFW_PAGE_ENTRY_SIZE 0x58ull
#define APPFW_PAGE_STOCK_COUNT 0x42Cu

#define APPFW_GOT_LAYOUT_1C3 0x4E4C8C8ull
#define APPFW_LAYOUT_1C3_OFF 0x4FD7130ull
#define APPFW_LAYOUT_1C3_ITEMS 13u

#define APPFW_GOT_CTRL_ITEMS_1C3 0x4E9A470ull
#define APPFW_CTRL_ITEMS_1C3_OFF 0x4AE9210ull
#define APPFW_CTRL_ITEM_SIZE 0x28ull

#define APPFW_GOT_LAYOUT_293 0x4E77818ull
#define APPFW_LAYOUT_293_OFF 0x508C270ull
#define APPFW_LAYOUT_293_ITEMS 12u

#define APPFW_LAYOUT_ITEM_SIZE 0x60ull

#define APPFW_VIEW_FACTORY_1C3_OFF 0x26620E0ull
#define APPFW_CTRL_FACTORY_1C3_OFF 0x24B2624ull
#define APPFW_VIEW_FACTORY_293_OFF 0x25CB2ECull
#define APPFW_CTRL_FACTORY_293_OFF 0x252DD08ull
/* scr7001_1004 (screen 0x293) button-handler GOTs.  All four point into the
 * same controller region (0x29ebxxx); each corresponds to a physical key. */
#define APPFW_GOT_BTN_CONFIRM 0x4ED84A0ull /* -> 0x29eb830 (fires on select) */
#define APPFW_GOT_BTN_RIGHT   0x4E49748ull /* -> 0x29eb148 */
#define APPFW_GOT_BTN_LEFT    0x4E548D0ull /* -> 0x29eb0c8 */
#define APPFW_GOT_BTN_BACK    0x4E666F8ull /* -> 0x29ebb1c */
#define APPFW_GOT_BTN_BACK2   0x4EDE688ull /* -> 0x29ec030 (wrapper calling 0x29ebb1c directly) */
#define APPFW_GOT_1C3_CONFIRM 0x4EB0FE0ull /* -> 0x28fc214 (0x1C3 button confirm) */
#define APPFW_293_GET_FOCUSED_ITEM_OFF 0x29EAAC4ull
#define APPFW_GET_CUR_GROUP_OFF 0x2F731D8ull
#define APPFW_GET_SEL_ROW_OFF 0x2F73228ull
#define APPFW_GET_CUR_ITEM_OFF 0x2F73278ull
#define APPFW_MENU_ITEM_IS_NAVIGABLE_OFF 0x22DC8BCull
#define APPFW_MENU_ITEM_OPEN_OFF 0x22DC94Cull
#define APPFW_MENU_ITEM_RESOLVE_SCREEN_OFF 0x22DC288ull
/* scr7001_1004 low-level "open a screen by sid" primitive (0x29eab8c).  Native
 * confirm's LEAF branch (is_nav==0) reaches it via:
 *   sid = resolve_screen(id);  if sid not {0x42b,0x11e}:
 *   generic_open(ctrl, &{u32 sid, ..0}, &{0x42b,..}, &{0x42b,..}).
 * It dispatches on the per-view model *(ctrl+0x11b28) vtable[0/1] keyed by the
 * cursor ctrl+0x11b20, presenting `sid` through the page table — which is how
 * our already-hooked 0x1c3/0x293 factories render.  Pilot rows only ever fail at
 * the global is_nav(id) gate (our 0x1F00 collides with a native BRANCH id), so
 * we bypass that gate by calling generic_open directly with our computed sid.
 * 0x42b in the two trailing arg structs means "no second/third screen". */
#define APPFW_293_GENERIC_OPEN_OFF 0x29EAB8Cull
#define PILOT_GENERIC_OPEN_SKIP 0x42Bu
/* scr7001_1004 embedded list-cursor object + commit primitives.  The native
 * RIGHT handler (0x29eb148) does `x0 = ctrl + 0x11b38; bl 0x2185b98`, proving
 * the row cursor lives INSIDE the controller at +0x11b38 and that a cursor
 * move (cursor_next/cursor_prev) is what commits firmware's internal
 * "current item" global.  On fresh list entry nothing commits that global, so
 * the FIRST confirm rebuilds its open-context from a stale cur_item and
 * re-opens the list (0x293) instead of the detail (0x1c3).  Within the cursor
 * obj: u32 row index at +328, u32 row count at +336. */
#define APPFW_293_CURSOR_OBJ_OFF 0x11B38ull
#define APPFW_CURSOR_NEXT_OFF 0x2185B98ull
#define APPFW_CURSOR_PREV_OFF 0x2185B00ull
#define APPFW_CURSOR_IDX_OFF 328ull
#define APPFW_CURSOR_COUNT_OFF 336ull
/* GOT the is_nav(0x22DC8BC)/resolve wrappers load their runtime menu-table
 * object from: `adrp 0x4E5B000; ldr x1,[x1,#1072]` => GOT vaddr 0x4E5B430,
 * which relocates to the table object base at static 0x4B4DBD0. */
#define APPFW_GOT_ISNAV_TABLE 0x4E5B430ull

#define APPFW_GOT_SET_STRING_RID 0x4F1FE98ull
#define APPFW_GOT_SET_STRING_CSTR 0x4F1F010ull

#define VIEW_VTABLE_SLOTS 32u

#include "menu_state.inc"

#include "menu_manifest.inc"

#include "menu_options.inc"

#include "menu_hooks.inc"

#include "menu_navigation.inc"

static PilotStatus install_pilot_menu_ui(void)
{
    if (!g_api || !g_api->memory_read || !g_api->memory_patch)
        return PILOT_STATUS_UNSUPPORTED;

    if (!dl_iterate_phdr(find_appfw_cb, &g_appfw_base) || !g_appfw_base) {
        ui_log("PILOT_UI_ERR appfw not found");
        return PILOT_STATUS_NOT_FOUND;
    }

    uintptr_t got_menu_val = 0, got_page_val = 0, got_tree_val = 0;
    uintptr_t got_layout_1c3 = 0, got_ctrl_items_1c3 = 0, got_layout_293 = 0,
              got_rid_val = 0, got_cstr_val = 0;
    uintptr_t got_btn_confirm = 0, got_btn_right = 0, got_btn_left = 0,
              got_btn_back = 0, got_btn_back2 = 0, got_1c3_confirm = 0;
    if (g_api->memory_read(g_appfw_base + APPFW_GOT_MENU_TABLE, &got_menu_val,
                           sizeof(got_menu_val)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_PAGE_TABLE, &got_page_val,
                           sizeof(got_page_val)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_NONSETTING_TREE,
                           &got_tree_val, sizeof(got_tree_val)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_LAYOUT_1C3,
                           &got_layout_1c3, sizeof(got_layout_1c3)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_CTRL_ITEMS_1C3,
                           &got_ctrl_items_1c3,
                           sizeof(got_ctrl_items_1c3)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_LAYOUT_293,
                           &got_layout_293, sizeof(got_layout_293)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_BTN_CONFIRM,
                           &got_btn_confirm, sizeof(got_btn_confirm)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_BTN_RIGHT,
                           &got_btn_right, sizeof(got_btn_right)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_BTN_LEFT,
                           &got_btn_left, sizeof(got_btn_left)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_BTN_BACK,
                           &got_btn_back, sizeof(got_btn_back)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_BTN_BACK2,
                           &got_btn_back2, sizeof(got_btn_back2)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_1C3_CONFIRM,
                           &got_1c3_confirm, sizeof(got_1c3_confirm)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_SET_STRING_RID,
                           &got_rid_val, sizeof(got_rid_val)) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_GOT_SET_STRING_CSTR,
                           &got_cstr_val, sizeof(got_cstr_val)) != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR got read failed");
        return PILOT_STATUS_IO;
    }

    if (got_menu_val != g_appfw_base + APPFW_MENU_TABLE_OFF ||
        got_page_val != g_appfw_base + APPFW_PAGE_TABLE_OFF ||
        got_tree_val != g_appfw_base + APPFW_NONSETTING_TREE_OFF ||
        got_layout_1c3 != g_appfw_base + APPFW_LAYOUT_1C3_OFF ||
        got_ctrl_items_1c3 != g_appfw_base + APPFW_CTRL_ITEMS_1C3_OFF ||
        got_layout_293 != g_appfw_base + APPFW_LAYOUT_293_OFF) {
        ui_log("PILOT_UI_ERR unexpected table GOT");
        return PILOT_STATUS_CONFLICT;
    }
    g_orig_layout_1c3 = got_layout_1c3;
    g_orig_ctrl_items_1c3 = got_ctrl_items_1c3;
    g_orig_layout_293 = got_layout_293;

    load_menu_title_from_config();

    /* 1. Prepare cloned non-setting descriptor for group 0x535 -> screen 0x293 */
    if (g_api->memory_read(g_appfw_base + APPFW_STOCK_DESC_293_OFF,
                           g_stock_nonsetting_desc,
                           APPFW_DESC_SIZE) != PILOT_STATUS_OK ||
        g_api->memory_read(g_appfw_base + APPFW_STOCK_ITEM_DESC_OFF,
                           g_stock_item_desc,
                           APPFW_ITEM_DESC_SIZE) != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR desc read failed");
        return PILOT_STATUS_IO;
    }
    memcpy(g_desc, g_stock_nonsetting_desc, APPFW_DESC_SIZE);
    /* 父行模板 0x4BF0090 已确认可见，不做归一化，避免回归。 */
    *(uint32_t *)(g_desc + 0x00ull) = PILOT_RID_MENU_LABEL;
    *(uint32_t *)(g_desc + 0x0Cull) = PILOT_LIST_SCREEN_ID;
    *(uintptr_t *)(g_desc + 0x20ull) = g_appfw_base + APPFW_VISIBILITY_OK_OFF;
    *(uint32_t *)(g_desc + 0x50ull) = 0u;

    /* 2. Prepare cloned menu table with 13th row in 操作自定义 */
    if (read_appfw_bytes(got_menu_val, g_menu_table, sizeof(g_menu_table)) !=
        PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR menu table read failed");
        return PILOT_STATUS_IO;
    }
    uint32_t *row_count = (uint32_t *)(g_menu_table + APPFW_CUSTOM_GROUP_OFF + 8u);
    struct menu_row_entry *slot12 =
        (struct menu_row_entry *)(g_menu_table + APPFW_CUSTOM_SLOT12_OFF);
    if (*row_count != APPFW_CUSTOM_STOCK_COUNT ||
        slot12->group_id != 0 || slot12->setting_desc != 0 ||
        slot12->non_setting_desc != 0) {
        ui_log("PILOT_UI_ERR custom group mismatch");
        return PILOT_STATUS_CONFLICT;
    }
    slot12->group_id = PILOT_GROUP_ID;
    slot12->setting_desc = 0;
    slot12->non_setting_desc = (uintptr_t)g_desc;
    *row_count = APPFW_CUSTOM_STOCK_COUNT + 1u;

    /* 3. Read stock 0x1C3 & 0x293 layouts and 0x1C3 controller focus table */
    if (read_appfw_bytes(got_layout_1c3, g_layout_1c3_stock,
                         sizeof(g_layout_1c3_stock)) != PILOT_STATUS_OK ||
        read_appfw_bytes(got_ctrl_items_1c3, g_ctrl_items_1c3_stock,
                         sizeof(g_ctrl_items_1c3_stock)) != PILOT_STATUS_OK ||
        read_appfw_bytes(got_layout_293, g_layout_293_stock,
                         sizeof(g_layout_293_stock)) != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR layout read failed");
        return PILOT_STATUS_IO;
    }
    bind_detail_page_to_layout(&g_pilot_version_page);
    bind_list_page_to_layout(g_active_page);

    /* 4. Prepare cloned page factory table wrapping 0x1C3 & 0x293 factories */
    if (read_appfw_bytes(got_page_val, g_page_table, sizeof(g_page_table)) !=
        PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR page table read failed");
        return PILOT_STATUS_IO;
    }
    uint8_t *entry_1c3 =
        g_page_table + PILOT_DETAIL_SCREEN_ID * APPFW_PAGE_ENTRY_SIZE;
    g_orig_view_factory_1c3 =
        (view_factory_fn)(g_appfw_base + APPFW_VIEW_FACTORY_1C3_OFF);
    g_orig_ctrl_factory_1c3 =
        (ctrl_factory_fn)(g_appfw_base + APPFW_CTRL_FACTORY_1C3_OFF);
    *(uintptr_t *)(entry_1c3 + 0x00ull) = (uintptr_t)pilot_1c3_view_factory_hook;
    *(uintptr_t *)(entry_1c3 + 0x08ull) = (uintptr_t)pilot_1c3_ctrl_factory_hook;

    uint8_t *entry_292 =
        g_page_table + 0x292ull * APPFW_PAGE_ENTRY_SIZE;
    uintptr_t orig_292_ctrl = *(uintptr_t *)(entry_292 + 0x08ull);
    if (orig_292_ctrl) {
        g_orig_ctrl_factory_292 = (ctrl_factory_fn)orig_292_ctrl;
        *(uintptr_t *)(entry_292 + 0x08ull) =
            (uintptr_t)pilot_292_ctrl_factory_hook;
    }

    uint8_t *entry_293 =
        g_page_table + PILOT_LIST_SCREEN_ID * APPFW_PAGE_ENTRY_SIZE;
    g_orig_view_factory_293 =
        (view_factory_fn)(g_appfw_base + APPFW_VIEW_FACTORY_293_OFF);
    g_orig_ctrl_factory_293 =
        (ctrl_factory_fn)(g_appfw_base + APPFW_CTRL_FACTORY_293_OFF);
    *(uintptr_t *)(entry_293 + 0x00ull) = (uintptr_t)pilot_293_view_factory_hook;
    *(uintptr_t *)(entry_293 + 0x08ull) = (uintptr_t)pilot_293_ctrl_factory_hook;

    uint8_t *entry_260 =
        g_page_table + PILOT_BUSY_SCREEN_ID * APPFW_PAGE_ENTRY_SIZE;
    uintptr_t orig_260_ctrl = *(uintptr_t *)(entry_260 + 0x08ull);
    if (orig_260_ctrl) {
        g_orig_ctrl_factory_260 = (ctrl_factory_fn)orig_260_ctrl;
        *(uintptr_t *)(entry_260 + 0x08ull) =
            (uintptr_t)pilot_260_ctrl_factory_hook;
    }

    /* 5. Hook TextSprite::setString(uint32_t) */
    void *sym_rid = dlsym(RTLD_DEFAULT, "_ZN2ux6gfxeng10TextSprite9setStringEj");
    void *sym_cstr =
        dlsym(RTLD_DEFAULT, "_ZN2ux6gfxeng10TextSprite9setStringEPKc");
    if (!sym_rid || !sym_cstr) {
        ui_log("PILOT_UI_ERR dlsym TextSprite failed");
        return PILOT_STATUS_NOT_FOUND;
    }
    g_orig_set_string_rid = (text_set_rid_fn)sym_rid;
    g_orig_set_string_cstr = (text_set_cstr_fn)sym_cstr;
    g_orig_btn_confirm = (ctrl_event_fn)got_btn_confirm;
    g_orig_btn_right = (ctrl_event_fn)got_btn_right;
    g_orig_btn_left = (ctrl_event_fn)got_btn_left;
    g_orig_btn_back = (ctrl_event_fn)got_btn_back;
    g_orig_btn_back2 = (ctrl_event_fn)got_btn_back2;
    g_orig_1c3_confirm = (ctrl_event_fn)got_1c3_confirm;

    PilotStatus st = patch_got_ptr(g_appfw_base + APPFW_GOT_SET_STRING_RID,
                                   got_rid_val,
                                   (uintptr_t)pilot_set_string_rid_hook);
    if (st != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR setString GOT patch failed");
        return st;
    }
    st = patch_got_ptr(g_appfw_base + APPFW_GOT_SET_STRING_CSTR,
                       got_cstr_val,
                       (uintptr_t)pilot_set_string_cstr_hook);
    if (st != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR setString cstr GOT patch failed");
        return st;
    }
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_BTN_CONFIRM, got_btn_confirm,
                        (uintptr_t)pilot_btn_confirm);
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_BTN_RIGHT, got_btn_right,
                        (uintptr_t)pilot_btn_right);
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_BTN_LEFT, got_btn_left,
                        (uintptr_t)pilot_btn_left);
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_BTN_BACK, got_btn_back,
                        (uintptr_t)pilot_btn_back);
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_BTN_BACK2, got_btn_back2,
                        (uintptr_t)pilot_btn_back2);
    (void)patch_got_ptr(g_appfw_base + APPFW_GOT_1C3_CONFIRM, got_1c3_confirm,
                        (uintptr_t)pilot_1c3_confirm_hook);

    /* 6. Register group 0x535 and item IDs in non-setting runtime tree */
    load_lang_config_fsys();
    refresh_all_ui_language();
    (void)pilot_ui_register_menu_v2("pilot_menu_ui.so", &k_menu_ui_spec);
    g_tree_entry.group_id = PILOT_GROUP_ID;
    g_tree_entry.desc_ptr = (uintptr_t)g_desc;
    g_active_page = resolve_page(&g_pilot_root_page);
    bind_list_page_to_layout(g_active_page);
    tree_insert_fn tree_insert =
        (tree_insert_fn)(g_appfw_base + APPFW_TREE_INSERT_OFF);
    tree_insert((void *)got_tree_val, &g_tree_entry, &g_tree_entry + 1);
    for (uint32_t i = 0; i < PILOT_LIST_ITEMS_MAX; ++i) {
        g_item_tree_entries[i].group_id = PILOT_ITEM_ID_BASE + i;
        g_item_tree_entries[i].desc_ptr = (uintptr_t)g_item_nonsetting_descs[i];
        tree_insert((void *)got_tree_val, &g_item_tree_entries[i],
                    &g_item_tree_entries[i] + 1);
    }
    for (uint32_t i = 0; i < PILOT_SUBITEM_MAX; ++i) {
        g_subitem_tree_entries[i].group_id = PILOT_SUBITEM_ID_BASE + i;
        g_subitem_tree_entries[i].desc_ptr =
            (uintptr_t)g_subitem_nonsetting_descs[i];
        tree_insert((void *)got_tree_val, &g_subitem_tree_entries[i],
                    &g_subitem_tree_entries[i] + 1);
    }

    /* 7. Publish page factory table GOT, then menu table GOT */
    st = patch_got_ptr(g_appfw_base + APPFW_GOT_PAGE_TABLE, got_page_val,
                       (uintptr_t)g_page_table);
    if (st != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR page GOT patch failed");
        return st;
    }

    st = patch_got_ptr(g_appfw_base + APPFW_GOT_MENU_TABLE, got_menu_val,
                       (uintptr_t)g_menu_table);
    if (st != PILOT_STATUS_OK) {
        ui_log("PILOT_UI_ERR menu GOT patch failed");
        return st;
    }

    (void)install_pilot_option_2a7();
#ifdef PILOT_MENU_ONLY
    (void)install_pilot_lv_ui;
#else
    install_pilot_lv_ui();
#endif

    ui_log("PILOT_UI_READY group=0x535 list=0x293 detail=0x1c3 nav=lifecycle-v1 focus=typed-layout-v2 lv=text-widget-v5");
    return PILOT_STATUS_OK;
}

__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!pm_api_compatible(api, sizeof(PilotApi)))
        return PILOT_STATUS_INVALID_ARGUMENT;

    if (!api->version_string)
        return PILOT_STATUS_INVALID_ARGUMENT;
    pthread_mutex_lock(&g_lock);
    if (!g_installed) {
        g_version_components[0].label = api->version_string;
        g_api = api;
        PilotStatus st = install_pilot_menu_ui();
        if (st == PILOT_STATUS_OK)
            g_installed = 1;
        pthread_mutex_unlock(&g_lock);
        return st;
    }
    pthread_mutex_unlock(&g_lock);
    return PILOT_STATUS_OK;
}
