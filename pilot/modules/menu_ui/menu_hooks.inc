/* Included as one translation unit; split for maintenance only. */
#include "pilot_lv_ui.inc"

#define PILOT_RID_OVERRIDES_MAX 32u

typedef struct {
    uint32_t rid;
    int active;
    char text[64];
} PilotRidOverride;

static pthread_mutex_t g_rid_override_lock = PTHREAD_MUTEX_INITIALIZER;
static PilotRidOverride g_rid_overrides[PILOT_RID_OVERRIDES_MAX];
static uint32_t g_rid_override_count = 0u;

static int pilot_rid_override_lookup(uint32_t rid, char *out, size_t cap)
{
    if (__atomic_load_n(&g_rid_override_count, __ATOMIC_ACQUIRE) == 0u)
        return 0;
    int found = 0;
    pthread_mutex_lock(&g_rid_override_lock);
    for (size_t i = 0; i < PILOT_RID_OVERRIDES_MAX; ++i) {
        if (g_rid_overrides[i].active && g_rid_overrides[i].rid == rid) {
            snprintf(out, cap, "%s", g_rid_overrides[i].text);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_rid_override_lock);
    return found;
}

__attribute__((visibility("default")))
PilotStatus pilot_ui_set_rid_override_v1(uint32_t rid, const char *text)
{
    if (rid == 0u)
        return PILOT_STATUS_INVALID_ARGUMENT;

    pthread_mutex_lock(&g_rid_override_lock);
    int slot = -1;
    int free_slot = -1;
    for (size_t i = 0; i < PILOT_RID_OVERRIDES_MAX; ++i) {
        if (g_rid_overrides[i].active && g_rid_overrides[i].rid == rid) {
            slot = (int)i;
            break;
        }
        if (!g_rid_overrides[i].active && free_slot < 0)
            free_slot = (int)i;
    }

    if (!text || !text[0]) {
        if (slot >= 0) {
            g_rid_overrides[slot].active = 0;
            g_rid_overrides[slot].rid = 0u;
            g_rid_overrides[slot].text[0] = '\0';
            uint32_t cnt = __atomic_load_n(&g_rid_override_count, __ATOMIC_RELAXED);
            if (cnt > 0u)
                __atomic_store_n(&g_rid_override_count, cnt - 1u, __ATOMIC_RELEASE);
        }
        pthread_mutex_unlock(&g_rid_override_lock);
        return PILOT_STATUS_OK;
    }

    if (slot < 0) {
        if (free_slot < 0) {
            pthread_mutex_unlock(&g_rid_override_lock);
            return PILOT_STATUS_RANGE;
        }
        slot = free_slot;
        g_rid_overrides[slot].rid = rid;
        g_rid_overrides[slot].active = 1;
        uint32_t cnt = __atomic_load_n(&g_rid_override_count, __ATOMIC_RELAXED);
        __atomic_store_n(&g_rid_override_count, cnt + 1u, __ATOMIC_RELEASE);
    }
    snprintf(g_rid_overrides[slot].text, sizeof(g_rid_overrides[slot].text),
             "%s", text);
    pthread_mutex_unlock(&g_rid_override_lock);
    return PILOT_STATUS_OK;
}

/* BEGIN FX30 CL */
#include "menu_cl_labels.inc"

static int pilot_cl_display_pack(void)
{
    typedef int (*current_fn)(void);
    static current_fn current;
    current_fn fn = __atomic_load_n(&current, __ATOMIC_ACQUIRE);
    if (!fn) {
        fn = (current_fn)dlsym(RTLD_DEFAULT, "pilot_cl_current_v1");
        if (!fn) return 0; /* menu loads before looks */
        __atomic_store_n(&current, fn, __ATOMIC_RELEASE);
    }
    return fn();
}

static void pilot_set_string_cstr_hook(void *sprite, const char *text)
{
    int pack = pilot_cl_display_pack();
    const char *label = pilot_cl_matrix_text(text, pack);
    if (label) {
        char line[128];
        snprintf(line, sizeof line, "PILOT_CL_NATIVE_TEXT stock=%s pack=%d replacement=%s",
                 text, pack, label);
        ui_log(line);
    }
    if (g_orig_set_string_cstr) g_orig_set_string_cstr(sprite, label ? label : text);
}

static int pilot_cl_render_rid(void *sprite, uint32_t rid)
{
    int pack = pilot_cl_display_pack();
    const char *label = pilot_cl_matrix_label(rid, pack);
    if (!label || !g_orig_set_string_cstr) return 0;
    char line[128];
    snprintf(line, sizeof line, "PILOT_CL_NATIVE_RID rid=0x%x pack=%d replacement=%s", rid, pack, label);
    ui_log(line);
    g_orig_set_string_cstr(sprite, label);
    return 1;
}
/* END FX30 CL */

static void pilot_set_string_rid_hook(void *sprite, uint32_t rid)
{
    if (pilot_cl_render_rid(sprite, rid)) return;
#ifdef APPFW_ACC_SLOT_FN_LIST
    if (g_orig_set_string_cstr && fn_render_label(sprite, rid)) return;
#endif
    if (g_orig_set_string_cstr) {
        if (rid == PILOT_BUSY_MSG_RID && pilot_busy_is_active()) {
            char msg[160];
            pilot_busy_copy_text(msg, sizeof(msg));
            g_orig_set_string_cstr(sprite, msg);
            return;
        }
        if (rid == PILOT_RID_MENU_LABEL) {
            const char *t =
                (g_in_pilot_293 && g_active_page == &g_pilot_root_page &&
                 g_root_page_count > 1u)
                    ? g_menu_title_paged
                    : g_menu_title;
            g_orig_set_string_cstr(sprite, t);
            return;
        }
        if (rid == PILOT_RID_PAGE_TITLE) {
            const char *t = (g_detail_page && g_detail_page->title)
                                ? g_detail_page->title
                                : g_menu_title;
            g_orig_set_string_cstr(sprite, t);
            return;
        }
        if (rid == PILOT_RID_DETAIL_TOGGLE) {
            g_toggle_text_sprite = sprite;
            g_orig_set_string_cstr(sprite, g_toggle_string ? g_toggle_string : "");
            return;
        }
        if (rid == PILOT_RID_OPT_TITLE) {
            g_orig_set_string_cstr(sprite, g_opt_title_string ? g_opt_title_string : "");
            return;
        }
        if (rid >= PILOT_RID_OPT_CHOICE_BASE &&
            rid < PILOT_RID_OPT_CHOICE_BASE + PILOT_OPT_CHOICES_MAX) {
            const char *s = g_opt_choice_strings[rid - PILOT_RID_OPT_CHOICE_BASE];
            g_orig_set_string_cstr(sprite, s ? s : "");
            return;
        }
        if (rid >= PILOT_RID_LIST_VAL_BASE &&
            rid < PILOT_RID_LIST_VAL_BASE + PILOT_LIST_ITEMS_MAX) {
            uint32_t row = rid - PILOT_RID_LIST_VAL_BASE;
            g_list_val_sprites[row] = sprite;
            const char *s = g_list_val_strings[row];
            g_orig_set_string_cstr(sprite, s ? s : "");
            return;
        }
        if (rid >= PILOT_RID_SLOT_BASE &&
            rid < PILOT_RID_SLOT_BASE + PILOT_TEXT_SLOTS_MAX) {
            uint32_t slot = rid - PILOT_RID_SLOT_BASE;
            if (slot == 0u)
                g_status_text_sprite = sprite;
            else if (slot == 1u)
                g_desc_text_sprite = sprite;
            const char *s = g_slot_strings[slot];
            g_orig_set_string_cstr(sprite, s ? s : "");
            return;
        }
        if (rid >= PILOT_RID_LIST_ITEM_BASE &&
            rid < PILOT_RID_LIST_ITEM_BASE + PILOT_LIST_ITEMS_MAX) {
            uint32_t row = rid - PILOT_RID_LIST_ITEM_BASE;
            g_list_item_sprites[row] = sprite;
            const char *s = g_list_strings[row];
            g_orig_set_string_cstr(sprite, s ? s : "");
            return;
        }
        if (rid >= PILOT_RID_SUBITEM_BASE &&
            rid < PILOT_RID_SUBITEM_BASE + PILOT_SUBITEM_MAX) {
            const char *s = g_subitem_strings[rid - PILOT_RID_SUBITEM_BASE];
            g_orig_set_string_cstr(sprite, s ? s : "");
            return;
        }
        if (rid == PILOT_RID_EMPTY) {
            g_orig_set_string_cstr(sprite, "");
            return;
        }
        const char *ext_str = pilot_native_ext_lookup_rid(rid);
        if (ext_str) {
            g_orig_set_string_cstr(sprite, ext_str);
            return;
        }
        char ov[64];
        if (pilot_rid_override_lookup(rid, ov, sizeof(ov))) {
            g_orig_set_string_cstr(sprite, ov);
            return;
        }
    }
    if (g_orig_set_string_rid)
        g_orig_set_string_rid(sprite, rid);
}

static void pilot_1c3_view_update_hook(void *view, uint32_t flag)
{
    if (view && g_pilot_detail_active) {
        /* 0x28FCC74 copies *(uint8_t *)(view + 0x8FC) to widget[7]+0x3F and
         * widget[12]+0x341, which is the grayed-out/disabled visual state
         * (1 = disabled/gray, 0 = normal active style). Keep it 0 so the
         * toggle button renders with normal active appearance. */
        *((uint8_t *)view + 0x8FCu) = 0u;
    }
    if (g_orig_view_update_1c3)
        g_orig_view_update_1c3(view, flag);
}

static const PilotUiPage *resolve_detail_page_from_menu(int *is_pilot_ctx)
{
    typedef const uint32_t *(*get_id_ptr_fn)(void);
    get_id_ptr_fn get_grp =
        (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
    get_id_ptr_fn get_item =
        (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_ITEM_OFF);
    uint32_t cur_grp = get_grp ? *get_grp() : 0u;
    uint32_t cur_item = get_item ? *get_item() : 0u;

    char msg[96];
    snprintf(msg, sizeof(msg),
             "PILOT_UI_TRACE resolve_detail cur_grp=0x%x cur_item=0x%x in=%d",
             cur_grp, cur_item, g_in_pilot_293);
    ui_log(msg);

    const PilotUiPage *active = g_active_page ? g_active_page : &g_pilot_root_page;
    int pilot_item = (cur_item >= PILOT_ITEM_ID_BASE &&
                      cur_item < PILOT_ITEM_ID_BASE + active->component_count);
    int pilot_ctx = pilot_item || (cur_grp == PILOT_GROUP_ID) || g_in_pilot_293;
    if (is_pilot_ctx)
        *is_pilot_ctx = pilot_ctx;
    if (!pilot_ctx)
        return NULL;

    /* Item id 0x1F00+idx maps to the ACTIVE list page's component #idx. */
    if (pilot_item) {
        size_t idx = (size_t)(cur_item - PILOT_ITEM_ID_BASE);
        const PilotUiComponent *c = &active->components[idx];
        if (c->target_page)
            return resolve_page(c->target_page);
        if (active == &g_pilot_root_page && idx < PILOT_LIST_ITEMS_MAX) {
            if (g_root_row_kinds[idx] == PILOT_ROOT_ROW_VERSION)
                return &g_pilot_version_page;
            if (g_root_row_kinds[idx] == PILOT_ROOT_ROW_ERROR)
                return &g_manifest_error_page;
            if (g_root_row_kinds[idx] == PILOT_ROOT_ROW_DEBUG_DUMMY)
                return &g_debug_dummy_page;
            if (g_root_row_kinds[idx] == PILOT_ROOT_ROW_MODULE) {
                int mi = g_root_row_mod_idx[idx];
                if (mi >= 0 && (size_t)mi < g_mod_count)
                    return &g_modules_detail_pages[mi];
            }
        }
    }
    return &g_pilot_version_page;
}

static void *pilot_1c3_ctrl_factory_hook(void *buf, void *arg1, void *arg2,
                                         void *arg3, uint32_t arg4)
{
    int is_pilot = 0;
    const PilotUiPage *page = resolve_detail_page_from_menu(&is_pilot);
    if (!is_pilot || !page) {
        return g_orig_ctrl_factory_1c3(buf, arg1, arg2, arg3, arg4);
    }

    g_detail_page = page;
    bind_detail_page_to_layout(g_detail_page);
    ui_log("PILOT_UI_TRACE 1c3_ctrl_factory open_detail");
    if (g_in_pilot_293)
        g_pilot_detail_active = 1;

    uintptr_t ctrl_got = g_appfw_base + APPFW_GOT_CTRL_ITEMS_1C3;
    int patched =
        (patch_got_ptr(ctrl_got, g_orig_ctrl_items_1c3,
                       (uintptr_t)g_ctrl_items_1c3) == PILOT_STATUS_OK);
    if (!patched) {
        ui_log("PILOT_UI_ERR detail focus table patch failed");
        return NULL;
    }

    void *ret = g_orig_ctrl_factory_1c3(buf, arg1, arg2, arg3, arg4);

    if (patch_got_ptr(ctrl_got, (uintptr_t)g_ctrl_items_1c3,
                      g_orig_ctrl_items_1c3) != PILOT_STATUS_OK)
        ui_log("PILOT_UI_ERR detail focus table restore failed");
    pilot_log_detail_focus(ret, g_detail_has_toggle);

    return ret;
}

static void *pilot_1c3_view_factory_hook(void *buf, void *arg1, void *arg2,
                                         uint32_t pool_idx, uint32_t screen_id)
{
    (void)screen_id;
    int is_pilot = 0;
    const PilotUiPage *page = resolve_detail_page_from_menu(&is_pilot);
    if (!is_pilot || !page) {
        ui_log("PILOT_UI_TRACE 1c3_view_factory passthrough_non_pilot");
        return g_orig_view_factory_1c3(buf, arg1, arg2, pool_idx,
                                       PILOT_DETAIL_SCREEN_ID);
    }

    g_detail_page = page;
    g_toggle_text_sprite = NULL;
    g_status_text_sprite = NULL;
    g_desc_text_sprite = NULL;
    bind_detail_page_to_layout(g_detail_page);
    ui_log("PILOT_UI_TRACE 1c3_view_factory open_detail");
    if (g_in_pilot_293)
        g_pilot_detail_active = 1;

    uintptr_t layout_got = g_appfw_base + APPFW_GOT_LAYOUT_1C3;
    int patched =
        (patch_got_ptr(layout_got, g_orig_layout_1c3,
                       (uintptr_t)g_layout_1c3) == PILOT_STATUS_OK);

    void *ret = g_orig_view_factory_1c3(buf, arg1, arg2, pool_idx,
                                        PILOT_DETAIL_SCREEN_ID);

    if (patched)
        (void)patch_got_ptr(layout_got, (uintptr_t)g_layout_1c3,
                            g_orig_layout_1c3);

    g_active_1c3_view = ret;
    if (ret) {
        *((uint8_t *)ret + 0x8FCu) = 0u;
        uintptr_t *orig_vt = *(uintptr_t **)ret;
        if (!g_view_vtable_1c3_ready && orig_vt) {
            memcpy(g_view_vtable_1c3, orig_vt, sizeof(g_view_vtable_1c3));
            g_orig_view_update_1c3 = (view_update_fn)g_view_vtable_1c3[2];
            g_view_vtable_1c3[2] = (uintptr_t)pilot_1c3_view_update_hook;
            __atomic_store_n(&g_view_vtable_1c3_ready, 1, __ATOMIC_RELEASE);
        }
        if (__atomic_load_n(&g_view_vtable_1c3_ready, __ATOMIC_ACQUIRE))
            *(uintptr_t **)ret = g_view_vtable_1c3;
    }
    return ret;
}

static void pilot_apply_pending_list_page(void)
{
    if (!g_pending_list_page)
        return;
    g_active_page = resolve_page(g_pending_list_page);
    g_pending_list_page = NULL;
    g_page_stack_depth = (g_active_page == &g_pilot_root_page) ? 0 : 1;
    memset(g_list_item_sprites, 0, sizeof(g_list_item_sprites));
    bind_list_page_to_layout(g_active_page);
    if (!g_return_list_pending) {
        uint32_t *row_p = pilot_menu_id_ptr(APPFW_GET_SEL_ROW_OFF);
        uint32_t *item_p = pilot_menu_id_ptr(APPFW_GET_CUR_ITEM_OFF);
        if (row_p)
            *row_p = PILOT_ITEM_ID_BASE;
        if (item_p)
            *item_p = PILOT_ITEM_ID_BASE;
    }
}

static void pilot_293_view_update_hook(void *view, uint32_t flag)
{
    /* NOTE: previously this hook wrote a fixed group id into both the
     * view struct and the global current-group pointer every frame. On
     * camera that clobbered firmware's own screen-open transition when
     * the user pressed confirm while in=1 (row 0 never fired
     * 1c3_view_factory in that state, yet the same firmware handler
     * opened 1c3 correctly once in=0). The initial group alignment
     * performed once inside the 293 view factory is enough. Keep the
     * vtable slot patched so future per-frame state tracking can be
     * re-added safely, but do not touch view state here. */
    int refresh = (g_lang_list_dirty || g_lang_sprites_dirty) && view &&
                  view == g_active_293_view && g_in_pilot_293 && !g_pilot_2a7_active &&
                  !g_pilot_detail_active && g_active_page && pilot_current_group();
    if (refresh)
        pilot_refresh_language_rows();
    if (g_orig_view_update_293)
        g_orig_view_update_293(view, flag);
    if (refresh) {
        g_lang_sprites_dirty = 0;
        if (g_orig_set_string_cstr) {
            for (size_t i = 0; i < g_active_page->component_count && i < PILOT_LIST_ITEMS_MAX; ++i) {
                if (g_list_item_sprites[i])
                    g_orig_set_string_cstr(g_list_item_sprites[i],
                                           g_list_strings[i] ? g_list_strings[i] : "");
                if (g_list_val_sprites[i])
                    g_orig_set_string_cstr(g_list_val_sprites[i],
                                           g_list_val_strings[i] ? g_list_val_strings[i] : "");
            }
        }
        ui_log("PILOT_UI_LANG list_refreshed");
    }
}

static void *pilot_292_ctrl_factory_hook(void *buf, void *arg1, void *arg2,
                                         void *arg3, uint32_t arg4)
{
    /* Entering main menu (0x292) — e.g. pressing MENU from LiveView after
     * shutter-aborting out of 0x2A7/0x1C3, or backing out of 0x293 — always
     * invalidates any pending submenu return state so the next 0x293
     * ctrl_factory builds its focus tree for the full Pilot root. */
    pilot_clear_list_return();
    g_root_page_index = 0u;
    g_pending_list_page = NULL;
    g_pilot_detail_active = 0;
    g_pilot_2a7_active = 0;
    pilot_busy_reset_state();
    return g_orig_ctrl_factory_292(buf, arg1, arg2, arg3, arg4);
}

static void *pilot_293_ctrl_factory_hook(void *buf, void *arg1, void *arg2,
                                         void *arg3, uint32_t arg4)
{
    char msg[192];
    uintptr_t a2_vt = arg2 ? *(const uintptr_t *)arg2 : 0;
    uintptr_t a2_vt7 = a2_vt ? *(const uintptr_t *)(a2_vt + 56ull) : 0;
    snprintf(msg, sizeof(msg),
             "PILOT_UI_TRACE 293_ctrl_factory enter buf=%p a1=%p a2=%p(vt=0x%llx,vt7=0x%llx) a3=%p a4=%u",
             buf, arg1, arg2,
             (unsigned long long)(a2_vt ? a2_vt - g_appfw_base : 0),
             (unsigned long long)(a2_vt7 ? a2_vt7 - g_appfw_base : 0),
             arg3, arg4);
    ui_log(msg);

    /* Screen manager invokes ctrl_factory (and ctrl->on_enter 0x29EB2EC)
     * BEFORE view_factory.  Prepare the active page and descriptor layout
     * here when current group is PILOT_GROUP_ID so the controller constructor
     * and 0x29EB2EC see the up-to-date g_desc item table. */
    {
        typedef uint32_t *(*get_id_ptr_fn)(void);
        get_id_ptr_fn get_grp =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
        get_id_ptr_fn get_row =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_SEL_ROW_OFF);
        get_id_ptr_fn get_item =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_ITEM_OFF);
        uint32_t *grp_p = get_grp ? get_grp() : NULL;
        uint32_t *row_p = get_row ? get_row() : NULL;
        uint32_t *item_p = get_item ? get_item() : NULL;
        if (grp_p && *grp_p == PILOT_GROUP_ID) {
            int drill_down = (g_pending_list_page != NULL);
            int returning = (g_return_list_pending != 0);
            g_in_pilot_293 = 1;
            g_pilot_detail_active = 0;
            g_pilot_2a7_active = 0;
            if (g_pending_list_page) {
                g_active_page = resolve_page(g_pending_list_page);
                g_pending_list_page = NULL;
            } else if (returning && g_return_list_page) {
                g_active_page = resolve_page(g_return_list_page);
            } else {
                /* Fresh entry (e.g. from main menu 0x292 or after exiting via
                 * shutter to LiveView): reset to Pilot root page 0 BEFORE
                 * g_orig_ctrl_factory_293 builds the controller's focus tree,
                 * otherwise the focus tree keeps the stale page/submenu item
                 * count while the view renders page 0 / the full root list. */
                g_root_page_index = 0u;
                g_active_page = resolve_page(&g_pilot_root_page);
            }
            g_page_stack_depth = (g_active_page == &g_pilot_root_page) ? 0 : 1;
            memset(g_list_item_sprites, 0, sizeof(g_list_item_sprites));
            bind_list_page_to_layout(g_active_page);

            size_t count = g_active_page ? g_active_page->component_count : 0u;
            if (drill_down && !g_return_list_pending) {
                if (row_p)
                    *row_p = PILOT_ITEM_ID_BASE;
                if (item_p)
                    *item_p = PILOT_ITEM_ID_BASE;
            } else {
                uint32_t row_id = row_p ? *row_p : 0u;
                uint32_t item_id = item_p ? *item_p : 0u;
                int row_valid = (row_id >= PILOT_ITEM_ID_BASE &&
                                 row_id < PILOT_ITEM_ID_BASE + count);
                int item_valid = (item_id >= PILOT_ITEM_ID_BASE &&
                                  item_id < PILOT_ITEM_ID_BASE + count);
                if (!row_valid && item_valid && row_p)
                    *row_p = item_id;
                else if (!row_valid && !item_valid) {
                    if (row_p)
                        *row_p = PILOT_ITEM_ID_BASE;
                    if (item_p)
                        *item_p = PILOT_ITEM_ID_BASE;
                }
            }
        }
    }

    void *ret = g_orig_ctrl_factory_293(buf, arg1, arg2, arg3, arg4);
    if (pilot_current_group() && !pilot_attach_list_lifecycle(ret))
        return NULL;
    g_active_293_ctrl = ret;
    ui_log("PILOT_UI_TRACE 293_ctrl_factory ok");
    return ret;
}

