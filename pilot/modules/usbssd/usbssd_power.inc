/* Shared FX30 telemetry. No device control or storage operations. */
#ifndef USBSSD_POWER_INC
#define USBSSD_POWER_INC
#include "usbssd.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

#ifdef USBSSD_FIXTURE
static char g_usbssd_root[384];
#else
#define g_usbssd_root ""
#endif

/* Single-line sysfs attributes: never accept a partial read as a value. */
static int attribute(const char *base, const char *leaf, char *out, size_t cap)
{
    char path[1536];
    out[0] = 0;
    if ((size_t)snprintf(path, sizeof path, "%s/%s", base, leaf) >= sizeof path)
        return 0;
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    int ok = fgets(out, cap, f) && strchr(out, '\n') && fgetc(f) == EOF && !ferror(f);
    fclose(f);
    if (!ok) out[0] = 0;
    out[strcspn(out, "\n")] = 0;
    return ok;
}

/* Only the verified FX30 extcon provider. No controller calls or role writes. */
/* Raw provider result only. Never expose BOTH as a usable role. */
#define USBSSD_EXTCON_BOTH (-1)
static int usbctl_extcon_state(char *detail, size_t cap)
{
    char base[448], path[480], line[96];
    snprintf(base, sizeof base, "%s/sys/class/extcon/extcon0", g_usbssd_root);
    const char *error = "extcon name unreadable";
    if (!attribute(base, "name", line, sizeof line)) goto fail;
    error = "Unexpected provider";
    if (strcmp(line, "soc:fusb_otg")) goto fail;
    snprintf(path, sizeof path, "%s/state", base);
    FILE *f = fopen(path, "re");
    error = "extcon state unreadable";
    if (!f) goto fail;
    int host = -1, dev = -1, bad = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strchr(line, '\n')) { bad = 1; break; }
        int *slot;
        if (!strncmp(line, "USB_HOST=", 9)) slot = &host;
        else if (!strncmp(line, "USB=", 4)) slot = &dev;
        else continue;
        const char *v = strchr(line, '=') + 1;
        if (*slot != -1 || (strcmp(v, "0\n") && strcmp(v, "1\n"))) { bad = 1; break; }
        *slot = *v - '0';
    }
    int io_error = ferror(f);
    fclose(f);
    if (io_error) goto fail;
    error = "Invalid extcon state";
    if (bad || host < 0 || dev < 0) goto fail;
    if (detail && cap) detail[0] = 0;
    if (host && dev) return USBSSD_EXTCON_BOTH;
    return host ? USBSSD_HOST_ON : dev ? USBSSD_HOST_GADGET : USBSSD_HOST_OFF;
fail:
    if (detail && cap) snprintf(detail, cap, "%s", error);
    return USBSSD_HOST_PROBE_FAIL;
}

/* A gadget can be configured even when extcon says OFF. Only the known
 * DWC3 state is accepted. An absent gadget is normal after a host switch,
 * but cannot prove an idle port before requesting a switch. */
static enum usbssd_udc_state usbssd_udc(void)
{
    char path[448], line[64];
    snprintf(path, sizeof path, "%s/sys/class/udc/f10c0000.usb", g_usbssd_root);
    DIR *dir = opendir(path);
    if (!dir) return errno == ENOENT ? UDC_MISSING : UDC_UNKNOWN;
    closedir(dir);
    if (!attribute(path, "state", line, sizeof line)) return UDC_UNKNOWN;
    if (!strcmp(line, "not attached")) return UDC_IDLE;
    if (!strcmp(line, "configured")) return UDC_CONFIGURED;
    if (!strcmp(line, "suspended")) return UDC_SUSPENDED;
    if (!strcmp(line, "attached") || !strcmp(line, "powered") || !strcmp(line, "default") ||
        !strcmp(line, "addressed") || !strcmp(line, "reconnecting") || !strcmp(line, "unauthenticated"))
        return UDC_ATTACHED;
    return UDC_UNKNOWN;
}

/* Runtime PM is a controller observation, not a cable or power-role sensor.
 * Do not write power/control or wake a sleeping bus for a menu refresh. */
static enum usbssd_pm_state usbssd_pm(const char *suffix, enum usbssd_control *control)
{
    char path[512], value[32];
    snprintf(path, sizeof path, "%s/sys/devices/platform/soc/f1080000.usbs%s/power",
             g_usbssd_root, suffix);
    *control = USB_CTRL_UNKNOWN;
    if (attribute(path, "control", value, sizeof value)) {
        if (!strcmp(value, "auto")) *control = USB_CTRL_AUTO;
        if (!strcmp(value, "on")) *control = USB_CTRL_ON;
    }
    if (!attribute(path, "runtime_status", value, sizeof value)) return USB_PM_UNKNOWN;
    if (!strcmp(value, "active")) return USB_PM_ACTIVE;
    if (!strcmp(value, "suspended")) return USB_PM_SUSPENDED;
    return USB_PM_UNKNOWN;
}

