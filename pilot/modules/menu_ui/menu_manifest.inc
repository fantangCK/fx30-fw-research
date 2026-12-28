/* Included as one translation unit; split for maintenance only. */
static int find_appfw_cb(struct dl_phdr_info *info, size_t size, void *opaque)
{
    (void)size;
    uintptr_t *out = opaque;
    if (!info->dlpi_name || !strstr(info->dlpi_name, "appFw.so"))
        return 0;
    *out = (uintptr_t)info->dlpi_addr;
    return 1;
}

static PilotStatus patch_got_ptr(uintptr_t got_addr, uintptr_t expected,
                                 uintptr_t replacement)
{
    return g_api->memory_patch(got_addr, &expected, &replacement,
                               sizeof(uintptr_t));
}

static PilotStatus read_appfw_bytes(uintptr_t addr, void *out, size_t len)
{
    size_t off = 0;
    while (off < len) {
        size_t chunk = len - off;
        if (chunk > 4096u)
            chunk = 4096u;
        PilotStatus st =
            g_api->memory_read(addr + off, (uint8_t *)out + off, chunk);
        if (st != PILOT_STATUS_OK)
            return st;
        off += chunk;
    }
    return PILOT_STATUS_OK;
}

#include "pilot_ui_option_2a7.inc"
#include "pilot_ui_busy_260.inc"

static void hide_layout_item(uint8_t *layout, uint32_t index)
{
    uint8_t *item = layout + (size_t)index * APPFW_LAYOUT_ITEM_SIZE;
    /* Preserve the display widget's type. Native Version view_update checks
     * widget[7] against the button-background type at 0x28FCE64; changing it
     * triggers the assertion returning to 0x28FCF0C. Focus membership belongs
     * to the separate controller table, not the display layout. */
    memset(item + 0x20u, 0, 16u);
    *(uint32_t *)(item + 0x34u) = PILOT_RID_EMPTY;
    *(uint32_t *)(item + 0x38u) = 0u;
    *(uint32_t *)(item + 0x40u) = 0u;
}

static void set_layout_item_rid(uint8_t *layout, uint32_t index, uint32_t rid)
{
    uint8_t *item = layout + (size_t)index * APPFW_LAYOUT_ITEM_SIZE;
    *(uint32_t *)(item + 0x34u) = rid;
}

static void set_layout_item_rect(uint8_t *layout, uint32_t index, int32_t x,
                                 int32_t y, int32_t w, int32_t h)
{
    uint8_t *item = layout + (size_t)index * APPFW_LAYOUT_ITEM_SIZE;
    *(int32_t *)(item + 0x20u) = x;
    *(int32_t *)(item + 0x24u) = y;
    *(int32_t *)(item + 0x28u) = w;
    *(int32_t *)(item + 0x2Cu) = h;
}

static void set_ctrl_item_rect(uint8_t *ctrl_items, uint32_t index, int32_t x,
                               int32_t y, int32_t w, int32_t h)
{
    uint8_t *item = ctrl_items + (size_t)index * APPFW_CTRL_ITEM_SIZE;
    *(int32_t *)(item + 0x0Cu) = x;
    *(int32_t *)(item + 0x10u) = y;
    *(int32_t *)(item + 0x14u) = w;
    *(int32_t *)(item + 0x18u) = h;
}

static const PilotUiPage *resolve_page(const PilotUiPage *page)
{
    if (page && page->build_dynamic) {
        const PilotUiPage *dyn = page->build_dynamic(page->user_data);
        if (dyn)
            return dyn;
    }
    return page;
}

