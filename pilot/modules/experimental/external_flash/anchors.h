/* FX30 6.01 flash triage contract: observation and static firmware evidence only.
 * Copyright (C) 2026 Pilot contributors. GPL-3.0-only. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define FX30_FLASH_ID_LEN 64u
#define FX30_FLASH_KIND_LEN 24u
#define FX30_FLASH_REF_LEN 160u
#define FX30_FLASH_CHECK_LEN 12u

enum Fx30FlashKind {
    FX30_FLASH_KIND_UNKNOWN=0,
    FX30_FLASH_KIND_SYSFS,
    FX30_FLASH_KIND_KERNEL_MODULE,
    FX30_FLASH_KIND_GPIO_EVENT,
    FX30_FLASH_KIND_CP_COMMAND,
    FX30_FLASH_KIND_PDT,
    FX30_FLASH_KIND_MENU_TEXT
};
enum Fx30FlashEvidence {
    FX30_FLASH_ABSENT=0,
    FX30_FLASH_PRESENT=1,
    FX30_FLASH_MISMATCH=2,
    FX30_FLASH_CONTRADICTED=3
};

struct Fx30FlashAnchor {
    char id[FX30_FLASH_ID_LEN];
    enum Fx30FlashKind kind;
    char path[FX30_FLASH_REF_LEN];
    char check[FX30_FLASH_CHECK_LEN];
    size_t check_len;
    int family_or_family_encoded;
    int verified;
};

/* Metadata is not proof of a camera interface. These entries are the only
 * exact stock-byte anchors in this implementation. */
static const struct Fx30FlashAnchor fx30_flash_anchors[] = {
    {"flash.driver",FX30_FLASH_KIND_GPIO_EVENT,
     "/sys/devices/platform/soc:gpio_event/flash/driver",NULL,0,0,1},
    {"flash.ctl",FX30_FLASH_KIND_GPIO_EVENT,
     "/sys/devices/platform/soc:gpio_event/flash/ctl",NULL,0,0,1},
    {"flash.event",FX30_FLASH_KIND_GPIO_EVENT,
     "/sys/devices/platform/soc:gpio_event/flash/event",NULL,0,0,1},
    {"uboot.hdmi_flash",FX30_FLASH_KIND_KERNEL_MODULE,
     "/lib/modules/hdmi_flash.ko",NULL,0,0,1},
    {"soc.gpio_event_flash",FX30_FLASH_KIND_KERNEL_MODULE,
     "/lib/modules/gpio_event_flash.ko",NULL,0,0,1}
};

enum { FX30_FLASH_KIND_COUNT=(int)FX30_FLASH_KIND_MENU_TEXT+1,
       FX30_FLASH_INPUT_COUNT=(int)FX30_FLASH_KIND_MENU_TEXT+6 };
static const char fx30_flash_kind_names[FX30_FLASH_KIND_COUNT][16] = {
    "unknown","sysfs","kernel module","GPIO event","CP command","PDT","menu text"
};

static inline int fx30_flash_kind_valid(enum Fx30FlashKind kind)
{
    return (unsigned)kind<FX30_FLASH_KIND_COUNT;
}
