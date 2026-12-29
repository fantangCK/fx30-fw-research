/* Only the verified FX30 extcon provider. No controller calls or role writes. */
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
    error = "Conflicting roles";
    if (host && dev) goto fail;
    if (detail && cap) detail[0] = 0;
    return host ? USBSSD_HOST_ON : dev ? USBSSD_HOST_GADGET : USBSSD_HOST_OFF;
fail:
    if (detail && cap) snprintf(detail, cap, "%s", error);
    return USBSSD_HOST_PROBE_FAIL;
}

/* PORT1 is a controller readout, not a measurement of power direction/current. */
static int usbssd_vbus(void)
{
    static const char key[] = "vbus[USB_OTG_VBUS_PORT1]";
    char path[448], line[512];
    snprintf(path, sizeof path, "%s/proc/udm/fusb", g_usbssd_root);
    FILE *f = fopen(path, "re");
    if (!f) return -1;
    int value = -1, lines = 0;
    while (fgets(line, sizeof line, f)) {
        if (++lines > 128 || !strchr(line, '\n')) goto fail;
        char *p = line + strspn(line, " \t");
        if (strncmp(p, key, sizeof key - 1)) continue;
        p += sizeof key - 1;
        p += strspn(p, " \t");
        if (value != -1 || *p++ != '=') goto fail;
        p += strspn(p, " \t");
        if (*p != '0' && *p != '1') goto fail;
        value = *p++ - '0';
        if (strcmp(p + strspn(p, " \t"), "\n")) goto fail;
    }
    if (ferror(f)) goto fail;
    fclose(f);
    return value;
fail:
    fclose(f);
    return -1;
}

static int usb_number(const char **p)
{
    size_t n = strspn(*p, "0123456789");
    *p += n;
    return n > 0 && n <= 3;
}

/* Both views are on sysfs. Read the directory's own inode without linking
 * the newer glibc stat wrapper. No dot entry means no identity evidence. */
static uint64_t sysfs_inode(const char *path)
{
    DIR *dir = opendir(path);
    if (!dir) return 0;
    struct dirent *entry;
    uint64_t ino = 0;
    while ((entry = readdir(dir))) {
        if (!strcmp(entry->d_name, ".")) { ino = entry->d_ino; break; }
    }
    closedir(dir);
    return ino;
}

/* Only count device entries once, not their configuration interfaces.
 * Join the block ancestry to the bus view by sysfs inode, not by speed/name. */
static int usbssd_bus(UsbSsdStatus *s)
{
    char base[448], path[720], cls[8];
    snprintf(base, sizeof base, "%s/sys/bus/usb/devices", g_usbssd_root);
    DIR *dir = opendir(base);
    if (!dir) return 0;
    struct dirent *e;
    int entries = 0;
    while (errno = 0, (e = readdir(dir))) {
        const char *name = e->d_name, *p = name;
        if (!strcmp(p, ".") || !strcmp(p, "..")) continue;
        if (++entries > 512) goto fail;
        snprintf(path, sizeof path, "%s/%s", base, name);
        uint64_t ino = sysfs_inode(path);
        if (!ino) goto fail;
        if (!strncmp(p, "usb", 3)) {
            p += 3;
            if (*p == '0' || !usb_number(&p) || *p) goto fail;
            ++s->roots;
            continue;
        }
        if (*p == '0' || !usb_number(&p) || *p++ != '-') goto fail;
        int bus = (int)(p - name - 1);
        snprintf(path, sizeof path, "%s/usb%.*s", base, bus, name);
        if (!sysfs_inode(path)) goto fail;
        if (!strcmp(p, "0:1.0")) continue;
        if (*p == '0' || !usb_number(&p)) goto fail;
        while (*p == '.') {
            ++p;
            if (*p == '0' || !usb_number(&p)) goto fail;
        }
        if (!*p) { ++s->devices; continue; }
        int parent = (int)(p - name);
        if (*p++ != ':' || !usb_number(&p) || *p++ != '.' || !usb_number(&p) || *p) goto fail;
        snprintf(path, sizeof path, "%s/%s", base, name);
        if (!attribute(path, "bInterfaceClass", cls, sizeof cls) || strlen(cls) != 2 ||
            strspn(cls, "0123456789abcdefABCDEF") != 2) goto fail;
        int storage = !strcmp(cls, "08");
        s->storage_if += storage;
        int match = storage && !strcmp(name, s->interface) && ino == s->interface_ino;
        snprintf(path, sizeof path, "%s/%.*s", base, parent, name);
        uint64_t parent_ino = sysfs_inode(path);
        if (!parent_ino) goto fail;
        if (match && parent_ino == s->device_ino) s->path_ok = 1;
    }
    int ok = !errno;
    closedir(dir);
    return ok;
fail:
    closedir(dir);
    return 0;
}
