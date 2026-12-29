static int usbssd_host_udc_ok(enum usbssd_udc_state u)
{
    return u == UDC_MISSING || u == UDC_IDLE;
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
