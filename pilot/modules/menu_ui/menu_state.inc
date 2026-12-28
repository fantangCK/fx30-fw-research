/* Included as one translation unit; split for maintenance only. */
typedef void (*tree_insert_fn)(void *tree_this, const void *start,
                               const void *end);
typedef void *(*ctrl_factory_fn)(void *buf, void *arg1, void *arg2, void *arg3,
                                 uint32_t arg4);
typedef void *(*view_factory_fn)(void *buf, void *arg1, void *arg2,
                                 uint32_t pool_idx, uint32_t screen_id);
typedef void (*view_update_fn)(void *view, uint32_t flag);
typedef void (*text_set_rid_fn)(void *sprite, uint32_t rid);
typedef void (*text_set_cstr_fn)(void *sprite, const char *str);
typedef uint32_t (*ctrl_event_fn)(void *ctrl, void *ev);
typedef void (*generic_open_fn)(void *ctrl, void *a, void *b, void *c);

typedef uint32_t (*menu_item_check_fn)(uint32_t item_id);
typedef void (*menu_item_open_fn)(uint32_t item_id);
typedef void (*cursor_move_fn)(void *cursor_obj);

struct menu_row_entry {
    uint64_t group_id;
    uint64_t setting_desc;
    uint64_t non_setting_desc;
};

struct tree_reg_entry {
    uint64_t group_id;
    uint64_t desc_ptr;
};

/* ---------- Declarative Pages ---------- */

static PilotUiComponent g_version_components[] = {
    {
        .kind = PILOT_UI_COMP_TEXT,
        .label = NULL,
        .x = 48,
        .y = 82,
        .w = 544,
        .h = 42,
    },
    {
        .kind = PILOT_UI_COMP_TEXT,
        .label = PILOT_UI_DESC_STRING,
        .x = 48,
        .y = 138,
        .w = 544,
        .h = 180,
    },
};

static PilotUiPage g_pilot_version_page = {
    .kind = PILOT_UI_PAGE_DETAIL,
    .title = "Pilot Version",
    .components = g_version_components,
    .component_count =
        sizeof(g_version_components) / sizeof(g_version_components[0]),
};

enum pilot_root_row_kind {
    PILOT_ROOT_ROW_NONE = 0,
    PILOT_ROOT_ROW_VERSION = 1,
    PILOT_ROOT_ROW_MODULE = 2,
    PILOT_ROOT_ROW_PREV_PAGE = 3,
    PILOT_ROOT_ROW_NEXT_PAGE = 4,
    PILOT_ROOT_ROW_ERROR = 5,
    PILOT_ROOT_ROW_DEBUG_DUMMY = 6,
};

static PilotUiComponent g_manifest_error_components[] = {
    {
        .kind = PILOT_UI_COMP_TEXT,
        .label = NULL,
        .x = 48,
        .y = 82,
        .w = 544,
        .h = 180,
    },
};

static PilotUiPage g_manifest_error_page = {
    .kind = PILOT_UI_PAGE_DETAIL,
    .title = "modules.json Error",
    .components = g_manifest_error_components,
    .component_count =
        sizeof(g_manifest_error_components) / sizeof(g_manifest_error_components[0]),
};

static PilotUiComponent g_debug_dummy_components[] = {
    {
        .kind = PILOT_UI_COMP_TEXT,
        .label = NULL,
        .x = 48,
        .y = 82,
        .w = 544,
        .h = 180,
    },
};

static PilotUiPage g_debug_dummy_page = {
    .kind = PILOT_UI_PAGE_DETAIL,
    .title = "Debug Dummy Module",
    .components = g_debug_dummy_components,
    .component_count =
        sizeof(g_debug_dummy_components) / sizeof(g_debug_dummy_components[0]),
};

static PilotUiComponent g_root_components[PILOT_LIST_ITEMS_MAX];
static uint8_t g_root_row_kinds[PILOT_LIST_ITEMS_MAX];
static int g_root_row_mod_idx[PILOT_LIST_ITEMS_MAX];
static size_t g_root_page_index;
static size_t g_root_page_count = 1u;
static int g_debug_fill_enabled;
static char g_debug_dummy_labels[PILOT_LIST_ITEMS_MAX][32];
static int g_manifest_valid;
static char g_manifest_io_buf[PILOT_MANIFEST_CAPACITY];