static void *pilot_293_view_factory_hook(void *buf, void *arg1, void *arg2,
                                         uint32_t pool_idx, uint32_t screen_id)
{
    char msg[128];
    snprintf(msg, sizeof(msg),
             "PILOT_UI_TRACE 293_factory enter buf=%p pool=%u sid=0x%x",
             buf, pool_idx, screen_id);
    ui_log(msg);

    /* Guard: only enter Pilot mode when the navigating source is Pilot's own
     * group.  If another firmware feature (e.g. function-assignment picker)
     * opens screen 0x293, the current group will NOT be PILOT_GROUP_ID and we
     * must passthrough to avoid hijacking that feature's layout and actions. */
    {
        typedef uint32_t *(*get_id_ptr_fn)(void);
        get_id_ptr_fn get_grp =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
        uint32_t *grp_p = get_grp ? get_grp() : NULL;
        if (!grp_p || *grp_p != PILOT_GROUP_ID) {
            snprintf(msg, sizeof(msg),
                     "PILOT_UI_TRACE 293_factory non_pilot_grp=0x%x passthrough",
                     grp_p ? *grp_p : 0u);
            ui_log(msg);
            return g_orig_view_factory_293(buf, arg1, arg2, pool_idx,
                                           PILOT_LIST_SCREEN_ID);
        }
    }

    g_in_pilot_293 = 1;
    g_pilot_detail_active = 0;
    g_pilot_2a7_active = 0;
    if (g_pending_list_page || !g_active_page) {
        g_active_page = resolve_page(g_pending_list_page ? g_pending_list_page
                                                         : &g_pilot_root_page);
        g_pending_list_page = NULL;
        g_page_stack_depth = (g_active_page == &g_pilot_root_page) ? 0 : 1;
        memset(g_list_item_sprites, 0, sizeof(g_list_item_sprites));
        bind_list_page_to_layout(g_active_page);
    }
    /* Synchronize sel_row (0x2F73228) and cur_item (0x2F73278) without
     * clobbering the selection that ctrl->on_enter (0x29EB2EC) just set.
     * Note: 0x29EB2EC runs BEFORE view_factory!
     * - On entry from 0x292 (main menu), 0x29EB2EC focuses row 0 and writes
     *   0x1F00 to cur_item (*item_p), but leaves sel_row (*row_p) untouched.
     * - On return from 0x1C3 (detail page), 0x29EB2EC restores focus from
     *   sel_row (*row_p) and writes it to cur_item (*item_p).
     * Unconditionally resetting *row_p and *item_p to 0x1F00 here previously
     * wiped the restored selection after every 0x1C3 return, causing the
     * second consecutive detail entry to reset to the first row. */
    {
        typedef uint32_t *(*get_id_ptr_fn)(void);
        get_id_ptr_fn get_grp =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
        get_id_ptr_fn get_row =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_SEL_ROW_OFF);
        get_id_ptr_fn get_item =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_ITEM_OFF);
        uint32_t *grp_p = get_grp ? get_grp() : NULL;
        uint32_t *row_p = get_row ? get_row() : NULL;
        uint32_t *item_p = get_item ? get_item() : NULL;
        if (grp_p)
            *grp_p = PILOT_GROUP_ID;

        size_t count = g_active_page ? g_active_page->component_count : 0u;
        uint32_t item_id = item_p ? *item_p : 0u;
        uint32_t row_id = row_p ? *row_p : 0u;
        int item_valid = (item_id >= PILOT_ITEM_ID_BASE &&
                          item_id < PILOT_ITEM_ID_BASE + count);
        int row_valid = (row_id >= PILOT_ITEM_ID_BASE &&
                         row_id < PILOT_ITEM_ID_BASE + count);
        uint32_t sync_id = item_valid ? item_id
                                      : (row_valid ? row_id : PILOT_ITEM_ID_BASE);
        if (row_p)
            *row_p = sync_id;
        if (item_p)
            *item_p = sync_id;
    }

    uintptr_t layout_got = g_appfw_base + APPFW_GOT_LAYOUT_293;
    int patched =
        (patch_got_ptr(layout_got, g_orig_layout_293,
                       (uintptr_t)g_layout_293) == PILOT_STATUS_OK);

    memset(g_list_item_sprites, 0, sizeof(g_list_item_sprites));
    memset(g_list_val_sprites, 0, sizeof(g_list_val_sprites));
    void *ret = g_orig_view_factory_293(buf, arg1, arg2, pool_idx,
                                        PILOT_LIST_SCREEN_ID);

    if (patched)
        (void)patch_got_ptr(layout_got, (uintptr_t)g_layout_293,
                            g_orig_layout_293);

    ui_log("PILOT_UI_TRACE 293_factory orig_done");
    g_active_293_view = ret;
    if (ret) {
        uintptr_t *orig_vt = *(uintptr_t **)ret;
        if (!g_view_vtable_293_ready && orig_vt) {
            memcpy(g_view_vtable_293, orig_vt, sizeof(g_view_vtable_293));
            g_orig_view_update_293 = (view_update_fn)g_view_vtable_293[2];
            g_view_vtable_293[2] = (uintptr_t)pilot_293_view_update_hook;
            __atomic_store_n(&g_view_vtable_293_ready, 1, __ATOMIC_RELEASE);
        }
        if (__atomic_load_n(&g_view_vtable_293_ready, __ATOMIC_ACQUIRE))
            *(uintptr_t **)ret = g_view_vtable_293;
    }
    ui_log("PILOT_UI_TRACE 293_factory ok");
    return ret;
}

