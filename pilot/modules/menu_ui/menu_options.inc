/* Included as one translation unit; split for maintenance only. */
static void menu_sync_test_lang(void);
static const PilotUiPage *build_module_opt_list_page(void *user);
static void on_lang_option_changed(PilotUiOption *opt, void *user);
#ifdef PILOT_MENU_DEBUG_FILL
static void on_debug_fill_changed(PilotUiOption *opt, void *user);
#define MENU_OPTION_COUNT 2u
#else
#define MENU_OPTION_COUNT 1u
#endif

static PilotUiOption g_menu_ui_options[2] = {
    {
        .label = "Language",
        .kind = PILOT_UI_OPT_ENUM,
        .value = PILOT_LANG_EN,
        .choices = k_pilot_lang_names,
        .choice_count = PILOT_LANG_COUNT,
        .on_change = on_lang_option_changed,
        .fn_id = 1,
        .fn_format = PILOT_FN_FORMAT_LANGUAGE,
    },
#ifdef PILOT_MENU_DEBUG_FILL
    {
        .label = "Debug: Fill 64 Mods",
        .kind = PILOT_UI_OPT_BOOL,
        .value = 0,
        .on_change = on_debug_fill_changed,
    },
#endif
};

static const PilotUiOptionText k_menu_ui_en_texts[2] = {
    { .label = "Language", .choices = k_pilot_lang_names },
#ifdef PILOT_MENU_DEBUG_FILL
    { .label = "Debug: Fill 64 Mods" },
#endif
};

static const PilotUiOptionText k_menu_ui_zh_texts[2] = {
    { .label = "语言", .choices = k_pilot_lang_names },
#ifdef PILOT_MENU_DEBUG_FILL
    { .label = "调试: 填充至 64 项" },
#endif
};

static const PilotUiLangTexts k_menu_ui_langs[PILOT_LANG_COUNT] = {
    [PILOT_LANG_EN] = {
        .language = "en",
        .items = k_menu_ui_en_texts,
        .item_count = MENU_OPTION_COUNT,
    },
    [PILOT_LANG_ZH] = {
        .language = "zh",
        .items = k_menu_ui_zh_texts,
        .item_count = MENU_OPTION_COUNT,
    },
};

static const PilotUiMenuSpec k_menu_ui_spec = {
    .struct_size = sizeof(PilotUiMenuSpec),
    .options = g_menu_ui_options,
    .option_count = MENU_OPTION_COUNT,
    .langs = k_menu_ui_langs,
    .lang_count = PILOT_LANG_COUNT,
};

#ifdef PILOT_MENU_DEBUG_FILL
static void on_debug_fill_changed(PilotUiOption *opt, void *user)
{
    (void)user;
    g_debug_fill_enabled = (opt && opt->value != 0) ? 1 : 0;
    char msg[72];
    snprintf(msg, sizeof(msg), "PILOT_UI_DEBUG_FILL enabled=%d mods=%zu",
             g_debug_fill_enabled, g_mod_count);
    ui_log(msg);
}

#endif

static void refresh_all_ui_language(void)
{
    menu_ensure_reg_hooks();
    menu_sync_test_lang();
    const PilotUiRegistryOps *ops = reg_active_ops();
    const PilotMenuStrings *s = ui_str();
    g_pilot_version_page.title = s->version_title;
    g_manifest_error_page.title = s->manifest_error_title;
    g_manifest_error_components[0].label = s->manifest_error_desc;
    g_debug_dummy_page.title = s->debug_dummy_title;
    g_debug_dummy_components[0].label = s->debug_dummy_desc;
    g_menu_ui_options[0].value = (int32_t)g_menu_lang;
#ifdef PILOT_MENU_DEBUG_FILL
    g_menu_ui_options[1].value = g_debug_fill_enabled ? 1 : 0;
#endif

    for (size_t i = 0; i < g_mod_count && i < PILOT_MODULE_CATALOG_MAX; ++i) {
        char meta_title[64];
        char meta_desc[256];
        if (read_module_meta_fsys(g_mod_names[i],
                                  meta_title, sizeof(meta_title),
                                  meta_desc, sizeof(meta_desc))) {
            if (meta_title[0])
                snprintf(g_mod_titles[i], sizeof(g_mod_titles[i]), "%s", meta_title);
            else
                format_default_module_title(g_mod_names[i],
                                            g_mod_titles[i],
                                            sizeof(g_mod_titles[i]));
            if (meta_desc[0])
                snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]), "%s", meta_desc);
            else
                snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                         "%s", s->no_description);
        } else {
            /* No config.json on the card: keep titles/descs in sync with
             * build_root_page() semantics instead of leaving stale text. */
            format_default_module_title(g_mod_names[i],
                                        g_mod_titles[i],
                                        sizeof(g_mod_titles[i]));
            snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                     "%s", s->no_description);
        }
        char reg_desc[256];
        if (ops->get_module_desc(g_mod_names[i], reg_desc, sizeof(reg_desc)) == PILOT_STATUS_OK &&
            reg_desc[0]) {
            snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]), "%s", reg_desc);
        }
        refresh_module_ui_strings(i);
    }

    for (size_t row = 0; row < g_pilot_root_page.component_count && row < PILOT_LIST_ITEMS_MAX; ++row) {
        switch (g_root_row_kinds[row]) {
        case PILOT_ROOT_ROW_VERSION:
            g_root_components[row].label = s->version_title;
            break;
        case PILOT_ROOT_ROW_PREV_PAGE:
            g_root_components[row].label = s->prev_page;
            break;
        case PILOT_ROOT_ROW_NEXT_PAGE:
            g_root_components[row].label = s->next_page;
            break;
        case PILOT_ROOT_ROW_ERROR:
            g_root_components[row].label = s->manifest_error_title;
            break;
        case PILOT_ROOT_ROW_MODULE: {
            int mi = g_root_row_mod_idx[row];
            if (mi >= 0 && (size_t)mi < g_mod_count) {
                g_root_components[row].value =
                    g_mod_enabled[mi] ? s->toggle_on : s->toggle_off;
            }
            break;
        }
        default:
            break;
        }
    }
}

