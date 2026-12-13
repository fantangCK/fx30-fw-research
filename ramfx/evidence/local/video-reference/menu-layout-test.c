#include <stdint.h>
#include <assert.h>
enum { LV_CAT, LV_RAW, LV_BURST, LV_LOOKS, LV_VIDEO, LV_OG, LV_OS, LV_QUALITY, LV_VIDEO_REF, LEVEL_COUNT };
enum { ACT_OPEN, ACT_RAW, ACT_BURST, ACT_LOOK, ACT_OG_MODE, ACT_OS_MODE, ACT_QUALITY, ACT_VIDEO_REF };
enum { AV_ALWAYS, AV_RAW, AV_BURST, AV_OG };
#define SLOT_COUNT 6
static const struct rowdef {
    const char *label;
    uint8_t action, value, avail;
} level_rows[LEVEL_COUNT][SLOT_COUNT] = {
    [LV_CAT] = {
        {"RAW Settings",   ACT_OPEN,  LV_RAW,   AV_ALWAYS},
        {"Burst Settings", ACT_OPEN,  LV_BURST, AV_ALWAYS},
#ifdef RAMFX_LOOK_LABEL_PREVIEW
        {"Creative Looks", ACT_OPEN,  LV_LOOKS, AV_ALWAYS},
#endif
        {"Video Settings", ACT_OPEN, LV_VIDEO, AV_ALWAYS},
    },
    [LV_VIDEO] = {
        {"Open Gate (OG)", ACT_OPEN, LV_OG, AV_ALWAYS},
        {"Oversampling (OS)", ACT_OPEN, LV_OS, AV_ALWAYS},
        {"Quality", ACT_OPEN, LV_QUALITY, AV_OG},
        {"Display / Playback [Ref]", ACT_OPEN, LV_VIDEO_REF, AV_ALWAYS},
    },
    [LV_OG] = {
        {"OG: Stock", ACT_OG_MODE, 0, AV_ALWAYS},
        {"OG: XAVC S 4K", ACT_OG_MODE, 1, AV_ALWAYS},
        {"XAVC HS 4K 23.98/25p [Ref]", ACT_VIDEO_REF, 0, AV_ALWAYS},
        {"XAVC S 4K 50p [Ref]", ACT_VIDEO_REF, 1, AV_ALWAYS},
        {"XAVC HS 4K 50p [Ref]", ACT_VIDEO_REF, 1, AV_ALWAYS},
        {"XAVC S-I 4K 24/25/50p [Ref]", ACT_VIDEO_REF, 2, AV_ALWAYS},
    },
    [LV_OS] = {
        {"HD OS: Stock", ACT_OS_MODE, 0, AV_ALWAYS},
        {"HD OS: 59.94p / 50p", ACT_OS_MODE, 1, AV_ALWAYS},
    },
    [LV_VIDEO_REF] = {
        {"3:2 Playback Fix [Ref]", ACT_VIDEO_REF, 2, AV_ALWAYS},
        {"1.3x De-Squeeze [Ref]", ACT_VIDEO_REF, 2, AV_ALWAYS},
    },
    [LV_QUALITY] = {
        {"60M 4:2:0", ACT_QUALITY, 0, AV_OG},
        {"100M 4:2:0", ACT_QUALITY, 1, AV_OG},
        {"4:2:2", ACT_QUALITY, 2, AV_OG},
    },
    [LV_RAW] = {
        {"RAW: Lossless",     ACT_RAW, 1, AV_RAW},
        {"RAW: Compressed",   ACT_RAW, 5, AV_RAW},
        {"RAW: Uncompressed", ACT_RAW, 0, AV_RAW},
    },
    [LV_BURST] = {
        {"Burst: Hi+",    ACT_BURST, 0, AV_BURST},
        {"Burst: Hi",     ACT_BURST, 1, AV_BURST},
        {"Burst: Mid",    ACT_BURST, 2, AV_BURST},
        {"Burst: Lo",     ACT_BURST, 3, AV_BURST},
        {"Drive: Single", ACT_BURST, 4, AV_BURST},
    },
    [LV_LOOKS] = {
        {"Looks: Stock",    ACT_LOOK, 0, AV_ALWAYS},
#ifdef RAMFX_LOOK_LABEL_PREVIEW
        {"FL2-FL3 Preview", ACT_LOOK, 1, AV_ALWAYS},
        {"Fujifilm Preview", ACT_LOOK, 2, AV_ALWAYS},
        {"Leica Preview", ACT_LOOK, 3, AV_ALWAYS},
#else
        {"Looks: FL2-FL3",  ACT_LOOK, 1, AV_ALWAYS},
        {"Looks: Fujifilm", ACT_LOOK, 2, AV_ALWAYS},
        {"Looks: Leica",    ACT_LOOK, 3, AV_ALWAYS},
#endif
    },
};
static const uint8_t level_count[LEVEL_COUNT] = {
#ifdef RAMFX_LOOK_LABEL_PREVIEW
    [LV_CAT] = 4,
#else
    [LV_CAT] = 3,
#endif
    [LV_RAW] = 3, [LV_BURST] = 5, [LV_LOOKS] = 4,
    [LV_VIDEO] = 4, [LV_OG] = 6, [LV_OS] = 2, [LV_QUALITY] = 3,
    [LV_VIDEO_REF] = 2
};
static int parent_level(int level)
{
    switch (level) {
    case LV_OG:
    case LV_OS:
    case LV_QUALITY:
    case LV_VIDEO_REF:
        return LV_VIDEO;
    default:
        return LV_CAT;
    }
}

int main(void) {
    for (unsigned level=0; level<LEVEL_COUNT; level++) {
        unsigned n=0;
        while (n<SLOT_COUNT && level_rows[level][n].label) ++n;
        assert(n==level_count[level]);
    }
    assert(level_rows[LV_CAT][level_count[LV_CAT]-1].value == LV_VIDEO);
    int children[]={LV_OG,LV_OS,LV_QUALITY};
    for (unsigned i=0;i<3;i++) {
        assert(level_rows[LV_VIDEO][i].action==ACT_OPEN);
        assert(level_rows[LV_VIDEO][i].value==children[i]);
        assert(parent_level(children[i])==LV_VIDEO);
    }
    assert(parent_level(LV_VIDEO)==LV_CAT);
    assert(level_rows[LV_VIDEO][3].value==LV_VIDEO_REF);
    assert(parent_level(LV_VIDEO_REF)==LV_VIDEO);
    for (int i=2;i<6;i++) assert(level_rows[LV_OG][i].action==ACT_VIDEO_REF);
    for (int i=0;i<2;i++) assert(level_rows[LV_VIDEO_REF][i].action==ACT_VIDEO_REF);
    assert(level_rows[LV_VIDEO][2].avail==AV_OG);
    assert(level_rows[LV_OG][0].value==0 && level_rows[LV_OG][1].value==1);
    assert(level_rows[LV_OS][0].value==0 && level_rows[LV_OS][1].value==1);
}
