#include "menu-render.h"
#include <stddef.h>
/* Menu text/render helpers; included by native-menu.c. */

#ifdef RAMFX_CL_LMAT
/* FX30 6.01 string_english_f.uxc plain Creative Look labels.
   Glyph resources used for the original slot icons are outside this table. */
const char *matrix_label(uint32_t rid, int pack)
{
    static const struct {
        uint32_t rid;
        const char *labels[3];
    } names[] = {
        {0x021c770c, {NULL, "Provia", "Leica Classic"}},           /* ST */
        {0x021c69ba, {NULL, "Astia", "Leica Contemporary"}},       /* PT */
        {0x021c6ab8, {NULL, "Velvia", "Leica Eternal"}},            /* VV */
        {0x021c7864, {NULL, "Classic Neg.", "Leica M9 CCD"}},       /* VV2 */
        {0x021c6cb6, {NULL, "Classic Chrome", "Leica Chrome"}},    /* FL */
        {0x021c69c6, {"FL2", "Pro Neg. Hi", "Leica Brass"}},        /* IN */
        {0x021c6b10, {"FL3", "Eterna", "Leica Teal"}},              /* SH */
#ifdef RAMFX_LOOK_TONE
        {0x021c7091, {NULL, "Acros", "Leica Mono HC"}},            /* BW */
#endif
    };
    if (pack < 1 || pack > 3)
        return NULL;

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); ++i) {
#ifdef RAMFX_LOOK_CHECK
        /* FX30 6.01 Creative Look row help IDs, verified with English UXC. */
        static const uint32_t help[] = {
            0x021c752e,0x0204e581,0x021c691b,0x021c774b,0x021c6ca7,0x021c6ef0,0x021c6111,0x0204e587
        };
        if (rid == help[i]) __atomic_fetch_or(&look_help, 1u<<i, __ATOMIC_RELAXED);
        if (rid == names[i].rid) __atomic_fetch_or(&look_names, 1u<<i, __ATOMIC_RELAXED);
#endif
        if (rid == names[i].rid)
            return names[i].labels[pack - 1];
    }
    return NULL;
}
#endif

void set_text(void *sprite, uint32_t rid)
{
#ifdef RAMFX_SUBMENU
    /* Positional text resolution: our own rids map 1:1 to slots, and the stock
       rids the cursor-resolution thread produces (through the unsubscripted
       stock table, because the paint substitution is thread-local) map back to
       the same slots.  Either way the slot's current label is correct. */
    if (our_group()) {
        for (uint32_t i = 0; i < SLOT_COUNT; ++i)
            if (rid == ACTION_RID + i) {
                original_cstr(sprite, action_text[i][0] ? action_text[i] : "");
                return;
            }
        for (uint32_t i = 0; i < SLOT_COUNT; ++i)
            if (rid == stock_rids[i]) {
                original_cstr(sprite, action_text[i][0] ? action_text[i] : "");
                return;
            }
    }
    switch (rid) {
    case 0x0204e07cu:
    case 0x0204e6d8u:
    case 0x021c7c6cu:
    case 0x021c7c6du:
    case 0x0204e62bu: case 0x021c64f0u:
    case 0x0204e100u: case 0x021c61dcu:
    case 0x0204e39au: case 0x021c6710u:
    case 0x021c79adu: case 0x021c7876u:
    case 0x021c7788u: case 0x021c6b11u:
    case 0x0204e91cu: case 0x021c7923u:
    case 0x0204e919u: case 0x021c6679u:
    case 0x021c6692u: case 0x021c6f88u:
    case 0x021c646cu: case 0x021c6d1fu:
    case 0x021c7b16u: case 0x021c6ec7u:
    case 0x021c7801u: case 0x021c6e03u:
    case 0x021c6291u: case 0x021c675cu:
        if (our_group())
            rid = EMPTY_RID;
        break;
    }
#endif
#ifdef RAMFX_CL_LMAT
    const char *look_label = matrix_label(rid, ramfx_cl_current());
    if (look_label) {
        original_cstr(sprite, look_label);
        return;
    }
#endif
    if (rid == LABEL_RID || rid == EMPTY_RID)
        original_cstr(sprite, rid == LABEL_RID ? "RAMFX" : "");
    else
        original_rid(sprite, rid);
}