static void on_lang_option_changed(PilotUiOption *opt, void *user)
{
    (void)user;
    if (!opt)
        return;
    menu_ensure_reg_hooks();
    menu_sync_test_lang();
    const PilotUiRegistryOps *ops = reg_active_ops();
    PilotMenuLang next =
        ((size_t)opt->value < (size_t)PILOT_LANG_COUNT)
            ? (PilotMenuLang)opt->value
            : PILOT_LANG_EN;
    if ((int)next == ops->get_language()) {
        g_menu_lang = next;
        g_menu_lang_synced = next;
        return;
    }
    int saved = 0;
    (void)ops->set_language((int)next, 1, &saved);

    char msg[72];
    snprintf(msg, sizeof(msg), "PILOT_UI_LANG lang=%s saved=%d",
             k_pilot_lang_codes[(size_t)next], saved);
    ui_log(msg);
}

static void prepare_module_pages(size_t i)
{
    if (i >= PILOT_MODULE_CATALOG_MAX)
        return;
    refresh_module_ui_strings(i);

    g_module_detail_comps[i][0] = (PilotUiComponent){
        .kind = PILOT_UI_COMP_TEXT,
        .label = g_mod_status_bufs[i],
        .x = 48,
        .y = 74,
        .w = 544,
        .h = 72,
    };
    g_module_detail_comps[i][1] = (PilotUiComponent){
        .kind = PILOT_UI_COMP_TEXT,
        .label = g_mod_desc_bufs[i],
        .x = 48,
        .y = 154,
        .w = 544,
        .h = 120,
    };
    g_module_detail_comps[i][2] = (PilotUiComponent){
        .kind = PILOT_UI_COMP_TOGGLE,
        .label = g_mod_toggle_bufs[i],
        .x = 179,
        .y = 288,
        .w = 282,
        .h = 54,
    };
    g_modules_detail_pages[i] = (PilotUiPage){
        .kind = PILOT_UI_PAGE_DETAIL,
        .title = g_mod_titles[i],
        .components = g_module_detail_comps[i],
        .component_count = 3u,
        .user_data = (void *)(uintptr_t)i,
    };
    g_mod_opt_pages[i] = (PilotUiPage){
        .kind = PILOT_UI_PAGE_LIST,
        .title = g_mod_titles[i],
        .components = g_active_opt_comps,
        .component_count = 0u,
        .build_dynamic = build_module_opt_list_page,
        .user_data = (void *)(uintptr_t)i,
    };
}

