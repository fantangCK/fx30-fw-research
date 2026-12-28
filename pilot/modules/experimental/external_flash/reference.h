#ifndef FX30_EXTERNAL_FLASH_REFERENCE_H
#define FX30_EXTERNAL_FLASH_REFERENCE_H
/* Offline review of recorded observations only. Never infer exposure from a firing. */
typedef enum { FLASH_UNKNOWN, FLASH_NO, FLASH_YES } FlashObservation;
typedef struct {
    FlashObservation fired, full_frame_sync, ttl_metering, preflash;
    FlashObservation menu_stable, exif_reports_flash;
} FlashEvidence;
/* t2r05, doc 24: observations across sessions, not a supported camera mode. */
static inline FlashEvidence flash_reference_601(void) {
    return (FlashEvidence){.fired=FLASH_YES, .full_frame_sync=FLASH_UNKNOWN,
        .ttl_metering=FLASH_NO, .preflash=FLASH_NO,
        .menu_stable=FLASH_NO, .exif_reports_flash=FLASH_NO};
}
#endif
