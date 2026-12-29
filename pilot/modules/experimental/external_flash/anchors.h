/* FX30 6.01 external-flash evidence framework: host-only static metadata.
 * No entry here is a device interface, write recipe, or activation path.
 * Copyright (C) 2026 Pilot contributors. GPL-3.0-only. */
#ifndef FX30_EXTERNAL_FLASH_ANCHORS_H
#define FX30_EXTERNAL_FLASH_ANCHORS_H
#include <stddef.h>
#include <stdint.h>

typedef enum {
    FX30_FLASH_LAYER_MENU=0,
    FX30_FLASH_LAYER_INTERLOCK,
    FX30_FLASH_LAYER_HOTSHOE,
    FX30_FLASH_LAYER_CP_STATE,
    FX30_FLASH_LAYER_TEST_REQUEST,
    FX30_FLASH_LAYER_EXPOSURE_SYNC,
    FX30_FLASH_LAYER_TTL_PREFLASH,
    FX30_FLASH_LAYER_EXIF,
    FX30_FLASH_LAYER_COUNT
} Fx30FlashLayer;

typedef enum {
    FX30_FLASH_STATE_UNKNOWN=0,
    FX30_FLASH_STATE_PRESENT,
    FX30_FLASH_STATE_ABSENT,
    FX30_FLASH_STATE_CONTRADICTED
} Fx30FlashState;

typedef struct {
    Fx30FlashState layer[FX30_FLASH_LAYER_COUNT];
} Fx30FlashEvidence;

typedef struct {
    uint32_t cp_va;
    uint16_t liroseq_offset;
    const char *operation;
    const char *meaning;
} Fx30FlashCpPoint;

/* Thumb-disassembly observations in the local FX30 6.01 cpapp-b.bin.
 * They describe where stock software stores state; they are not commands to send. */
static const Fx30FlashCpPoint fx30_flash_cp_points[]={
    {0x30DB50u,0x654u,"SET_STROBE_MODE","request +8 stored by stock code"},
    {0x30DB50u,0x658u,"SET_STROBE_MODE","request +9 stored by stock code"},
    {0x30DB50u,0x65cu,"SET_STROBE_MODE","byte count incremented by stock code"},
    {0x30DCF4u,0x664u,"flash compensation","stock write location; value meaning undecoded"},
    {0x30DD06u,0x668u,"flash compensation","stock write location; value meaning undecoded"},
    {0x30E52Eu,0x66cu,"charge permission","stock write location; value meaning undecoded"},
    {0x30E5E6u,0x670u,"hotshoe flash","stock write location; value meaning undecoded"},
    {0x30FBEAu,0x684u,"control mode","stock write location; value meaning undecoded"},
    {0x30FCD2u,0x688u,"external flash","stock write location; value meaning undecoded"},
    {0x3109C2u,0x6a4u,"manual power","power level"}
};

/* Static call chain for the distinct test-flash request.  The final data
 * location 0x015D5F00 is a stock RAM state flag, never a value to poke. */
static const uint32_t fx30_flash_test_chain[]={
    0x310600u,0x81040Eu,0x80DDBCu,0x7F5AACu
};
#define FX30_FLASH_TEST_FLAG_VA 0x015D5F00u
#define FX30_FLASH_TEST_READ_VA 0x7F5A72u

static inline const char *fx30_flash_layer_name(Fx30FlashLayer layer)
{
    static const char *const names[FX30_FLASH_LAYER_COUNT]={
        "menu visibility","shutter interlock","hotshoe recognition",
        "CP state tracking","test-flash request","exposure synchronization",
        "TTL/preflash","EXIF reporting"
    };
    return (unsigned)layer<FX30_FLASH_LAYER_COUNT?names[layer]:"unknown";
}

/* Positive evidence is required for every core layer.  TTL and EXIF are
 * reporting features and remain outside the core firing chain. */
static inline Fx30FlashLayer fx30_flash_first_gap(const Fx30FlashEvidence *e)
{
    if(!e) return FX30_FLASH_LAYER_MENU;
    for(unsigned i=0;i<=(unsigned)FX30_FLASH_LAYER_EXPOSURE_SYNC;i++)
        if(e->layer[i]!=FX30_FLASH_STATE_PRESENT) return (Fx30FlashLayer)i;
    return FX30_FLASH_LAYER_COUNT;
}

static inline int fx30_flash_core_evidence_complete(const Fx30FlashEvidence *e)
{
    return fx30_flash_first_gap(e)==FX30_FLASH_LAYER_COUNT;
}

/* Ideal rolling-shutter common-integration window in microseconds.  Real
 * trigger delay, flash pulse shape, mode selection and sensor timing are not
 * modeled, so a nonzero result is only a test bound, not sync evidence. */
static inline uint32_t fx30_flash_ideal_common_window_us(uint32_t exposure_us,
                                                         uint32_t first_last_line_us)
{
    return exposure_us>first_last_line_us?exposure_us-first_last_line_us:0u;
}
#endif
