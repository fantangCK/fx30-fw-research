/* FX30 6.01. Independent Pilot frontend to the still settings in appFw.
 * Loading this module does not modify any settings or product tables. */
#define _GNU_SOURCE
#include <link.h>
#include <string.h>
#include "pilot_ui.h"
#include "../fx30_abi.h"
#if defined(__aarch64__) && defined(__GLIBC__)
__asm__(".symver dlsym,dlsym@GLIBC_2.17");
#endif
PILOT_DECLARE_MODULE_MODEL();
#define COUNT(a) (sizeof(a)/sizeof((a)[0]))
typedef uint32_t (*Getter)(void);
typedef void (*Setter)(uint32_t);
typedef const volatile uint32_t *(*Cell)(void);
static struct {
    Cell mode;
    Getter primary, raw, drive, speed;
    Setter set_raw, set_drive, set_speed;
} camera;

#include "../app_base.h"

static int bind_camera(const PilotApi *api)
{
    static const struct fx_anchor anchors[] = {
        {0x293c9e4,0xd3084db6}, {0x1de42d0,0x4e7c6259},
        {0x1e312a0,0x7fb1b2f4}, {0x1e48e90,0x361c374b},
        {0x1e231fc,0x87027efd}, {0x1e36a9c,0x6d89fbde},
        {0x1e25684,0xd87ed9da}, {0x1e36b28,0x2a86e647},
    };
    uintptr_t base = 0;
    dl_iterate_phdr(find_app, &base);
    if (!fx_check_anchors(api, base, anchors, COUNT(anchors))) return 0;
    camera.mode = (Cell)(base + anchors[0].off);
    camera.primary = (Getter)(base + anchors[1].off);
    camera.raw = (Getter)(base + anchors[2].off);
    camera.set_raw = (Setter)(base + anchors[3].off);
    camera.drive = (Getter)(base + anchors[4].off);
    camera.set_drive = (Setter)(base + anchors[5].off);
    camera.speed = (Getter)(base + anchors[6].off);
    camera.set_speed = (Setter)(base + anchors[7].off);
    return 1;
}

static const char *const raw_labels[] = {"Read current", "Lossless", "Compressed", "Uncompressed"};
static const uint32_t raw_values[] = {UINT32_MAX, 1, 5, 0};
static const char *const drive_labels[] = {"Read current", "Single", "Hi+", "Hi", "Mid", "Lo"};
static int still(void)
{
    const volatile uint32_t *mode = camera.mode();
    return mode && *mode == 0;
}
static int raw_index(void)
{
    if (still() && camera.primary() == 1) {
        uint32_t v = camera.raw();
        for (size_t i = 1; i < COUNT(raw_values); ++i)
            if (raw_values[i] == v) return (int)i;
    }
    return 0;
}
struct drive { uint32_t mode, speed; };
static int read_drive(struct drive *d)
{
    if (!still()) return 0;
    d->mode = camera.drive();
    d->speed = camera.speed();
    return d->mode <= 1 && d->speed <= 3;
}
static int drive_index(void)
{
    struct drive d;
    if (!read_drive(&d)) return 0;
    return d.mode ? (int)d.speed + 2 : 1;
}
static int drive_matches(struct drive target)
{
    struct drive d;
    return read_drive(&d) && d.mode == target.mode && d.speed == target.speed;
}
static int write_drive(struct drive target, int restore)
{
    struct drive d;
    if (!read_drive(&d)) return 0;
    if (restore && d.speed != target.speed) camera.set_speed(target.speed);
    if (!read_drive(&d)) return 0;
    if (d.mode != target.mode) camera.set_drive(target.mode);
    if (!read_drive(&d) || d.mode != target.mode) return 0;
    if (!restore && target.mode && d.speed != target.speed) camera.set_speed(target.speed);
    return drive_matches(target);
}

/* Save each baseline separately on first change. Restore only while the state
 * still matches our last successful write, to preserve external edits. */
