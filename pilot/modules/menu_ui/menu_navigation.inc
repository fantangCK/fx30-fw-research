/* Included as one translation unit; split for maintenance only. */
static void reset_pilot_293_state(void)
{
    pilot_clear_list_return();
    g_page_stack_depth = 0;
    g_opt_sub_depth = 0;
    g_root_page_index = 0u;
    g_active_page = &g_pilot_root_page;
    g_pending_list_page = NULL;
    g_active_293_view = NULL;
    g_active_293_ctrl = NULL;
    g_active_1c3_view = NULL;
    g_toggle_text_sprite = NULL;
    g_status_text_sprite = NULL;
    g_desc_text_sprite = NULL;
    memset(g_list_item_sprites, 0, sizeof(g_list_item_sprites));
    g_in_pilot_293 = 0;
    g_pilot_detail_active = 0;
    g_pilot_2a7_active = 0;
    pilot_busy_reset_state();
    g_detail_has_toggle = 0;
    g_detail_module_index = -1;
    g_saved_root_item = PILOT_ITEM_ID_BASE;
}

static int is_pilot_item_id(uint32_t id)
{
    return (id >= PILOT_ITEM_ID_BASE &&
            id < PILOT_ITEM_ID_BASE + PILOT_LIST_ITEMS_MAX) ||
           (id >= PILOT_SUBITEM_ID_BASE &&
            id < PILOT_SUBITEM_ID_BASE + PILOT_SUBITEM_MAX);
}

/* Component-owned ENTER: the native confirm decides branch-vs-leaf purely via
 * the GLOBAL is_nav(id) table (0x22DC8BC, keyed by numeric id only — it never
 * sees our view).  Our row ids (0x1F00..) collide with native SETTING ids, so
 * is_nav(0x1F00) returns "branch" and native re-opens 0x293 instead of the
 * detail.  Rather than dodge ids or rebuild the compiled-in setting registry,
 * we consume the ENTER ourselves and drive firmware's own leaf-open primitive
 * generic_open(0x29EAB8C) with the target screen we chose from OUR page model.
 * generic_open dispatches the per-view model *(ctrl+0x11b28) which presents the
 * sid through the page table — i.e. exactly our already-hooked 0x1c3/0x293
 * factories render.  Foreign (non-Pilot) ids still pass through to native. */