static const PilotUiPage *build_root_page(void *user)
{
    (void)user;
    menu_ensure_reg_hooks();
    menu_sync_test_lang();
    const PilotUiRegistryOps *ops = reg_active_ops();
    const PilotMenuStrings *s = ui_str();
    g_pilot_version_page.title = s->version_title;
    g_manifest_error_page.title = s->manifest_error_title;
    g_manifest_error_components[0].label = s->manifest_error_desc;
    g_debug_dummy_page.title = s->debug_dummy_title;
    g_debug_dummy_components[0].label = s->debug_dummy_desc;

    if (!g_mods_loaded) {
        int truncated = 0;
        g_manifest_io_buf[0] = '\0';
        g_manifest_valid = 0;
        g_mod_count = 0;
        if (!read_modules_json_fsys_exact(g_manifest_io_buf, sizeof(g_manifest_io_buf), &truncated)) {
            ui_log(truncated ? "PILOT_UI_ERR modules.json too large; write blocked"
                             : "PILOT_UI_ERR modules.json unreadable; write blocked");
        } else if (!parse_modules_json(g_manifest_io_buf) || !g_mod_count) {
            g_manifest_valid = 0;
            ui_log("PILOT_UI_ERR modules.json invalid or empty; write blocked");
        }
        for (size_t i = 0; i < g_mod_count; ++i) {
            read_module_meta_fsys(g_mod_names[i],
                                  g_mod_titles[i], sizeof(g_mod_titles[i]),
                                  g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]));
            if (!g_mod_titles[i][0])
                format_default_module_title(g_mod_names[i],
                                            g_mod_titles[i],
                                            sizeof(g_mod_titles[i]));
            if (!g_mod_desc_bufs[i][0])
                snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                         "%s", s->no_description);
            char reg_desc[256];
            if (ops->get_module_desc(g_mod_names[i], reg_desc, sizeof(reg_desc)) == PILOT_STATUS_OK &&
                reg_desc[0]) {
                snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                         "%s", reg_desc);
            }
        }
        g_mods_loaded = 1;
    }

    for (size_t r = 0; r < PILOT_LIST_ITEMS_MAX; ++r) {
        g_root_row_kinds[r] = PILOT_ROOT_ROW_NONE;
        g_root_row_mod_idx[r] = -1;
    }

    size_t count = 0u;
    if (!g_manifest_valid) {
        g_root_page_count = 1u;
        g_root_page_index = 0u;
        g_root_row_kinds[count] = PILOT_ROOT_ROW_VERSION;
        g_root_components[count++] = (PilotUiComponent){
            .kind = PILOT_UI_COMP_SUBMENU,
            .label = s->version_title,
            .target_page = &g_pilot_version_page,
        };
        g_root_row_kinds[count] = PILOT_ROOT_ROW_ERROR;
        g_root_components[count++] = (PilotUiComponent){
            .kind = PILOT_UI_COMP_SUBMENU,
            .label = s->manifest_error_title,
            .target_page = &g_manifest_error_page,
        };
        snprintf(g_menu_title_paged, sizeof(g_menu_title_paged), "%.63s", g_menu_title);
        g_pilot_root_page.component_count = count;
        return &g_pilot_root_page;
    }

    size_t total_items = g_debug_fill_enabled ? PILOT_MODULE_CATALOG_MAX : g_mod_count;
    if (total_items < g_mod_count)
        total_items = g_mod_count;

    if (total_items <= PILOT_LIST_ITEMS_MAX - 1u) {
        g_root_page_count = 1u;
        g_root_page_index = 0u;
    } else {
        g_root_page_count =
            (total_items + PILOT_ROOT_MODULES_PER_PAGE - 1u) /
            PILOT_ROOT_MODULES_PER_PAGE;
        if (g_root_page_index >= g_root_page_count)
            g_root_page_index = g_root_page_count - 1u;
    }

    if (g_root_page_count > 1u) {
        snprintf(g_menu_title_paged, sizeof(g_menu_title_paged), "%.63s (%u/%u)",
                 g_menu_title, (unsigned)(g_root_page_index + 1u),
                 (unsigned)g_root_page_count);
    } else {
        snprintf(g_menu_title_paged, sizeof(g_menu_title_paged), "%.63s", g_menu_title);
    }

    size_t start_idx = 0u;
    size_t end_idx = total_items;
    if (g_root_page_count == 1u) {
        g_root_row_kinds[count] = PILOT_ROOT_ROW_VERSION;
        g_root_components[count++] = (PilotUiComponent){
            .kind = PILOT_UI_COMP_SUBMENU,
            .label = s->version_title,
            .target_page = &g_pilot_version_page,
        };
    } else {
        start_idx = g_root_page_index * PILOT_ROOT_MODULES_PER_PAGE;
        end_idx = start_idx + PILOT_ROOT_MODULES_PER_PAGE;
        if (end_idx > total_items)
            end_idx = total_items;

        if (g_root_page_index == 0u) {
            g_root_row_kinds[count] = PILOT_ROOT_ROW_VERSION;
            g_root_components[count++] = (PilotUiComponent){
                .kind = PILOT_UI_COMP_SUBMENU,
                .label = s->version_title,
                .target_page = &g_pilot_version_page,
            };
        } else {
            g_root_row_kinds[count] = PILOT_ROOT_ROW_PREV_PAGE;
            g_root_components[count++] = (PilotUiComponent){
                .kind = PILOT_UI_COMP_SUBMENU,
                .label = s->prev_page,
                .value = "<",
                .target_page = NULL,
            };
        }
    }

    for (size_t i = start_idx; i < end_idx && count < PILOT_LIST_ITEMS_MAX; ++i) {
        if (i < g_mod_count) {
            prepare_module_pages(i);
            PilotUiOption *mod_opts = NULL;
            size_t mod_opt_cnt = 0u;
            (void)ops->get_module_options(g_mod_names[i], &mod_opts, &mod_opt_cnt);
            g_root_row_kinds[count] = PILOT_ROOT_ROW_MODULE;
            g_root_row_mod_idx[count] = (int)i;
            g_root_components[count++] = (PilotUiComponent){
                .kind = PILOT_UI_COMP_SUBMENU,
                .label = g_mod_list_labels[i],
                .value = g_mod_enabled[i] ? s->toggle_on : s->toggle_off,
                .target_page = (mod_opts && mod_opt_cnt > 0u)
                                   ? &g_mod_opt_pages[i]
                                   : &g_modules_detail_pages[i],
            };
        } else {
            size_t dummy_num = (i - g_mod_count) + 1u;
            snprintf(g_debug_dummy_labels[count],
                     sizeof(g_debug_dummy_labels[count]),
                     "Debug Mod %02u", (unsigned)dummy_num);
            g_root_row_kinds[count] = PILOT_ROOT_ROW_DEBUG_DUMMY;
            g_root_row_mod_idx[count] = -1;
            g_root_components[count] = (PilotUiComponent){
                .kind = PILOT_UI_COMP_SUBMENU,
                .label = g_debug_dummy_labels[count],
                .value = "DBG",
                .target_page = &g_debug_dummy_page,
            };
            ++count;
        }
    }

    if (g_root_page_count > 1u && g_root_page_index + 1u < g_root_page_count &&
        count < PILOT_LIST_ITEMS_MAX) {
        g_root_row_kinds[count] = PILOT_ROOT_ROW_NEXT_PAGE;
        g_root_components[count++] = (PilotUiComponent){
            .kind = PILOT_UI_COMP_SUBMENU,
            .label = s->next_page,
            .value = NULL,
            .target_page = NULL,
        };
    }

    g_pilot_root_page.component_count = count;
    return &g_pilot_root_page;
}