static PilotUiComponent g_module_detail_comps[PILOT_MODULE_CATALOG_MAX][3];
static PilotUiPage g_modules_detail_pages[PILOT_MODULE_CATALOG_MAX];
static char g_mod_names[PILOT_MODULE_CATALOG_MAX][PILOT_MODULE_NAME_CAPACITY];
static char g_mod_titles[PILOT_MODULE_CATALOG_MAX][64];
static char g_mod_list_labels[PILOT_MODULE_CATALOG_MAX][80];
static char g_mod_status_bufs[PILOT_MODULE_CATALOG_MAX][160];
static char g_mod_desc_bufs[PILOT_MODULE_CATALOG_MAX][256];
static char g_mod_toggle_bufs[PILOT_MODULE_CATALOG_MAX][48];
static int g_mod_enabled[PILOT_MODULE_CATALOG_MAX];
static int g_mods_loaded;
static size_t g_mod_count;
static char g_pilot_drive_letter = 'A';
static char g_menu_title[64] = PILOT_MENU_TITLE_DEFAULT;
static char g_menu_title_paged[96] = PILOT_MENU_TITLE_DEFAULT;

static const PilotUiPage *build_root_page(void *user);

static PilotUiPage g_pilot_root_page = {
    .kind = PILOT_UI_PAGE_LIST,
    .title = PILOT_MENU_TITLE_DEFAULT,
    .components = g_root_components,
    .component_count = 0,
    .build_dynamic = build_root_page,
};

/* Slot indices in 0x4FD7130 (0x1C3) available for text components */
static const uint32_t g_text_layout_indices[PILOT_TEXT_SLOTS_MAX] = {
    6u,  /* No2_bodyinformation */
    10u, /* No3_versionbody */
    5u,  /* No4_lensinformation */
    9u,  /* No5_versionlens */
};

static const PilotApi *g_api;
static uintptr_t g_appfw_base;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int g_installed;

static const PilotUiPage *g_active_page = &g_pilot_root_page;
static const PilotUiPage *g_pending_list_page;
static int g_in_pilot_293;
static void *g_active_293_view;
static void *g_active_293_ctrl;
static int g_page_stack_depth;
static const char *g_slot_strings[PILOT_TEXT_SLOTS_MAX];
static const char *g_list_strings[PILOT_LIST_ITEMS_MAX];
static const char *g_subitem_strings[PILOT_SUBITEM_MAX];
static const PilotUiPage *g_detail_page = &g_pilot_version_page;
static int g_pilot_detail_active;
static int g_detail_has_toggle;
static int g_detail_module_index = -1;
static uint32_t g_saved_root_item = PILOT_ITEM_ID_BASE;
static const char *g_toggle_string = "";
static void *g_active_1c3_view;
static void *g_toggle_text_sprite;
static void *g_status_text_sprite;
static void *g_desc_text_sprite;

static void *g_list_item_sprites[PILOT_LIST_ITEMS_MAX];

static PilotUiPage g_mod_opt_pages[PILOT_MODULE_CATALOG_MAX];
static PilotUiComponent g_active_opt_comps[PILOT_SUBITEM_MAX];
static char g_active_opt_labels[PILOT_SUBITEM_MAX][80];
static char g_active_opt_values[PILOT_SUBITEM_MAX][48];

static void pilot_apply_pending_list_page(void);

static uint8_t g_menu_table[APPFW_MENU_TABLE_SIZE] __attribute__((aligned(16)));
static uint8_t g_desc[APPFW_DESC_SIZE + PILOT_LIST_ITEMS_MAX * APPFW_ITEM_ENTRY_SIZE]
    __attribute__((aligned(16)));
static struct tree_reg_entry g_tree_entry __attribute__((aligned(16)));
static uint8_t g_stock_item_desc[APPFW_ITEM_DESC_SIZE] __attribute__((aligned(16)));
static uint8_t g_stock_nonsetting_desc[APPFW_DESC_SIZE] __attribute__((aligned(16)));
static uint8_t g_item_descs[PILOT_LIST_ITEMS_MAX][APPFW_ITEM_DESC_SIZE]
    __attribute__((aligned(16)));
static uint8_t g_item_nonsetting_descs[PILOT_LIST_ITEMS_MAX]
    [APPFW_DESC_SIZE + PILOT_SUBITEM_MAX * APPFW_ITEM_ENTRY_SIZE]
    __attribute__((aligned(16)));