static const char *skip_ws(const char *p)
{
    while (p && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n'))
        ++p;
    return p;
}

static void ensure_pilot_drive_letter(void)
{
    if (g_api && g_api->get_module_dir) {
        char dir[128];
        if (g_api->get_module_dir("menu_ui", dir, sizeof(dir)) == PILOT_STATUS_OK &&
            ((dir[0] >= 'A' && dir[0] <= 'Z') ||
             (dir[0] >= 'a' && dir[0] <= 'z'))) {
            g_pilot_drive_letter = dir[0];
        }
    }
    reg_active_ops()->set_drive_letter(g_pilot_drive_letter);
}

static int read_pilot_file_fsys_exact(const char *path, char *buf, size_t cap,
                                      int *truncated_out)
{
    if (truncated_out)
        *truncated_out = 0;
    if (!path || !buf || cap < 2)
        return 0;

    typedef int (*fsys_open_fn)(const char *, void **, int);
    typedef int (*fsys_read_fn)(void *, void *, size_t);
    typedef int (*fsys_close_fn)(void *);
    fsys_open_fn f_open = (fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fsys_read_fn f_read = (fsys_read_fn)dlsym(RTLD_DEFAULT, "Fsys_Read");
    fsys_close_fn f_close = (fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!f_open || !f_read || !f_close)
        return 0;

    void *h = NULL;
    if (f_open(path, &h, 1) != 0 || !h)
        return 0;

    size_t total = 0;
    int read_error = 0;
    while (total + 1 < cap) {
        int n = f_read(h, buf + total, cap - 1 - total);
        if (n < 0) {
            read_error = 1;
            break;
        }
        if (n == 0)
            break;
        total += (size_t)n;
    }
    if (!read_error && total + 1 == cap) {
        char extra = 0;
        int more = f_read(h, &extra, 1);
        if (more > 0) {
            if (truncated_out)
                *truncated_out = 1;
        } else if (more < 0) {
            read_error = 1;
        }
    }
    if (f_close(h) != 0)
        read_error = 1;
    buf[total] = '\0';
    if (read_error || (truncated_out && *truncated_out))
        return 0;
    return total > 0;
}

static int read_pilot_file_fsys(const char *path, char *buf, size_t cap)
{
    return read_pilot_file_fsys_exact(path, buf, cap, NULL);
}

static int format_modules_json(char *out, size_t cap)
{
    if (!out || cap < 32u || g_mod_count == 0u)
        return 0;
    size_t pos = 0;
    int n = snprintf(out, cap, "{\n  \"modules\": {\n");
    if (n <= 0 || (size_t)n >= cap)
        return 0;
    pos = (size_t)n;
    for (size_t i = 0; i < g_mod_count; ++i) {
        n = snprintf(out + pos, cap - pos, "    \"%s\": %s%s\n",
                     g_mod_names[i],
                     g_mod_enabled[i] ? "true" : "false",
                     (i + 1u < g_mod_count) ? "," : "");
        if (n <= 0 || (size_t)n >= cap - pos)
            return 0;
        pos += (size_t)n;
    }
    n = snprintf(out + pos, cap - pos, "  }\n}\n");
    if (n <= 0 || (size_t)n >= cap - pos)
        return 0;
    return 1;
}

static int write_pilot_file_fsys(const char *path, const char *data, size_t len)
{
    if (!path || (!data && len))
        return 0;

    typedef int (*fsys_open_fn)(const char *, void **, int);
    typedef int (*fsys_write_fn)(void *, const void *, size_t);
    typedef int (*fsys_flush_fn)(void *);
    typedef int (*fsys_close_fn)(void *);
    fsys_open_fn f_open = (fsys_open_fn)dlsym(RTLD_DEFAULT, "Fsys_Open");
    fsys_write_fn f_write = (fsys_write_fn)dlsym(RTLD_DEFAULT, "Fsys_Write");
    fsys_flush_fn f_flush = (fsys_flush_fn)dlsym(RTLD_DEFAULT, "Fsys_Flush");
    fsys_close_fn f_close = (fsys_close_fn)dlsym(RTLD_DEFAULT, "Fsys_Close");
    if (!f_open || !f_write || !f_flush || !f_close)
        return 0;

    void *h = NULL;
    if (f_open(path, &h, 0xE) != 0 || !h)
        return 0;

    int ok = 1;
    size_t written_total = 0;
    while (written_total < len) {
        int n = f_write(h, data + written_total, len - written_total);
        if (n <= 0 || (size_t)n > len - written_total) {
            ok = 0;
            break;
        }
        written_total += (size_t)n;
    }
    if (ok && f_flush(h) != 0)
        ok = 0;
    if (f_close(h) != 0)
        ok = 0;
    return ok;
}

#include "pilot_module_budget.inc"

static int write_modules_json_fsys(void)
{
    if (!g_manifest_valid) {
        ui_log("PILOT_UI_ERR manifest invalid; writeback blocked");
        return 0;
    }
    if (!format_modules_json(g_manifest_io_buf, sizeof(g_manifest_io_buf)))
        return 0;
    char path[64];
    ensure_pilot_drive_letter();
    snprintf(path, sizeof(path), "%c:/pilot/modules.json", g_pilot_drive_letter);
    return write_pilot_file_fsys(path, g_manifest_io_buf, strlen(g_manifest_io_buf));
}

static int read_modules_json_fsys_exact(char *buf, size_t cap, int *truncated_out)
{
    char path[64];
    ensure_pilot_drive_letter();
    snprintf(path, sizeof(path), "%c:/pilot/modules.json", g_pilot_drive_letter);
    return read_pilot_file_fsys_exact(path, buf, cap, truncated_out);
}

static const PilotMenuStrings *ui_str(void)
{
    return pilot_menu_get_strings(g_menu_lang);
}

static void load_lang_config_fsys(void)
{
    menu_ensure_reg_hooks();
    const PilotUiRegistryOps *ops = reg_active_ops();
    ops->load_lang_config(g_api, "pilot_menu_ui");
    int loaded_lang = ops->get_language();
    PilotMenuLang next = ((size_t)loaded_lang < (size_t)PILOT_LANG_COUNT)
                             ? (PilotMenuLang)loaded_lang
                             : PILOT_LANG_EN;
    g_menu_lang = next;
    g_menu_lang_synced = next;
}

static int read_module_meta_fsys(const char *module_name,
                                 char *title_out, size_t title_cap,
                                 char *desc_out, size_t desc_cap)
{
    menu_ensure_reg_hooks();
    return reg_active_ops()->read_module_meta(
        module_name, title_out, title_cap, desc_out, desc_cap);
}

static void load_menu_title_from_config(void)
{
    /* Root/entry title is fixed to "Pilot"; module item titles come from each
     * module's config.json in build_root_page(). */
    snprintf(g_menu_title, sizeof(g_menu_title), "%s", PILOT_MENU_TITLE_DEFAULT);
    g_pilot_root_page.title = g_menu_title;
}

static const char *parse_strict_module_name(const char *p,
                                            char out[PILOT_MODULE_NAME_CAPACITY])
{
    p = skip_ws(p);
    if (!p || *p != '"')
        return NULL;
    ++p;
    size_t n = 0;
    while (*p && *p != '"') {
        unsigned char ch = (unsigned char)*p++;
        if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
              (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' ||
              ch == '.'))
            return NULL;
        if (n + 1u >= PILOT_MODULE_NAME_CAPACITY)
            return NULL;
        out[n++] = (char)ch;
    }
    if (*p != '"' || n < 4u)
        return NULL;
    out[n] = '\0';
    if (strcmp(out + n - 3u, ".so") != 0 || out[0] == '.' || strstr(out, ".."))
        return NULL;
    return p + 1;
}

static int parse_modules_json(const char *json)
{
    static char tmp_names[PILOT_MODULE_CATALOG_MAX][PILOT_MODULE_NAME_CAPACITY];
    static int tmp_enabled[PILOT_MODULE_CATALOG_MAX];

    if (!json)
        return 0;
    const char *p = skip_ws(json);
    if (!p || *p != '{')
        return 0;
    ++p;
    p = skip_ws(p);
    if (strncmp(p, "\"modules\"", 9) != 0)
        return 0;
    p = skip_ws(p + 9);
    if (*p != ':')
        return 0;
    p = skip_ws(p + 1);

    size_t count = 0u;
    size_t enabled_count = 0u;

    if (*p == '[') {
        ++p;
        p = skip_ws(p);
        while (*p && *p != ']') {
            if (count >= PILOT_MODULE_CATALOG_MAX ||
                enabled_count >= PILOT_MODULE_ACTIVE_MAX)
                return 0;
            char name[PILOT_MODULE_NAME_CAPACITY];
            p = parse_strict_module_name(p, name);
            if (!p)
                return 0;
            for (size_t i = 0; i < count; ++i) {
                if (strcmp(tmp_names[i], name) == 0)
                    return 0;
            }
            memcpy(tmp_names[count], name, sizeof(name));
            tmp_enabled[count] = 1;
            ++count;
            ++enabled_count;

            p = skip_ws(p);
            if (*p == ',') {
                ++p;
                p = skip_ws(p);
                if (*p == ']')
                    return 0;
                continue;
            }
            break;
        }
        if (*p != ']')
            return 0;
        ++p;
    } else if (*p == '{') {
        ++p;
        p = skip_ws(p);
        while (*p && *p != '}') {
            if (count >= PILOT_MODULE_CATALOG_MAX)
                return 0;
            char name[PILOT_MODULE_NAME_CAPACITY];
            p = parse_strict_module_name(p, name);
            if (!p)
                return 0;
            for (size_t i = 0; i < count; ++i) {
                if (strcmp(tmp_names[i], name) == 0)
                    return 0;
            }
            p = skip_ws(p);
            if (*p != ':')
                return 0;
            p = skip_ws(p + 1);
            int en = 0;
            if (strncmp(p, "true", 4) == 0) {
                en = 1;
                p += 4;
            } else if (strncmp(p, "false", 5) == 0) {
                en = 0;
                p += 5;
            } else {
                return 0;
            }
            if (en) {
                if (enabled_count >= PILOT_MODULE_ACTIVE_MAX)
                    return 0;
                ++enabled_count;
            }
            memcpy(tmp_names[count], name, sizeof(name));
            tmp_enabled[count] = en;
            ++count;

            p = skip_ws(p);
            if (*p == ',') {
                ++p;
                p = skip_ws(p);
                if (*p == '}')
                    return 0;
                continue;
            }
            break;
        }
        if (*p != '}')
            return 0;
        ++p;
    } else {
        return 0;
    }

    p = skip_ws(p);
    if (*p != '}')
        return 0;
    p = skip_ws(p + 1);
    if (*p != '\0')
        return 0;

    for (size_t i = 0; i < count; ++i) {
        memcpy(g_mod_names[i], tmp_names[i], sizeof(g_mod_names[i]));
        g_mod_enabled[i] = tmp_enabled[i];
    }
    g_mod_count = count;
    g_manifest_valid = 1;
    return 1;
}

static void format_default_module_title(const char *module_name,
                                        char *out, size_t cap)
{
    if (!module_name || !out || cap < 2)
        return;
    const char *start = module_name;
    if (strncmp(start, "pilot_", 6) == 0 && start[6] != '\0')
        start += 6;
    snprintf(out, cap, "%.63s", start);
    size_t len = strlen(out);
    if (len > 3 && strcmp(out + len - 3, ".so") == 0)
        out[len - 3] = '\0';
}

#define PILOT_LIST_TITLE_MAX_COLS 20u /* "[_ON] " (6) + 20 = 26 cols */

static size_t utf8_char_len(unsigned char lead)
{
    if ((lead & 0x80u) == 0u) return 1u;
    if ((lead & 0xE0u) == 0xC0u) return 2u;
    if ((lead & 0xF0u) == 0xE0u) return 3u;
    if ((lead & 0xF8u) == 0xF0u) return 4u;
    return 1u;
}

static size_t utf8_measure_cols(const char *s)
{
    size_t cols = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (p && *p) {
        size_t n = utf8_char_len(*p);
        cols += (n == 1u) ? 1u : 2u;
        for (size_t k = 0; k < n && *p; ++k)
            ++p;
    }
    return cols;
}

static void format_list_label_truncated(char *dst, size_t cap,
                                        const char *prefix,
                                        const char *title,
                                        size_t max_title_cols)
{
    if (!dst || cap == 0)
        return;
    size_t pos = 0;
    if (prefix) {
        int n = snprintf(dst, cap, "%s", prefix);
        if (n > 0)
            pos = ((size_t)n < cap) ? (size_t)n : (cap - 1u);
    }
    if (!title || pos + 1u >= cap) {
        dst[pos] = '\0';
        return;
    }

    int need_ellipsis = (utf8_measure_cols(title) > max_title_cols);
    size_t budget = need_ellipsis && max_title_cols > 2u
                        ? (max_title_cols - 2u)
                        : max_title_cols;
    size_t cols = 0;
    const unsigned char *p = (const unsigned char *)title;
    while (*p) {
        size_t n = utf8_char_len(*p);
        size_t avail = 0;
        while (avail < n && p[avail])
            ++avail;
        size_t w = (avail == 1u) ? 1u : 2u;
        if (cols + w > budget)
            break;
        if (pos + avail + (need_ellipsis ? 2u : 0u) + 1u > cap)
            break;
        memcpy(dst + pos, p, avail);
        pos += avail;
        cols += w;
        p += avail;
    }
    if (need_ellipsis && pos + 3u <= cap) {
        dst[pos++] = '.';
        dst[pos++] = '.';
    }
    dst[pos] = '\0';
}

static void refresh_module_ui_strings(size_t i)
{
    if (i >= PILOT_MODULE_CATALOG_MAX)
        return;
    const PilotMenuStrings *s = ui_str();
    const char *tag = g_mod_enabled[i] ? "[_ON]" : "[OFF]";
    format_list_label_truncated(g_mod_list_labels[i],
                                sizeof(g_mod_list_labels[i]),
                                NULL, g_mod_titles[i],
                                PILOT_LIST_TITLE_MAX_COLS);
    snprintf(g_mod_status_bufs[i], sizeof(g_mod_status_bufs[i]),
             s->status_fmt,
             g_mod_enabled[i] ? s->status_enabled : s->status_disabled,
             g_pilot_drive_letter, g_mod_names[i]);
    snprintf(g_mod_toggle_bufs[i], sizeof(g_mod_toggle_bufs[i]),
             s->module_toggle_fmt, tag);
}