static int pilot_reopen_opt_page(void *ctrl, size_t mod_idx, uint32_t focus_item)
{
    if (!ctrl || !g_appfw_base || mod_idx >= g_mod_count)
        return 0;
    generic_open_fn go =
        (generic_open_fn)(g_appfw_base + APPFW_293_GENERIC_OPEN_OFF);
    if (!go)
        return 0;

    g_pending_list_page = &g_mod_opt_pages[mod_idx];
    g_page_stack_depth = 1;
    g_return_list_page = &g_mod_opt_pages[mod_idx];
    g_return_list_item = focus_item;
    g_return_list_pending = 1;

    uint32_t a[4] = { PILOT_LIST_SCREEN_ID, 0u, 0u, 0u };
    uint32_t b[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    uint32_t c[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    go(ctrl, a, b, c);
    return 1;
}

static int pilot_reopen_root_page(void *ctrl, uint32_t focus_item)
{
    if (!ctrl || !g_appfw_base)
        return 0;
    generic_open_fn go =
        (generic_open_fn)(g_appfw_base + APPFW_293_GENERIC_OPEN_OFF);
    if (!go)
        return 0;

    g_opt_sub_depth = 0;
    g_pending_list_page = &g_pilot_root_page;
    g_page_stack_depth = 0;
    g_return_list_page = &g_pilot_root_page;
    g_return_list_item = focus_item;
    g_return_list_pending = 1;

    uint32_t a[4] = { PILOT_LIST_SCREEN_ID, 0u, 0u, 0u };
    uint32_t b[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    uint32_t c[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    go(ctrl, a, b, c);
    return 1;
}

static int pilot_pop_to_root_list(void *ctrl)
{
    ui_log("PILOT_UI_DBG pop_to_root sid=0x293");
    return pilot_reopen_root_page(ctrl, g_saved_root_item);
}

static void pilot_2a7_apply_selection(uint32_t choice_index)
{
    size_t mod_idx = g_pilot_2a7_mod_idx;
    size_t row_idx = g_pilot_2a7_row_idx;
    if (mod_idx >= g_mod_count)
        return;

    PilotUiOption *opts = NULL;
    size_t opt_cnt = 0u;
    if (!active_opt_array(mod_idx, &opts, &opt_cnt) || row_idx >= opt_cnt)
        return;
    PilotUiOption *opt = &opts[row_idx];
    if (!pilot_apply_choice(opt, choice_index))
        return;
    PilotOptionText text = pilot_resolve_option_text(mod_idx, row_idx, opt);
    if (row_idx < PILOT_SUBITEM_MAX) {
        format_option_list_value(g_active_opt_values[row_idx],
                                 sizeof(g_active_opt_values[row_idx]),
                                 mod_idx, row_idx,
                                 opt);
        g_list_val_strings[row_idx] = g_active_opt_values[row_idx];
    }
    char msg[160];
    snprintf(msg, sizeof(msg), "PILOT_UI_2A7_SET mod=%s opt=%s val=%d",
             g_mod_names[mod_idx],
             text.label ? text.label : (opt->label ? opt->label : "?"),
             opt->value);
    ui_log(msg);
}

static int pilot_open_2a7_picker(void *ctrl, size_t mod_idx, size_t row_idx,
                                 const char *title,
                                 const char *const *choices, size_t count,
                                 uint32_t current_index)
{
    if (!ctrl || !g_appfw_base || !g_orig_2a7_confirm || count == 0u)
        return 0;
    generic_open_fn go =
        (generic_open_fn)(g_appfw_base + APPFW_293_GENERIC_OPEN_OFF);
    if (!go)
        return 0;

    fn_picker = NULL;
    pilot_2a7_prepare_choices(title, choices, count, current_index);
    g_pilot_2a7_mod_idx = mod_idx;
    g_pilot_2a7_row_idx = row_idx;
    g_pilot_2a7_active = 1;
    pilot_save_list_return(ctrl, PILOT_ITEM_ID_BASE + (uint32_t)row_idx);

    uint32_t *item_p = pilot_menu_id_ptr(APPFW_GET_CUR_ITEM_OFF);
    if (item_p)
        *item_p = PILOT_OPT_GROUP_ID;

    uint32_t a[4] = { PILOT_OPT_SCREEN_ID, 0u, 0u, 0u };
    uint32_t b[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    uint32_t c[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    ui_log("PILOT_UI_DBG open_2a7_picker sid=0x2a7");
    go(ctrl, a, b, c);
    return 1;
}

static int pilot_handle_opt_list_click(void *ctrl, size_t row_idx)
{
    if (!g_active_page || g_active_page == &g_pilot_root_page ||
        row_idx >= g_active_page->component_count)
        return 0;

    size_t mod_idx = (size_t)(uintptr_t)g_active_page->user_data;
    if (mod_idx >= g_mod_count)
        return 0;

    const PilotUiComponent *c = &g_active_page->components[row_idx];
    if (c->kind == PILOT_UI_COMP_SUBMENU && c->target_page)
        return 0; /* e.g. Module Info -> fall through to generic_open(0x1C3) */

    if (c->kind == PILOT_UI_COMP_TEXT) {
        return pilot_pop_to_root_list(ctrl);
    }

    if (c->kind != PILOT_UI_COMP_TOGGLE)
        return 0;

    const PilotMenuStrings *s = ui_str();
    const char *on_off_choices[2] = { s->toggle_on, s->toggle_off };

    PilotUiOption *opts = NULL;
    size_t opt_cnt = 0u;
    if (!active_opt_array(mod_idx, &opts, &opt_cnt) || row_idx >= opt_cnt)
        return 1;
    PilotUiOption *opt = &opts[row_idx];
    PilotOptionText text = pilot_resolve_option_text(mod_idx, row_idx, opt);
    if (opt->kind == PILOT_UI_OPT_SUBMENU && opt->sub_options && opt->sub_count > 0u) {
        if (g_opt_sub_depth < (int)PILOT_OPT_SUB_STACK_MAX) {
            g_opt_sub_mod_idx = mod_idx;
            g_opt_sub_row_path[g_opt_sub_depth] = row_idx;
            g_opt_sub_opts[g_opt_sub_depth] = opt->sub_options;
            g_opt_sub_counts[g_opt_sub_depth] = opt->sub_count;
            g_opt_sub_titles[g_opt_sub_depth] = text.label ? text.label : "Submenu";
            g_opt_sub_ret_item[g_opt_sub_depth] = PILOT_ITEM_ID_BASE + (uint32_t)row_idx;
            ++g_opt_sub_depth;
            (void)pilot_reopen_opt_page(ctrl, mod_idx, PILOT_ITEM_ID_BASE);
        }
        return 1;
    }
    if (opt->kind == PILOT_UI_OPT_BOOL) {
        uint32_t cur = opt->value ? 0u : 1u;
        if (pilot_open_2a7_picker(ctrl, mod_idx, row_idx,
                                  text.label ? text.label : s->option_default,
                                  on_off_choices, 2u, cur))
            return 1;
        opt->value = opt->value ? 0 : 1;
    } else if (opt->kind == PILOT_UI_OPT_ENUM && opt->choice_count > 0u) {
        uint32_t cur = (opt->value >= 0 && (size_t)opt->value < opt->choice_count)
                           ? (uint32_t)opt->value
                           : 0u;
        if (pilot_open_2a7_picker(ctrl, mod_idx, row_idx,
                                  text.label ? text.label : s->option_default,
                                  text.choices, opt->choice_count, cur))
            return 1;
        opt->value = (int32_t)(((size_t)cur + 1u) % opt->choice_count);
    } else {
        opt->value += 1;
    }
    if (opt->on_change)
        opt->on_change(opt, opt->user);
    if (g_lang_list_dirty) {
        pilot_refresh_language_rows();
        if (g_active_293_view)
            pilot_293_view_update_hook(g_active_293_view, 1u);
        return 1;
    }
    if (row_idx < PILOT_SUBITEM_MAX) {
        format_option_list_value(g_active_opt_values[row_idx],
                                 sizeof(g_active_opt_values[row_idx]),
                                 mod_idx, row_idx,
                                 opt);
        g_list_val_strings[row_idx] = g_active_opt_values[row_idx];
    }

    char msg[160];
    snprintf(msg, sizeof(msg), "PILOT_UI_OPT_ACT mod=%s opt=%s val=%d",
             g_mod_names[mod_idx],
             text.label ? text.label : (opt->label ? opt->label : "?"),
             opt->value);
    ui_log(msg);

    if (g_orig_set_string_cstr && g_list_val_sprites[row_idx])
        g_orig_set_string_cstr(g_list_val_sprites[row_idx],
                               g_list_val_strings[row_idx]);
    if (g_active_293_view && g_orig_view_update_293)
        g_orig_view_update_293(g_active_293_view, 1u);
    return 1;
}

static int pilot_open_focused_item(void *ctrl)
{
    char msg[160];
    if (!g_in_pilot_293 || !g_appfw_base || !ctrl) {
        ui_log("PILOT_UI_DBG pilot_open skip");
        return 0;
    }

    /* Live truth-source guard: only act when the firmware's current group is
     * actually Pilot's.  g_in_pilot_293 is sticky (set by the view factory);
     * gating on the live group too means a lingering flag can never hijack a
     * foreign native setting whose id collides with our 0x1F00 row space. */
    {
        typedef uint32_t *(*get_grp_ptr_fn)(void);
        get_grp_ptr_fn get_grp =
            (get_grp_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
        uint32_t *grp_p = get_grp ? get_grp() : NULL;
        if (!grp_p || *grp_p != PILOT_GROUP_ID) {
            snprintf(msg, sizeof(msg),
                     "PILOT_UI_DBG pilot_open foreign_grp=0x%x passthrough",
                     grp_p ? *grp_p : 0u);
            ui_log(msg);
            return 0;
        }
    }

    typedef const uint32_t *(*get_id_ptr_fn)(void);
    get_id_ptr_fn get_focused =
        (get_id_ptr_fn)(g_appfw_base + APPFW_293_GET_FOCUSED_ITEM_OFF);
    if (!get_focused) {
        ui_log("PILOT_UI_DBG pilot_open no_get_focused");
        return 0;
    }
    const uint32_t *focused = get_focused();
    uint32_t item_id = focused ? *focused : 0u;

    if (!is_pilot_item_id(item_id)) {
        snprintf(msg, sizeof(msg),
                 "PILOT_UI_DBG pilot_open foreign=0x%x passthrough", item_id);
        ui_log(msg);
        return 0;
    }

    /* Anchor both sel_row (0x2F73228, read by 0x29EB2EC on return from 0x1C3)
     * and cur_item (0x2F73278, read by resolve_detail_page_from_menu) to the
     * focused item_id before opening the child screen. */
    {
        typedef uint32_t *(*get_mut_id_ptr_fn)(void);
        get_mut_id_ptr_fn get_row =
            (get_mut_id_ptr_fn)(g_appfw_base + APPFW_GET_SEL_ROW_OFF);
        get_mut_id_ptr_fn get_item =
            (get_mut_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_ITEM_OFF);
        uint32_t *row_p = get_row ? get_row() : NULL;
        uint32_t *item_p = get_item ? get_item() : NULL;
        if (row_p)
            *row_p = item_id;
        if (item_p)
            *item_p = item_id;
    }

    /* Handle Prev/Next pagination rows on the Pilot root list page. */
    if ((!g_active_page || g_active_page == &g_pilot_root_page) &&
        item_id >= PILOT_ITEM_ID_BASE &&
        item_id < PILOT_ITEM_ID_BASE + g_pilot_root_page.component_count) {
        size_t row = (size_t)(item_id - PILOT_ITEM_ID_BASE);
        if (g_root_row_kinds[row] == PILOT_ROOT_ROW_NEXT_PAGE &&
            g_root_page_index + 1u < g_root_page_count) {
            ++g_root_page_index;
            snprintf(msg, sizeof(msg), "PILOT_UI_PAGE next=%zu/%zu",
                     g_root_page_index + 1u, g_root_page_count);
            ui_log(msg);
            return pilot_reopen_root_page(ctrl, PILOT_ITEM_ID_BASE);
        }
        if (g_root_row_kinds[row] == PILOT_ROOT_ROW_PREV_PAGE &&
            g_root_page_index > 0u) {
            --g_root_page_index;
            snprintf(msg, sizeof(msg), "PILOT_UI_PAGE prev=%zu/%zu",
                     g_root_page_index + 1u, g_root_page_count);
            ui_log(msg);
            return pilot_reopen_root_page(ctrl, PILOT_ITEM_ID_BASE);
        }
    }

    /* In a module's native 0x293 option list, handle inline toggle/enum/action
     * and Back rows directly without leaving the 0x293 list screen. */
    if (g_active_page && g_active_page != &g_pilot_root_page &&
        item_id >= PILOT_ITEM_ID_BASE &&
        item_id < PILOT_ITEM_ID_BASE + g_active_page->component_count) {
        size_t row_idx = (size_t)(item_id - PILOT_ITEM_ID_BASE);
        if (pilot_handle_opt_list_click(ctrl, row_idx))
            return 1;
    }

    /* Choose the target screen from OUR model, not from is_nav/resolve. */
    int is_pilot = 0;
    const PilotUiPage *page = resolve_detail_page_from_menu(&is_pilot);
    uint32_t sid;
    if (page && page->kind == PILOT_UI_PAGE_LIST) {
        sid = PILOT_LIST_SCREEN_ID;   /* drill down: 0x293 factory renders it */
        g_saved_root_item = item_id;
        g_page_stack_depth = 1;
        g_pending_list_page = page;
        pilot_clear_list_return();
    } else {
        sid = PILOT_DETAIL_SCREEN_ID; /* 0x1c3 factory binds from cur_item */
        pilot_save_list_return(ctrl, item_id);
    }

    generic_open_fn go =
        (generic_open_fn)(g_appfw_base + APPFW_293_GENERIC_OPEN_OFF);
    if (!go) {
        ui_log("PILOT_UI_DBG pilot_open no_generic_open");
        g_pending_list_page = NULL;
        return 0;
    }

    /* Native leaf-open marshalling: three arg structs, each with a u32 key at
     * +0.  The first carries the screen id to present; the other two carry the
     * 0x42b sentinel meaning "no second/third screen".  Buffers are zero-filled
     * beyond +0 to match what native leaves there. */
    uint32_t a[4] = { sid, 0u, 0u, 0u };
    uint32_t b[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    uint32_t c[4] = { PILOT_GENERIC_OPEN_SKIP, 0u, 0u, 0u };
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG pilot_open item=0x%x sid=0x%x",
             item_id, sid);
    ui_log(msg);

    go(ctrl, a, b, c);
    return 1;
}

static uint32_t pilot_btn_confirm(void *ctrl, void *ev)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_confirm in=%d view=%p", g_in_pilot_293, g_active_293_view);
    ui_log(msg);
    if (g_in_pilot_293 && g_active_293_view) {
        /* Consume ENTER for Pilot rows via our own generic_open call, bypassing
         * the global is_nav(id) gate that re-opens 0x293 for our colliding ids. */
        if (pilot_open_focused_item(ctrl)) {
            ui_log("PILOT_UI_DBG btn_confirm consumed");
            return 1u;
        }
        ui_log("PILOT_UI_DBG btn_confirm fallthrough");
    }
    uint32_t r = g_orig_btn_confirm ? g_orig_btn_confirm(ctrl, ev) : 1u;
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_confirm orig=0x%x", r);
    ui_log(msg);
    return r;
}

static uint32_t pilot_btn_right(void *ctrl, void *ev)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_right in=%d view=%p", g_in_pilot_293, g_active_293_view);
    ui_log(msg);
    /* RIGHT is a MOVE, not an ENTER: the native handler (0x29eb148) is just
     * cursor_next on ctrl+0x11b38 (bl 0x2185b98).  Let it run untouched so row
     * navigation works; ENTER (detail open) is handled solely by CONFIRM. */
    uint32_t r = g_orig_btn_right ? g_orig_btn_right(ctrl, ev) : 1u;
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_right orig=0x%x", r);
    ui_log(msg);
    return r;
}

static uint32_t pilot_btn_left(void *ctrl, void *ev)
{
    char msg[96];
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_left in=%d view=%p", g_in_pilot_293, g_active_293_view);
    ui_log(msg);
    /* LEFT is a MOVE, not an exit: the native handler (0x29eb0c8) is just
     * cursor_prev on ctrl+0x11b38 (bl 0x2185b00), the mirror of RIGHT's
     * cursor_next.  Let it run untouched so row navigation works.  Resetting
     * pilot state here wiped g_in_pilot_293/g_active_293_view on every LEFT,
     * which desynced the list selection after returning from a detail popup
     * and made the next CONFIRM fall through to native (version popup). */
    uint32_t r = g_orig_btn_left ? g_orig_btn_left(ctrl, ev) : 1u;
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG btn_left orig=0x%x", r);
    ui_log(msg);
    return r;
}

static uint32_t pilot_1c3_confirm_hook(void *ctrl, void *ev)
{
    if (g_pilot_detail_active && g_detail_has_toggle && ctrl && g_appfw_base) {
        void *cursor = (uint8_t *)ctrl + APPFW_293_CURSOR_OBJ_OFF;
        uint32_t index = ((pilot_cursor_index_fn)(g_appfw_base +
                           APPFW_CURSOR_GET_INDEX_OFF))(cursor);
        if (index == 7u) {
            if (g_detail_module_index >= 0 &&
                (size_t)g_detail_module_index < g_mod_count) {
                size_t idx = (size_t)g_detail_module_index;
                if (!g_mod_enabled[idx]) {
                    size_t enabled_count = 0u;
                    for (size_t k = 0; k < g_mod_count; ++k) {
                        if (g_mod_enabled[k])
                            ++enabled_count;
                    }
                    const char *error = NULL;
                    if (enabled_count >= PILOT_MODULE_ACTIVE_MAX) {
                        ui_log("PILOT_UI_ERR active module limit (32) reached; toggle blocked");
                        error = ui_str()->active_limit_msg;
                    } else if (!module_budget_allows_enable(idx)) {
                        error = ui_str()->size_error_msg;
                    }
                    if (error) {
                        g_slot_strings[0] = error;
                        if (g_orig_set_string_cstr && g_status_text_sprite)
                            g_orig_set_string_cstr(g_status_text_sprite, error);
                        if (g_active_1c3_view && g_orig_view_update_1c3)
                            g_orig_view_update_1c3(g_active_1c3_view, 1u);
                        return 1u;
                    }
                }
                g_mod_enabled[idx] = !g_mod_enabled[idx];
                int saved = write_modules_json_fsys();
                if (!saved) {
                    g_mod_enabled[idx] = !g_mod_enabled[idx];
                    ui_log("PILOT_UI_ERR modules.json write failed; toggle reverted");
                    return 1u;
                }
                refresh_module_ui_strings(idx);
                g_toggle_string = g_mod_toggle_bufs[idx];
                g_slot_strings[0] = g_mod_status_bufs[idx];
                const char *en_val = g_mod_enabled[idx]
                                         ? ui_str()->toggle_on
                                         : ui_str()->toggle_off;
                for (size_t r = 0; r < g_pilot_root_page.component_count && r < PILOT_LIST_ITEMS_MAX; ++r) {
                    if (g_root_row_kinds[r] == PILOT_ROOT_ROW_MODULE &&
                        g_root_row_mod_idx[r] == (int)idx) {
                        g_root_components[r].value = en_val;
                        if (g_active_page == &g_pilot_root_page)
                            g_list_val_strings[r] = en_val;
                        break;
                    }
                }
                if (g_active_page == &g_mod_opt_pages[idx] &&
                    g_mod_opt_pages[idx].component_count > 0u) {
                    size_t last = g_mod_opt_pages[idx].component_count - 1u;
                    if (last < PILOT_SUBITEM_MAX) {
                        g_active_opt_comps[last].value = en_val;
                        g_list_val_strings[last] = en_val;
                    }
                }
                if (g_orig_set_string_cstr) {
                    if (g_toggle_text_sprite)
                        g_orig_set_string_cstr(g_toggle_text_sprite,
                                               g_toggle_string);
                    if (g_status_text_sprite)
                        g_orig_set_string_cstr(g_status_text_sprite,
                                               g_mod_status_bufs[idx]);
                }
                if (g_active_1c3_view && g_orig_view_update_1c3)
                    g_orig_view_update_1c3(g_active_1c3_view, 1u);
                char msg[160];
                snprintf(msg, sizeof(msg),
                         "PILOT_UI_TOGGLE idx=%zu mod=%s enabled=%d saved=1",
                         idx, g_mod_names[idx], g_mod_enabled[idx]);
                ui_log(msg);
            }
            return 1u;
        }
    }
    return g_orig_1c3_confirm ? g_orig_1c3_confirm(ctrl, ev) : 1u;
}

static uint32_t pilot_btn_back_common(void *ctrl, void *ev,
                                      ctrl_event_fn orig_fn, const char *tag)
{
    char msg[112];
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG %s in=%d depth=%d view=%p",
             tag, g_in_pilot_293, g_page_stack_depth, g_active_293_view);
    ui_log(msg);
    if (g_in_pilot_293 && !g_pilot_detail_active && g_page_stack_depth > 0 &&
        pilot_current_group()) {
        if (g_opt_sub_depth > 0) {
            --g_opt_sub_depth;
            if (pilot_reopen_opt_page(ctrl, g_opt_sub_mod_idx,
                                      g_opt_sub_ret_item[g_opt_sub_depth])) {
                snprintf(msg, sizeof(msg), "PILOT_UI_DBG %s popped_sub depth=%d",
                         tag, g_opt_sub_depth);
                ui_log(msg);
                return 1u;
            }
        }
        if (pilot_pop_to_root_list(ctrl)) {
            snprintf(msg, sizeof(msg), "PILOT_UI_DBG %s popped_to_root", tag);
            ui_log(msg);
            return 1u;
        }
    }
    uint32_t r = orig_fn ? orig_fn(ctrl, ev) : 1u;
    /* BACK is the screen-pop key (0x29ebb1c / 0x29ec030): it closes a detail
     * popup OR exits the list to the native menu. Only the latter leaves Pilot.
     * Detect it from the LIVE current-group truth-source after the native pop. */
    if (g_in_pilot_293) {
        typedef uint32_t *(*get_id_ptr_fn)(void);
        get_id_ptr_fn get_grp =
            (get_id_ptr_fn)(g_appfw_base + APPFW_GET_CUR_GROUP_OFF);
        uint32_t *grp_p = get_grp ? get_grp() : NULL;
        uint32_t grp = grp_p ? *grp_p : 0u;
        if (grp != PILOT_GROUP_ID) {
            snprintf(msg, sizeof(msg),
                     "PILOT_UI_DBG %s exit grp=0x%x reset", tag, grp);
            ui_log(msg);
            reset_pilot_293_state();
        } else {
            snprintf(msg, sizeof(msg), "PILOT_UI_DBG %s stay grp=0x535", tag);
            ui_log(msg);
        }
    }
    snprintf(msg, sizeof(msg), "PILOT_UI_DBG %s orig=0x%x", tag, r);
    ui_log(msg);
    return r;
}

static uint32_t pilot_btn_back(void *ctrl, void *ev)
{
    return pilot_btn_back_common(ctrl, ev, g_orig_btn_back, "btn_back");
}

static uint32_t pilot_btn_back2(void *ctrl, void *ev)
{
    return pilot_btn_back_common(ctrl, ev, g_orig_btn_back2, "btn_back2");
}