static const char *const k_opt_submenu_arrow = ">";
#define PILOT_OPT_SUB_STACK_MAX 4u
static PilotUiOption *g_opt_sub_opts[PILOT_OPT_SUB_STACK_MAX];
static size_t         g_opt_sub_counts[PILOT_OPT_SUB_STACK_MAX];
static const char    *g_opt_sub_titles[PILOT_OPT_SUB_STACK_MAX];
static uint32_t       g_opt_sub_ret_item[PILOT_OPT_SUB_STACK_MAX];
static size_t         g_opt_sub_row_path[PILOT_OPT_SUB_STACK_MAX];
static size_t         g_opt_sub_mod_idx;
static int            g_opt_sub_depth;

static int active_opt_array(size_t mod_idx, PilotUiOption **out_opts, size_t *out_cnt)
{
    if (out_opts) *out_opts = NULL;
    if (out_cnt)  *out_cnt  = 0u;
    if (mod_idx >= g_mod_count)
        return 0;
    if (g_opt_sub_depth > 0 && g_opt_sub_mod_idx == mod_idx) {
        int top = g_opt_sub_depth - 1;
        if (out_opts) *out_opts = g_opt_sub_opts[top];
        if (out_cnt)  *out_cnt  = g_opt_sub_counts[top];
        return (g_opt_sub_opts[top] != NULL);
    }
    menu_ensure_reg_hooks();
    PilotUiOption *opts = NULL;
    size_t cnt = 0u;
    if (reg_active_ops()->get_module_options(g_mod_names[mod_idx], &opts, &cnt) != PILOT_STATUS_OK ||
        !opts) {
        return 0;
    }
    if (out_opts) *out_opts = opts;
    if (out_cnt)  *out_cnt  = cnt;
    return 1;
}

#include "pilot_ui_option_language.inc"

static void menu_legacy_text_adapter(const char *module_name,
                                     const PilotUiOption *opt,
                                     int lang_id,
                                     PilotUiResolvedOptionText *in_out_text,
                                     void *user)
{
    (void)user;
    if (!module_name || !opt || !in_out_text)
        return;
    PilotMenuLang prev = g_menu_lang;
    g_menu_lang = ((size_t)lang_id < (size_t)PILOT_LANG_COUNT)
                      ? (PilotMenuLang)lang_id
                      : PILOT_LANG_EN;
    PilotOptionText leg = pilot_legacy_option_text(module_name, opt);
    g_menu_lang = prev;
    in_out_text->label = leg.label;
    in_out_text->choices = leg.choices;
    in_out_text->action_text = leg.action_text;
}

static void menu_on_reg_lang_changed(const char *lang_code,
                                     int lang_id,
                                     void *user)
{
    (void)lang_code;
    (void)user;
    PilotMenuLang next = ((size_t)lang_id < (size_t)PILOT_LANG_COUNT)
                             ? (PilotMenuLang)lang_id
                             : PILOT_LANG_EN;
    g_menu_lang = next;
    g_menu_lang_synced = next;
    if (g_syncing_test_lang)
        return;
    refresh_all_ui_language();
    g_lang_list_dirty = 1;
}

static void menu_on_reg_desc_changed(const char *module_name,
                                     const char *desc,
                                     int active,
                                     void *user)
{
    (void)user;
    if (!module_name || !module_name[0])
        return;
    pthread_mutex_lock(&g_lock);
    for (size_t i = 0; i < g_mod_count; ++i) {
        if (strcmp(g_mod_names[i], module_name) != 0)
            continue;
        if (active && desc && desc[0]) {
            snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                     "%s", desc);
        } else {
            char dummy_title[64];
            if (!read_module_meta_fsys(g_mod_names[i],
                                       dummy_title, sizeof(dummy_title),
                                       g_mod_desc_bufs[i],
                                       sizeof(g_mod_desc_bufs[i])) ||
                !g_mod_desc_bufs[i][0]) {
                snprintf(g_mod_desc_bufs[i], sizeof(g_mod_desc_bufs[i]),
                         "%s", ui_str()->no_description);
            }
        }
        if (g_pilot_detail_active && g_detail_module_index == (int)i) {
            g_slot_strings[1] = g_mod_desc_bufs[i];
            if (g_orig_set_string_cstr && g_desc_text_sprite)
                g_orig_set_string_cstr(g_desc_text_sprite, g_mod_desc_bufs[i]);
            if (g_active_1c3_view && g_orig_view_update_1c3)
                g_orig_view_update_1c3(g_active_1c3_view, 1u);
        }
        break;
    }
    pthread_mutex_unlock(&g_lock);
}

static void menu_ensure_reg_hooks(void)
{
    static int hooks_bound;
    const PilotUiRegistryOps *ops = reg_active_ops();
    if (!hooks_bound) {
        hooks_bound = 1;
        ops->set_drive_letter(g_pilot_drive_letter);
        ops->set_legacy_text_resolver(menu_legacy_text_adapter, NULL);
        (void)ops->register_observer(menu_on_reg_lang_changed,
                                     menu_on_reg_desc_changed, NULL);
    }
}

