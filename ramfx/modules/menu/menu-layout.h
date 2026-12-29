#ifndef RAMFX_MENU_LAYOUT_H
#define RAMFX_MENU_LAYOUT_H

#include "menu-types.h"

/* Menu data only: behavior lives in feature modules and native-menu.c dispatch. */
enum { LV_CAT, LV_RAW, LV_BURST, LV_LOOKS, LV_RESET, LV_OG, LV_DIAG, LV_QUALITY, LV_REC, LV_REC_RES, LV_REC_CODEC, LV_REC_RATE, LV_VERSION, LV_FAN, LV_FAN_CONFIRM, LV_ADC14, LV_SENSOR, LV_TRACE, LV_HS200M,
#ifdef RAMFX_DIAGNOSTICS
       LV_STILL_FAN,
#endif
       LEVEL_COUNT };
enum { ACT_OPEN, ACT_RAW, ACT_BURST, ACT_LOOK, ACT_OG_MODE, ACT_OS_MODE, ACT_QUALITY, ACT_INFO, ACT_REC_PICK, ACT_RESET, ACT_CANCEL, ACT_FAN, ACT_ADC14, ACT_HS200M, ACT_STILL_FAN };
enum { AV_ALWAYS, AV_RAW, AV_BURST, AV_QUALITY };
#define SLOT_COUNT 6
static const struct rowdef level_rows[LEVEL_COUNT][SLOT_COUNT] = {
    [LV_CAT] = {
        {"Video Mode", ACT_OPEN, LV_OG, AV_ALWAYS},
        {"Recording", ACT_OPEN, LV_REC, AV_ALWAYS},
#ifdef RAMFX_CL_LMAT
        {"Looks", ACT_OPEN, LV_LOOKS, AV_ALWAYS},
#endif
        {"RAW Type", ACT_OPEN, LV_RAW, AV_ALWAYS},
        {"Drive", ACT_OPEN, LV_BURST, AV_ALWAYS},
        {"System", ACT_OPEN, LV_VERSION, AV_ALWAYS},
    },
    [LV_FAN] = {
        {"Auto", ACT_FAN, 0, AV_ALWAYS},
        {"Minimum", ACT_FAN, 1, AV_ALWAYS},
        {"Off in Rec", ACT_FAN, 2, AV_ALWAYS},
        {"Always Off", ACT_OPEN, LV_FAN_CONFIRM, AV_ALWAYS},
#ifdef RAMFX_DIAGNOSTICS
        {"Still Fan", ACT_OPEN, LV_STILL_FAN, AV_ALWAYS},
#endif
    },
#ifdef RAMFX_DIAGNOSTICS
    [LV_STILL_FAN] = {
        {"Read Controller", ACT_STILL_FAN, STILL_READ, AV_ALWAYS},
        {"Off", ACT_STILL_FAN, STILL_OFF, AV_ALWAYS},
        {"On (Auto only)", ACT_STILL_FAN, STILL_ON, AV_ALWAYS},
        {"Cancel", ACT_CANCEL, 0, AV_ALWAYS},
    },
#endif
    [LV_FAN_CONFIRM] = {
        {"Cancel", ACT_CANCEL, 0, AV_ALWAYS},
        {"Overheat Risk: Confirm", ACT_FAN, 3, AV_ALWAYS},
    },
    [LV_ADC14] = {
#ifdef RAMFX_PARAMS_V5
        {"Read A000 / A100", ACT_INFO, 0, AV_ALWAYS},
        {"A000", ACT_INFO, 1, AV_ALWAYS},
        {"A100", ACT_INFO, 2, AV_ALWAYS},
        {"Param", ACT_INFO, 3, AV_ALWAYS},

#else
        {"Probe CP Mode", ACT_ADC14, 0, AV_ALWAYS},
        {"ADC12 Control 0xa100", ACT_ADC14, 1, AV_ALWAYS},
        {"ADC14 Candidate 0xa000", ACT_ADC14, 2, AV_ALWAYS},

        {"Last Result", ACT_INFO, 0, AV_ALWAYS},
#endif
    },
#ifdef RAMFX_SENSOR_LAB
#ifdef RAMFX_SENSOR_TRACE
    [LV_TRACE] = {
        {"Start Capture 8s", ACT_INFO, 0, AV_ALWAYS},
        {"Stop Capture", ACT_INFO, 1, AV_ALWAYS},
        {"Status", ACT_INFO, 2, AV_ALWAYS},
        {"Transitions", ACT_INFO, 3, AV_ALWAYS},
        {"Shadow", ACT_INFO, 4, AV_ALWAYS},
        {"Reads", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_SENSOR] = {
        {"Capture A", ACT_INFO, 0, AV_ALWAYS},
        {"Capture B", ACT_INFO, 1, AV_ALWAYS},
        {"A: not read", ACT_INFO, 2, AV_ALWAYS},
        {"B: not read", ACT_INFO, 3, AV_ALWAYS},
        {"A data", ACT_INFO, 4, AV_ALWAYS},
        {"B data", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_VERSION] = {
        {"Fan Control", ACT_OPEN, LV_FAN, AV_ALWAYS},
#ifdef RAMFX_ADC14_LAB
#ifdef RAMFX_PARAMS_V6
        {"ADC14 Params V6", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#elif defined(RAMFX_PARAMS_V5)
        {"ADC14 Params V5", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#else
        {"ADC14 Test", ACT_OPEN, LV_ADC14, AV_ALWAYS},
#endif
#ifdef RAMFX_SENSOR_LAB
        {"Sensor Mode", ACT_OPEN, LV_SENSOR, AV_ALWAYS},
#ifdef RAMFX_SENSOR_TRACE
#ifdef RAMFX_WATCH_V8
        {"ADC14 Watch V8 (RO)", ACT_OPEN, LV_TRACE, AV_ALWAYS},
#else
        {"Sensor Trace V9", ACT_OPEN, LV_TRACE, AV_ALWAYS},
#endif
#endif
#endif
#endif
        {"Reset", ACT_OPEN, LV_RESET, AV_ALWAYS},
#ifdef RAMFX_DIAGNOSTICS
        {"Diagnostics", ACT_OPEN, LV_DIAG, AV_ALWAYS},
#endif
    },
#ifdef RAMFX_DIAGNOSTICS
    [LV_DIAG] = {
        {"Last Error", ACT_INFO, 0, AV_ALWAYS},
        {"Look Status", ACT_INFO, 1, AV_ALWAYS},
#ifdef RAMFX_LOOK_CHECK
        {"Check Looks", ACT_INFO, 2, AV_ALWAYS},
#else
        {"Context", ACT_INFO, 2, AV_ALWAYS},
#endif
        {"Start Trace", ACT_INFO, 3, AV_ALWAYS},
        {"State", ACT_INFO, 4, AV_ALWAYS},
        {"Highest Temp", ACT_INFO, 5, AV_ALWAYS},
    },
#endif
    [LV_RESET] = {
        {"Cancel", ACT_CANCEL, 0, AV_ALWAYS},
        {"Reset Effects", ACT_RESET, 0, AV_ALWAYS},
    },
    [LV_OG] = {
        {"Standard", ACT_OG_MODE, 0, AV_ALWAYS},
#if RAMFX_OG4_HS422_LAB
        {"4K OG+PB (HS50 Lab)", ACT_OG_MODE, 1, AV_ALWAYS},
#else
        {"4K OG+PB", ACT_OG_MODE, 1, AV_ALWAYS},
#endif
        {"5.7K OG", ACT_OG_MODE, 2, AV_ALWAYS},
        {"HD OS", ACT_OS_MODE, 1, AV_ALWAYS},
    },
    [LV_REC] = {
        {"Resolution", ACT_OPEN, LV_REC_RES, AV_ALWAYS},
        {"Codec", ACT_OPEN, LV_REC_CODEC, AV_ALWAYS},
        {"Frame Rate", ACT_OPEN, LV_REC_RATE, AV_ALWAYS},
        {"Bitrate", ACT_OPEN, LV_QUALITY, AV_QUALITY},
        {"TV System", ACT_INFO, 0, AV_ALWAYS},
        {"HS 45M Rung", ACT_OPEN, LV_HS200M, AV_ALWAYS},
    },
    [LV_HS200M] = {
        {"HS Rung Toggle", ACT_HS200M, 2, AV_ALWAYS},
        {"200M 4:2:0 10bit", ACT_HS200M, 1, AV_ALWAYS},
        {"45M 4:2:0 10bit", ACT_HS200M, 0, AV_ALWAYS},
    },
    [LV_REC_RES] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_REC_CODEC] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_REC_RATE] = {
        {"", ACT_REC_PICK, 0, AV_ALWAYS},
        {"", ACT_REC_PICK, 1, AV_ALWAYS},
        {"", ACT_REC_PICK, 2, AV_ALWAYS},
        {"", ACT_REC_PICK, 3, AV_ALWAYS},
        {"", ACT_REC_PICK, 4, AV_ALWAYS},
        {"", ACT_REC_PICK, 5, AV_ALWAYS},
    },
    [LV_QUALITY] = {
        {"", ACT_QUALITY, 0, AV_ALWAYS},
        {"", ACT_QUALITY, 1, AV_ALWAYS},
        {"", ACT_QUALITY, 2, AV_ALWAYS},
        {"", ACT_QUALITY, 3, AV_ALWAYS},
        {"", ACT_QUALITY, 4, AV_ALWAYS},
    },
    [LV_RAW] = {
        {"Uncompressed", ACT_RAW, 0, AV_RAW},
        {"Lossless", ACT_RAW, 1, AV_RAW},
        {"Compressed", ACT_RAW, 5, AV_RAW},
    },
    [LV_BURST] = {
        {"Single", ACT_BURST, 4, AV_BURST},
        {"Hi+", ACT_BURST, 0, AV_BURST},
        {"Hi", ACT_BURST, 1, AV_BURST},
        {"Mid", ACT_BURST, 2, AV_BURST},
        {"Lo", ACT_BURST, 3, AV_BURST},
    },
    [LV_LOOKS] = {
        {"Original", ACT_LOOK, 0, AV_ALWAYS},
        {"FL2/FL3", ACT_LOOK, 1, AV_ALWAYS},
        {"Fujifilm", ACT_LOOK, 2, AV_ALWAYS},
        {"Leica", ACT_LOOK, 3, AV_ALWAYS},
#ifdef RAMFX_LOOK_SWAP
        {"RB Swap", ACT_LOOK, 4, AV_ALWAYS},
#endif
    },
};
static const uint8_t level_count[LEVEL_COUNT] = {
#ifdef RAMFX_CL_LMAT
    [LV_CAT] = 6,
#else
    [LV_CAT] = 5,
#endif
    [LV_OG] = 4,
#ifdef RAMFX_DIAGNOSTICS
#if defined(RAMFX_SENSOR_LAB) && defined(RAMFX_ADC14_LAB)
#ifdef RAMFX_SENSOR_TRACE
    [LV_VERSION] = 6, [LV_SENSOR] = 6, [LV_TRACE] = 6,
#else
    [LV_VERSION] = 5, [LV_SENSOR] = 6,
#endif
#elif defined(RAMFX_ADC14_LAB)
    [LV_VERSION] = 4,
#else
    [LV_VERSION] = 3,
#endif
    [LV_DIAG] = 6, [LV_FAN] = 5, [LV_STILL_FAN] = 4,
#else
    [LV_VERSION] = 2, [LV_FAN] = 4,
#endif
    [LV_FAN_CONFIRM] = 2, [LV_ADC14] = 5, [LV_RESET] = 2,
    [LV_RAW] = 3, [LV_BURST] = 5,
#ifdef RAMFX_LOOK_SWAP
    [LV_LOOKS] = 5,
#else
    [LV_LOOKS] = 4,
#endif
    [LV_REC] = 6, [LV_HS200M] = 3
};

#endif