static int first_raw, last_raw, drive_saved;
static struct drive first_drive, last_drive;
static const char *change_raw(int idx)
{
    int before = raw_index();
    if (!before || idx < 1 || (size_t)idx >= COUNT(raw_values)) return "Check still / RAW slot";
    if (before == idx) return "Unchanged";
    struct drive d;
    if (!raw_values[idx] && (!read_drive(&d) || d.mode)) return "Select Single first";
    camera.set_raw(raw_values[idx]);
    int actual = raw_index();
    if (actual != idx) {
        if (actual && actual != before) camera.set_raw(raw_values[before]);
        return raw_index() == before ? "Failed, restored" : "Check RAW manually";
    }
    if (!first_raw || before != last_raw) first_raw = before;
    last_raw = idx;
    return "RAW applied";
}
static const char *change_drive(int idx)
{
    struct drive before;
    if (!read_drive(&before) || idx < 1 || (size_t)idx >= COUNT(drive_labels))
        return "Check still / drive";
    struct drive target = {idx > 1, idx > 1 ? (uint32_t)idx - 2 : before.speed};
    if (target.mode && camera.raw() == 0) return "Change RAW first";
    if (drive_matches(target)) return "Unchanged";
    if (!write_drive(target, 0))
        return write_drive(before, 1) ? "Failed, restored" : "Check drive manually";
    if (!drive_saved || before.mode != last_drive.mode || before.speed != last_drive.speed)
        first_drive = before;
    last_drive = target;
    drive_saved = 1;
    return "Drive applied";
}
static const char *restore(void)
{
    if (!drive_saved && !first_raw) return "No saved changes";
    if ((drive_saved && !drive_matches(last_drive)) || (first_raw && raw_index() != last_raw))
        return "State changed, refused";
    if (drive_saved && first_drive.mode) {
        if (first_raw == 3) return "Conflicting baseline";
        if (camera.raw() == 0) {
            if (!first_raw) return "Change RAW first";
            camera.set_raw(raw_values[first_raw]);
            if (raw_index() != first_raw) return "Check RAW manually";
            first_raw = 0;
            if (!drive_matches(last_drive)) return "Check drive manually";
        }
    }
    if (first_raw == 3 && !drive_saved && drive_index() != 1) return "Select Single first";
    if (drive_saved) {
        if (!write_drive(first_drive, 1)) return "Check drive manually";
        drive_saved = 0;
    }
    if (first_raw) {
        if (first_raw == 3 && drive_index() != 1) return "Select Single first";
        if (raw_index() != last_raw) return "Check RAW manually";
        camera.set_raw(raw_values[first_raw]);
        if (raw_index() != first_raw) return "Check RAW manually";
        first_raw = 0;
    }
    return "Restored";
}
static void selected(PilotUiOption *opt, void *user);
static PilotUiOption options[] = {
    {.label="RAW File Type", .kind=PILOT_UI_OPT_ENUM, .choices=raw_labels,
     .choice_count=COUNT(raw_labels), .on_change=selected},
    {.label="Drive / Burst", .kind=PILOT_UI_OPT_ENUM, .choices=drive_labels,
     .choice_count=COUNT(drive_labels), .on_change=selected},
    {.label="Restore Still Settings", .kind=PILOT_UI_OPT_ACTION, .action_text="Restore", .on_change=selected},
};
static void selected(PilotUiOption *opt, void *user)
{
    (void)user;
    const char *msg = "Read current";
    if (opt == options + 2) opt->action_text = msg = restore();
    else if (opt->value) msg = opt == options ? change_raw(opt->value) : change_drive(opt->value);
    options[0].value = raw_index();
    options[1].value = drive_index();
    if (opt->kind == PILOT_UI_OPT_ENUM && !opt->value) msg = "Unavailable in this mode";
    (void)pilot_ui_show_text(msg, 2500);
}
__attribute__((visibility("default")))
PilotStatus pilot_module_init(const PilotApi *api)
{
    if (!api || api->abi_version < PILOT_ABI_VERSION || api->struct_size < sizeof(*api))
        return PILOT_STATUS_INVALID_ARGUMENT;
    if (!bind_camera(api)) return PILOT_STATUS_UNSUPPORTED;
#ifdef PILOT_STILLS_QEMU
    const char *name = "stills.so";
#else
    const char *name = "pilot_stills.so";
#endif
    return pilot_ui_register_options(name, options, COUNT(options));
}