static struct tree_reg_entry g_item_tree_entries[PILOT_LIST_ITEMS_MAX]
    __attribute__((aligned(16)));
static uint8_t g_subitem_descs[PILOT_SUBITEM_MAX][APPFW_ITEM_DESC_SIZE]
    __attribute__((aligned(16)));
static uint8_t g_subitem_nonsetting_descs[PILOT_SUBITEM_MAX][APPFW_DESC_SIZE]
    __attribute__((aligned(16)));
static struct tree_reg_entry g_subitem_tree_entries[PILOT_SUBITEM_MAX]
    __attribute__((aligned(16)));

static uint8_t g_page_table[APPFW_PAGE_STOCK_COUNT * APPFW_PAGE_ENTRY_SIZE]
    __attribute__((aligned(16)));

static uint8_t g_layout_1c3_stock[APPFW_LAYOUT_1C3_ITEMS * APPFW_LAYOUT_ITEM_SIZE]
    __attribute__((aligned(16)));
static uint8_t g_layout_1c3[APPFW_LAYOUT_1C3_ITEMS * APPFW_LAYOUT_ITEM_SIZE]
    __attribute__((aligned(16)));
static uintptr_t g_orig_layout_1c3;

static uint8_t g_ctrl_items_1c3_stock[APPFW_LAYOUT_1C3_ITEMS * APPFW_CTRL_ITEM_SIZE]
    __attribute__((aligned(16)));
static uint8_t g_ctrl_items_1c3[APPFW_LAYOUT_1C3_ITEMS * APPFW_CTRL_ITEM_SIZE]
    __attribute__((aligned(16)));
static uintptr_t g_orig_ctrl_items_1c3;

static uint8_t g_layout_293_stock[APPFW_LAYOUT_293_ITEMS * APPFW_LAYOUT_ITEM_SIZE]
    __attribute__((aligned(16)));
static uint8_t g_layout_293[APPFW_LAYOUT_293_ITEMS * APPFW_LAYOUT_ITEM_SIZE]
    __attribute__((aligned(16)));
static uintptr_t g_orig_layout_293;

static uintptr_t g_view_vtable_1c3[VIEW_VTABLE_SLOTS] __attribute__((aligned(16)));
static int g_view_vtable_1c3_ready;
static uintptr_t g_view_vtable_293[VIEW_VTABLE_SLOTS] __attribute__((aligned(16)));
static int g_view_vtable_293_ready;

static ctrl_factory_fn g_orig_ctrl_factory_1c3;
static view_factory_fn g_orig_view_factory_1c3;
static view_update_fn g_orig_view_update_1c3;
static ctrl_factory_fn g_orig_ctrl_factory_292;
static ctrl_factory_fn g_orig_ctrl_factory_293;
static view_factory_fn g_orig_view_factory_293;
static view_update_fn g_orig_view_update_293;
static ctrl_event_fn g_orig_btn_confirm;
static ctrl_event_fn g_orig_btn_right;
static ctrl_event_fn g_orig_btn_left;
static ctrl_event_fn g_orig_btn_back;
static ctrl_event_fn g_orig_btn_back2;
static ctrl_event_fn g_orig_1c3_confirm;
static text_set_rid_fn g_orig_set_string_rid;
static text_set_cstr_fn g_orig_set_string_cstr;
typedef int (*pilot_cl_current_fn)(void);
static pilot_cl_current_fn g_cl_current;

static int g_lang_list_dirty;
static int g_lang_sprites_dirty;
static void pilot_refresh_language_rows(void);
static int pilot_reopen_opt_page(void *ctrl, size_t mod_idx, uint32_t focus_item);

static void ui_log(const char *msg)
{
    if (g_api && g_api->log && g_api->log->print)
        (void)g_api->log->print(msg);
}

#define PILOT_UI_REGISTRY_ON_LOG(msg) ui_log(msg)
#include "pilot_ui_registry_core.inc"

static _Atomic PilotMenuLang g_menu_lang = PILOT_LANG_EN;
static PilotMenuLang g_menu_lang_synced = PILOT_LANG_EN;
static int g_syncing_test_lang;
static void menu_ensure_reg_hooks(void);

#include "pilot_ui_navigation.inc"