static void menu_sync_test_lang(void)
{
    PilotMenuLang cur = g_menu_lang;
    if (cur != g_menu_lang_synced) {
        g_menu_lang_synced = cur;
        g_syncing_test_lang = 1;
        (void)reg_active_ops()->set_language((int)cur, 0, NULL);
        g_syncing_test_lang = 0;
    }
}

static PilotOptionText pilot_resolve_option_text(size_t mod_idx,
                                                 size_t row_idx,
                                                 const PilotUiOption *opt)
{
    PilotOptionText fallback = {
        opt ? opt->label : NULL,
        (opt && opt->kind == PILOT_UI_OPT_ENUM) ? opt->choices : NULL,
        pilot_ui_action_text(opt),
    };
    if (!opt || mod_idx >= g_mod_count)
        return fallback;

    menu_ensure_reg_hooks();
    menu_sync_test_lang();
    int depth = (g_opt_sub_depth > 0 && g_opt_sub_mod_idx == mod_idx)
                    ? g_opt_sub_depth
                    : 0;
    PilotUiResolvedOptionText resolved = {0};
    (void)reg_active_ops()->resolve_option_text(
        g_mod_names[mod_idx], g_opt_sub_row_path, (size_t)depth,
        row_idx, opt, &resolved);
    return (PilotOptionText){
        resolved.label,
        resolved.choices,
        resolved.action_text,
    };
}

#ifdef APPFW_ACC_SLOT_FN_LIST
/* Fn opens independently of the menu's current submenu stack. */
static int fn_find_path(const PilotUiOption *options, size_t count, const PilotUiOption *opt,
                        size_t *path, int depth)
{
    for (size_t i = 0; i < count; ++i) {
        path[depth] = i;
        if (&options[i] == opt) return depth;
        if (options[i].kind == PILOT_UI_OPT_SUBMENU && depth < (int)PILOT_OPT_SUB_STACK_MAX) {
            int found = fn_find_path(options[i].sub_options, options[i].sub_count, opt,
                                     path, depth + 1);
            if (found >= 0) return found;
        }
    }
    return -1;
}

static const char *fn_option_text(uint32_t id, const char *const **choices)
{
    const PilotRegOptEntry *reg = g_fn_registry[id].owner;
    const PilotUiOption *opt = g_fn_registry[id].option;
    size_t path[PILOT_OPT_SUB_STACK_MAX + 1];
    int depth = fn_find_path(reg->options, reg->count, opt, path, 0);
    menu_ensure_reg_hooks();
    menu_sync_test_lang();
    PilotUiResolvedOptionText text = {opt->label, opt->choices, NULL};
    if (depth >= 0)
        (void)reg_active_ops()->resolve_option_text(
            reg->module_name, path, (size_t)depth, path[depth], opt, &text);
    if (choices) *choices = text.choices;
    return text.label;
}

static void fn_prepare_choices(uint32_t id, const PilotUiOption *option)
{
    const char *const *choices;
    const char *title = fn_option_text(id, &choices);
    if (option->kind == PILOT_UI_OPT_BOOL) {
        const PilotMenuStrings *s = ui_str();
        const char *boolean[] = {s->toggle_on, s->toggle_off};
        pilot_2a7_prepare_choices(title, boolean, 2, !option->value);
    } else {
        pilot_2a7_prepare_choices(title, choices, option->choice_count, option->value);
    }
}
#endif

static void format_option_list_value(char *val_out, size_t val_cap,
                                     size_t mod_idx, size_t row_idx,
                                     const PilotUiOption *opt)
{
    if (!val_out || !val_cap)
        return;
    if (!opt) {
        val_out[0] = '\0';
        return;
    }
    PilotOptionText text = pilot_resolve_option_text(mod_idx, row_idx, opt);
    if (opt->kind == PILOT_UI_OPT_SUBMENU) {
        const char *tag = (text.action_text && text.action_text[0])
                              ? text.action_text
                              : k_opt_submenu_arrow;
        snprintf(val_out, val_cap, "%.24s", tag);
        return;
    }
    const PilotMenuStrings *s = ui_str();
    if (opt->kind == PILOT_UI_OPT_BOOL) {
        snprintf(val_out, val_cap, "%s", opt->value ? s->toggle_on : s->toggle_off);
    } else if (opt->kind == PILOT_UI_OPT_ENUM) {
        const char *val = "?";
        if (text.choices && opt->choice_count > 0u) {
            size_t ci = (opt->value >= 0 && (size_t)opt->value < opt->choice_count)
                            ? (size_t)opt->value
                            : 0u;
            val = text.choices[ci] ? text.choices[ci] : "?";
        }
        format_list_label_truncated(val_out, val_cap, NULL, val, 47u);
    } else {
        const char *act = (text.action_text && text.action_text[0])
                              ? text.action_text
                              : s->action_default;
        snprintf(val_out, val_cap, "%.24s (%d)", act, opt->value);
    }
}