/* PORT1 is a controller readout, not a measurement of power direction/current. */
static int usbssd_vbus(int *dual_drd)
{
    int drd = -1;
    if (dual_drd) *dual_drd = 0;
    static const char key[] = "vbus[USB_OTG_VBUS_PORT1]";
    char path[448], line[512];
    snprintf(path, sizeof path, "%s/proc/udm/fusb", g_usbssd_root);
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    int value = -1, lines = 0, latch = -1;
    enum { PLAIN, LATCHED, READOUT } section = PLAIN;
    while (fgets(line, sizeof line, f)) {
        if (++lines > 128 || !strchr(line, '\n')) goto fail;
        char *p = line + strspn(line, " \t");
        /* FX30 6.01 reports PORT1 twice. Never treat a cached latch as a
         * live readout, or accept a signal transition as a stable reading. */
        if (!strcmp(p, "internal latch:\n")) {
            if (section != PLAIN || value != -1) goto fail;
            section = LATCHED;
            continue;
        }
        if (!strcmp(p, "readouts:\n")) {
            if (section == READOUT || (section == LATCHED ? value < 0 : value >= 0)) goto fail;
            latch = value;
            value = -1;
            section = READOUT;
            continue;
        }
        if (!strncmp(p, "extcon drd", 10)) {
            if (drd != -1 || section != READOUT || value < 0) drd = 0;
            else drd = !strcmp(p, "extcon drd=1(host=1)\n");
            continue;
        }
        if (strncmp(p, key, sizeof key - 1)) continue;
        p += sizeof key - 1;
        p += strspn(p, " \t");
        if (value != -1 || *p++ != '=') goto fail;
        p += strspn(p, " \t");
        if (*p != '0' && *p != '1') goto fail;
        value = *p++ - '0';
        if (strcmp(p + strspn(p, " \t"), "\n")) goto fail;
    }
    if (ferror(f) || section == LATCHED || (latch >= 0 && latch != value)) goto fail;
    fclose(f);
    if (dual_drd) *dual_drd = drd == 1 && latch == 1 && value == 1;
    return value;
fail:
    fclose(f);
    return -1;
}

static void usbssd_power_finish(UsbSsdStatus *s, int before)
{
    int dual_drd;
    s->vbus = usbssd_vbus(&dual_drd);
    s->udc = usbssd_udc();
    s->parent_pm = usbssd_pm("", &s->parent_control);
    s->controller_pm = usbssd_pm("/f10c0000.usb", &s->controller_control);
    s->host_state = usbctl_extcon_state(s->host_error, sizeof s->host_error);
    s->changed = before != s->host_state;
    /* FX30 6.01 kept USB=1 throughout a verified stock Host window. Do
     * not guess from that pair alone, nor let it enable the photo path. */
    if (s->host_state == USBSSD_EXTCON_BOTH) {
        if (!s->changed && dual_drd && s->udc == UDC_MISSING && s->bus_ok == 1 && s->roots > 0 &&
            s->parent_pm == USB_PM_ACTIVE && s->controller_pm == USB_PM_ACTIVE &&
            s->parent_control == USB_CTRL_AUTO && s->controller_control == USB_CTRL_ON) {
            s->host_state = USBSSD_HOST_OBSERVED;
        } else {
            s->host_state = USBSSD_HOST_PROBE_FAIL;
            strcpy(s->host_error, "Conflicting roles");
        }
    }
}

static void usbssd_reconcile(const UsbSsdStatus *first, UsbSsdStatus *s)
{
    if (s->changed || memcmp(first, s, sizeof *s)) {
        memset(s, 0, sizeof *s);
        s->changed = 1;
        s->vbus = -1;
        s->host_state = USBSSD_HOST_PROBE_FAIL;
        s->disk_state = USBSSD_DISK_PROBE_FAIL;
        strcpy(s->host_error, "Changed; rescan");
    }
}

static char usbssd_pm_letter(enum usbssd_pm_state pm)
{
    return pm == USB_PM_ACTIVE ? 'A' : pm == USB_PM_SUSPENDED ? 'S' : '?';
}

/* Diagnostic only. Even an active pair and PORT1 low cannot authorize a role change. */
static inline const char *usbssd_power_blocker(const UsbSsdStatus *s)
{
    if (s->changed) return "Changed; rescan";
    if (s->host_state == USBSSD_HOST_OBSERVED) return "Host in use";
    if (s->host_state == USBSSD_HOST_ON) return "Host already on";
    if (s->host_state != USBSSD_HOST_GADGET && s->host_state != USBSSD_HOST_OFF)
        return "Role unknown";
    if (s->udc != UDC_IDLE) return "UDC not idle";
    if (s->vbus != 0) return s->vbus == 1 ? "PORT1 high" : "PORT1 unknown";
    if (!s->parent_control || !s->controller_control || !s->parent_pm || !s->controller_pm)
        return "PM unknown";
    if (s->parent_pm != s->controller_pm) return "PM mixed";
    return s->parent_pm == USB_PM_ACTIVE ? "No host role" : "PM asleep";
}
#endif