static const PilotUiPage *build_module_opt_list_page(void *user)
{
    size_t mod_idx = (size_t)(uintptr_t)user;
    if (mod_idx >= g_mod_count)
        return &g_pilot_root_page;

    if (g_opt_sub_mod_idx != mod_idx) {
        g_opt_sub_depth = 0;
        g_opt_sub_mod_idx = mod_idx;
    }

    const PilotMenuStrings *s = ui_str();
    g_menu_ui_options[0].value = (int32_t)g_menu_lang;

    PilotUiOption *opts = NULL;
    size_t opt_cnt = 0u;
    (void)active_opt_array(mod_idx, &opts, &opt_cnt);
    size_t count = 0u;

    /* Rows 0..opt_cnt-1: Active options or nested submenu entries */
    if (opts) {
        size_t lim = (g_opt_sub_depth == 0) ? (PILOT_SUBITEM_MAX - 1u) : PILOT_SUBITEM_MAX;
        for (size_t k = 0; k < opt_cnt && count < lim; ++k) {
            PilotOptionText text = pilot_resolve_option_text(mod_idx, k, &opts[k]);
            const char *lbl = text.label ? text.label : s->option_default;
            format_list_label_truncated(g_active_opt_labels[count],
                                        sizeof(g_active_opt_labels[count]),
                                        NULL, lbl, PILOT_LIST_TITLE_MAX_COLS);
            if (opts[k].kind == PILOT_UI_OPT_SUBMENU) {
                g_active_opt_comps[count] = (PilotUiComponent){
                    .kind = PILOT_UI_COMP_TOGGLE,
                    .label = g_active_opt_labels[count],
                    .value = NULL,
                };
            } else {
                format_option_list_value(g_active_opt_values[count],
                                         sizeof(g_active_opt_values[count]),
                                         mod_idx, k,
                                         &opts[k]);
                g_active_opt_comps[count] = (PilotUiComponent){
                    .kind = PILOT_UI_COMP_TOGGLE,
                    .label = g_active_opt_labels[count],
                    .value = g_active_opt_values[count],
                };
            }
            ++count;
        }
    }

    /* At module top level (depth 0), append Module Info & Enable Switch */
    if (g_opt_sub_depth == 0 && count < PILOT_SUBITEM_MAX) {
        snprintf(g_active_opt_labels[count],
                 sizeof(g_active_opt_labels[count]),
                 "%s", s->module_info_switch);
        g_active_opt_comps[count] = (PilotUiComponent){
            .kind = PILOT_UI_COMP_SUBMENU,
            .label = g_active_opt_labels[count],
            .value = g_mod_enabled[mod_idx] ? s->toggle_on : s->toggle_off,
            .target_page = &g_modules_detail_pages[mod_idx],
        };
        ++count;
    }

    g_mod_opt_pages[mod_idx].kind = PILOT_UI_PAGE_LIST;
    g_mod_opt_pages[mod_idx].title =
        (g_opt_sub_depth > 0 && g_opt_sub_titles[g_opt_sub_depth - 1])
            ? g_opt_sub_titles[g_opt_sub_depth - 1]
            : g_mod_titles[mod_idx];
    g_mod_opt_pages[mod_idx].components = g_active_opt_comps;
    g_mod_opt_pages[mod_idx].component_count = count;
    g_mod_opt_pages[mod_idx].user_data = (void *)(uintptr_t)mod_idx;
    return &g_mod_opt_pages[mod_idx];
}

static void pilot_refresh_language_rows(void)
{
    if (!g_lang_list_dirty || !g_active_page)
        return;
    g_active_page = resolve_page(g_active_page);
    for (size_t i = 0; i < g_active_page->component_count && i < PILOT_LIST_ITEMS_MAX; ++i) {
        const PilotUiComponent *row = &g_active_page->components[i];
        g_list_strings[i] = row->label;
        g_list_val_strings[i] = row->value;
    }
    g_lang_list_dirty = 0;
    g_lang_sprites_dirty = 1;
}

static void bind_detail_page_to_layout(const PilotUiPage *page)
{
    memcpy(g_layout_1c3, g_layout_1c3_stock, sizeof(g_layout_1c3));
    set_layout_item_rid(g_layout_1c3, 3u, PILOT_RID_PAGE_TITLE);
    memcpy(g_ctrl_items_1c3, g_ctrl_items_1c3_stock, sizeof(g_ctrl_items_1c3));

    const PilotUiComponent *toggle = NULL;
    if (page) {
        for (size_t i = 0; i < page->component_count; ++i) {
            if (page->components[i].kind == PILOT_UI_COMP_TOGGLE) {
                toggle = &page->components[i];
                break;
            }
        }
    }

    if (toggle) {
        g_detail_has_toggle = 1;
        g_detail_module_index = (int)(uintptr_t)page->user_data;
        g_toggle_string = toggle->label ? toggle->label : "";
        if (toggle->w > 0 && toggle->h > 0) {
            set_layout_item_rect(g_layout_1c3, 7u,
                                 toggle->x, toggle->y, toggle->w, toggle->h);
            set_ctrl_item_rect(g_ctrl_items_1c3, 7u,
                               toggle->x, toggle->y, toggle->w, toggle->h);
            set_layout_item_rect(g_layout_1c3, 12u,
                                 toggle->x + 7, toggle->y + 6,
                                 toggle->w - 14, toggle->h - 12);
            set_ctrl_item_rect(g_ctrl_items_1c3, 12u,
                               toggle->x + 7, toggle->y + 6,
                               toggle->w - 14, toggle->h - 12);
        }
        set_layout_item_rid(g_layout_1c3, 12u, PILOT_RID_DETAIL_TOGGLE);
    } else {
        g_detail_has_toggle = 0;
        g_detail_module_index = -1;
        g_toggle_string = "";
        hide_layout_item(g_layout_1c3, 7u);  /* No9_Backgroundforbodyfirmupdatebutton */
        hide_layout_item(g_layout_1c3, 12u); /* No6_Bodyfirmupdatebutton */

        /* Also remove item 7 (firmware-update button) from the 0x1C3 controller's
         * own 13-entry focus table (0x4AE9210 via GOT 0x4E9A470).  The controller
         * cursor initializer 0x21874E4 scans this table—not the view layout—for
         * entries whose +0x00 type descriptor is 0x8343DB0 (items 7 and 8).
         * Demoting item 7's type descriptor to item 0's static background (0x8344360)
         * leaves only item 8 (OK button) in the 2D cursor tree, so wheel/LEFT/RIGHT
         * cannot move focus off the OK button onto the hidden update button. */
        *(uintptr_t *)(g_ctrl_items_1c3 + 7u * APPFW_CTRL_ITEM_SIZE) =
            *(const uintptr_t *)g_ctrl_items_1c3_stock;
    }

    for (uint32_t s = 0; s < PILOT_TEXT_SLOTS_MAX; ++s) {
        g_slot_strings[s] = "";
        set_layout_item_rid(g_layout_1c3, g_text_layout_indices[s],
                            PILOT_RID_EMPTY);
    }

    if (!page)
        return;

    uint32_t slot = 0;
    if (page->content && page->content[0]) {
        g_slot_strings[slot] = page->content;
        set_layout_item_rid(g_layout_1c3, g_text_layout_indices[slot],
                            PILOT_RID_SLOT_BASE + slot);
        set_layout_item_rect(g_layout_1c3, g_text_layout_indices[slot], 48, 82,
                             544, 240);
        ++slot;
    }

    for (size_t i = 0; i < page->component_count && slot < PILOT_TEXT_SLOTS_MAX;
         ++i) {
        const PilotUiComponent *c = &page->components[i];
        if (c->kind != PILOT_UI_COMP_TEXT)
            continue;
        g_slot_strings[slot] = c->label ? c->label : "";
        set_layout_item_rid(g_layout_1c3, g_text_layout_indices[slot],
                            PILOT_RID_SLOT_BASE + slot);
        if (c->w > 0 && c->h > 0)
            set_layout_item_rect(g_layout_1c3, g_text_layout_indices[slot],
                                 c->x, c->y, c->w, c->h);
        ++slot;
    }
}

/* 让 is_nav(0x22DC8BC) 对 Pilot 子行返回 1 的关键修复。
 * 现场 log 证据：row0 desc modes=[1,1,0,1] → 当前拍摄模式 index=2 的
 * 可用性 halfword(+0x3A + 2*mode)=0 → is_nav=0 → open_item(0x22DC94C)
 * 什么都不做；若改为 fallthrough，则事件落回 scr7001_1004（即原厂
 * "我的菜单"列表控制器），其 confirm/右键对该行的原生语义是"添加项目到
 * 我的菜单"，于是随机弹出"自定义菜单添加"。
 * 本函数把 9 个 per-mode 可用性 halfword 全写 1（原厂"本模式可见"确认值，
 * 见 crash retrospective 关于 0x4B8F898 只 +0x40=1 的分析；不写 0xffff，
 * 避免固件 "== 1" 判据把它当不可见），使 is_nav 在所有模式都返回 1，
 * 从而让 open_item 走正规开屏路径直接开 0x1C3，绕开我的菜单添加逻辑。
 * 仅用于子项 / 孙项 nonsetting desc，绝不用于父 g_desc；不动 +0x14/+0x15
 * （上版清父行 +0x14/+0x15 会导致整个 Pilot 入口消失）；+0x28 顺带清 0
 * （子项本就为 nil，属防御性，避免 target_sid 被回调覆盖）。*/
static void pilot_normalize_nonsetting_desc(uint8_t *desc)
{
    if (!desc)
        return;
    *(uintptr_t *)(desc + 0x28ull) = 0ull;
    for (size_t k = 0; k < 9; ++k)
        *(uint16_t *)(desc + 0x3Aull + k * 2ull) = 1u;
}

static void bind_list_page_to_layout(const PilotUiPage *page)
{
    memcpy(g_layout_293, g_layout_293_stock, sizeof(g_layout_293));
    for (uint32_t i = 0; i < PILOT_LIST_ITEMS_MAX; ++i) {
        g_list_strings[i] = "";
        g_list_val_strings[i] = NULL;
        g_list_val_sprites[i] = NULL;
    }
    for (uint32_t i = 0; i < PILOT_SUBITEM_MAX; ++i) {
        g_subitem_strings[i] = "";
    }
    if (!page) {
        *(uint32_t *)(g_desc + 0x50ull) = 0u;
        return;
    }
    size_t count = page->component_count;
    if (count > PILOT_LIST_ITEMS_MAX)
        count = PILOT_LIST_ITEMS_MAX;
    *(uint32_t *)(g_desc + 0x50ull) = (uint32_t)count;
    for (size_t i = 0; i < count; ++i) {
        const PilotUiComponent *c = &page->components[i];
        const PilotUiPage *sub =
            (c->kind == PILOT_UI_COMP_SUBMENU && c->target_page)
                ? resolve_page(c->target_page)
                : NULL;
        uint32_t target_sid =
            (sub && sub->kind == PILOT_UI_PAGE_DETAIL)
                ? PILOT_DETAIL_SCREEN_ID
                : PILOT_LIST_SCREEN_ID;
        g_list_strings[i] = c->label ? c->label : "";
        pilot_bind_list_val_row(i, c->value);

        memcpy(g_item_descs[i], g_stock_item_desc, APPFW_ITEM_DESC_SIZE);
        *(uint32_t *)(g_item_descs[i] + 0x00ull) =
            PILOT_RID_LIST_ITEM_BASE + (uint32_t)i;
        *(uint32_t *)(g_item_descs[i] + 0x0Cull) = PILOT_RID_EMPTY;
        *(uint32_t *)(g_item_descs[i] + 0x20ull) =
            (c->value && c->value[0]) ? PILOT_OPT_SCREEN_ID : target_sid;
        if (c->value && c->value[0]) {
            *(uint32_t *)(g_item_descs[i] + 0x40ull) = 1u;
            *(uintptr_t *)(g_item_descs[i] + 0x48ull) =
                (uintptr_t)g_list_val_rows[i];
            *(uintptr_t *)(g_item_descs[i] + 0x68ull) =
                g_appfw_base + APPFW_VISIBILITY_OK_OFF;
        }
        *(uintptr_t *)(g_item_descs[i] + 0x58ull) =
            g_appfw_base + APPFW_VISIBILITY_OK_OFF;

        memcpy(g_item_nonsetting_descs[i], g_stock_nonsetting_desc,
               APPFW_DESC_SIZE);
        *(uint32_t *)(g_item_nonsetting_descs[i] + 0x00ull) =
            PILOT_RID_LIST_ITEM_BASE + (uint32_t)i;
        *(uint32_t *)(g_item_nonsetting_descs[i] + 0x0Cull) = target_sid;
        *(uintptr_t *)(g_item_nonsetting_descs[i] + 0x20ull) =
            g_appfw_base + APPFW_VISIBILITY_OK_OFF;
        /* Flip per-mode availability halfwords so is_nav(0x22DC8BC)=1 →
         * open_item(0x22DC94C) performs the real 0x1C3 transition. Only on
         * child rows; parent g_desc is never normalized. */
        pilot_normalize_nonsetting_desc(g_item_nonsetting_descs[i]);

        size_t sub_count = 0u;
        if (sub && sub->kind == PILOT_UI_PAGE_LIST) {
            sub_count = sub->component_count;
            if (sub_count > PILOT_SUBITEM_MAX)
                sub_count = PILOT_SUBITEM_MAX;
            for (size_t j = 0; j < sub_count; ++j) {
                const PilotUiComponent *sc = &sub->components[j];
                g_subitem_strings[j] = sc->label ? sc->label : "";
                memcpy(g_subitem_descs[j], g_stock_item_desc,
                       APPFW_ITEM_DESC_SIZE);
                *(uint32_t *)(g_subitem_descs[j] + 0x00ull) =
                    PILOT_RID_SUBITEM_BASE + (uint32_t)j;
                *(uint32_t *)(g_subitem_descs[j] + 0x0Cull) = PILOT_RID_EMPTY;
                *(uint32_t *)(g_subitem_descs[j] + 0x20ull) =
                    PILOT_DETAIL_SCREEN_ID;
                *(uintptr_t *)(g_subitem_descs[j] + 0x58ull) =
                    g_appfw_base + APPFW_VISIBILITY_OK_OFF;

                memcpy(g_subitem_nonsetting_descs[j], g_stock_nonsetting_desc,
                       APPFW_DESC_SIZE);
                *(uint32_t *)(g_subitem_nonsetting_descs[j] + 0x00ull) =
                    PILOT_RID_SUBITEM_BASE + (uint32_t)j;
                *(uint32_t *)(g_subitem_nonsetting_descs[j] + 0x0Cull) =
                    PILOT_DETAIL_SCREEN_ID;
                *(uintptr_t *)(g_subitem_nonsetting_descs[j] + 0x20ull) =
                    g_appfw_base + APPFW_VISIBILITY_OK_OFF;
                *(uint32_t *)(g_subitem_nonsetting_descs[j] + 0x50ull) = 0u;
                pilot_normalize_nonsetting_desc(g_subitem_nonsetting_descs[j]);

                uint8_t *sslot = g_item_nonsetting_descs[i] + APPFW_DESC_SIZE +
                                 j * APPFW_ITEM_ENTRY_SIZE;
                *(uint32_t *)(sslot + 0x00ull) =
                    PILOT_SUBITEM_ID_BASE + (uint32_t)j;
                *(uint32_t *)(sslot + 0x04ull) = 0u;
                *(uintptr_t *)(sslot + 0x08ull) =
                    (uintptr_t)g_subitem_descs[j];
            }
        }
        *(uint32_t *)(g_item_nonsetting_descs[i] + 0x50ull) =
            (uint32_t)sub_count;

        uint8_t *slot =
            g_desc + APPFW_DESC_SIZE + i * APPFW_ITEM_ENTRY_SIZE;
        *(uint32_t *)(slot + 0x00ull) = PILOT_ITEM_ID_BASE + (uint32_t)i;
        *(uint32_t *)(slot + 0x04ull) = 0u;
        *(uintptr_t *)(slot + 0x08ull) = (uintptr_t)g_item_descs[i];
    }
}

