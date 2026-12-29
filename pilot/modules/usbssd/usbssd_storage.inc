/* sysfs and mountinfo only. Never open the mount point or a block node. */
static int decimal(const char *p, uint64_t *out)
{
    uint64_t n = 0;
    if (!*p) return 0;
    for (; *p; ++p) {
        unsigned d = *p - '0';
        if (d > 9 || n > (UINT64_MAX - d) / 10) return 0;
        n = n * 10 + d;
    }
    *out = n;
    return 1;
}

static int usb_path(const char *target)
{
    for (const char *p = target; (p = strstr(p, "/usb")); ++p) {
        size_t n = strspn(p + 4, "0123456789");
        if (n && p[4+n] == '/' && !strncmp(p+4, p+5+n, n) && p[5+2*n] == '-')
            return 1;
    }
    return 0;
}

/* The SCSI device driver is usually sd. Look at the nearest USB interface,
 * then its parent device, not the hub or the controller's advertised speed. */
static void transport(char *path, UsbSsdStatus *s)
{
    char *slash;
    while ((slash = strrchr(path, '/'))) {
        *slash = 0;
        char *part = strrchr(path, '/');
        if (!part || !strncmp(part, "/usb", 4)) break;
        if (!strchr(part, '-') || !strchr(part, ':')) continue;
        if (strlen(part+1) < sizeof s->interface) {
            strcpy(s->interface, part+1);
            s->interface_ino = sysfs_inode(path);
        }
        char driver[1536], link[512];
        snprintf(driver, sizeof driver, "%s/driver", path);
        ssize_t len = readlink(driver, link, sizeof link);
        if (len > 0 && (size_t)len < sizeof link) {
            link[len] = 0;
            const char *name = strrchr(link, '/');
            if (name && (!strcmp(name, "/uas") || !strcmp(name, "/usb-storage")))
                strcpy(s->disk_trans, name + 1);
        }
        *part = 0;
        s->device_ino = sysfs_inode(path);
        uint64_t speed;
        if (!attribute(path, "speed", s->disk_speed, sizeof s->disk_speed) ||
            !decimal(s->disk_speed, &speed) || !speed) s->disk_speed[0] = 0;
        break;
    }
}

/* Do not choose the first of multiple USB disks. */
static int find_disk(UsbSsdStatus *s, char *disk, size_t cap)
{
    char base[448], target[1024], path[1500];
    snprintf(base, sizeof base, "%s/sys/class/block", g_usbssd_root);
    DIR *dir = opendir(base);
    if (!dir) return USBSSD_DISK_PROBE_FAIL;
    int state = USBSSD_DISK_NONE;
    struct dirent *e;
    while (errno = 0, (e = readdir(dir))) {
        const char *name = e->d_name;
        if (strncmp(name, "sd", 2) || !name[2] || name[2+strspn(name+2, "abcdefghijklmnopqrstuvwxyz")])
            continue;
        if (strlen(name) >= sizeof s->disk_name) goto fail;
        if ((size_t)snprintf(disk, cap, "%s/%s", base, name) >= cap) goto fail;
        ssize_t n = readlink(disk, target, sizeof target);
        if (n <= 0 || (size_t)n >= sizeof target) goto fail;
        target[n] = 0;
        if (!usb_path(target)) continue;
        if (state == USBSSD_DISK_PRESENT) {
            closedir(dir);
            return USBSSD_DISK_AMBIGUOUS;
        }
        strcpy(s->disk_name, name);
        snprintf(path, sizeof path, "%s/%s", base, target);
        transport(path, s);
        state = USBSSD_DISK_PRESENT;
    }
    if (errno) goto fail;
    closedir(dir);
    snprintf(disk, cap, "%s/%s", base, s->disk_name);
    return state;
fail:
    closedir(dir);
    return USBSSD_DISK_PROBE_FAIL;
}

typedef struct { char id[32]; int ro; } BlockId;
static int block_id(const char *path, BlockId *b)
{
    char ro[8];
    if (!attribute(path, "dev", b->id, sizeof b->id) || !attribute(path, "ro", ro, sizeof ro) ||
        (strcmp(ro, "0") && strcmp(ro, "1"))) return 0;
    b->ro = ro[0] == '1';
    size_t n = strspn(b->id, "0123456789");
    const char *p = b->id + n;
    return n && *p == ':' && p[1] && !p[1+strspn(p+1, "0123456789")];
}

static int mode_ro(char *opts)
{
    int mode = -1;
    char *token;
    while ((token = strsep(&opts, ","))) {
        if (strcmp(token, "ro") && strcmp(token, "rw")) continue;
        if (mode != -1) return -1;
        mode = !strcmp(token, "ro");
    }
    return mode;
}

static int mounts(const char *disk, UsbSsdStatus *s)
{
    BlockId ids[33]; /* whole disk + bounded partition list */
    size_t count = 1, prefix = strlen(s->disk_name);
    if (!block_id(disk, ids)) return USBSSD_DISK_PROBE_FAIL;
    s->read_only = ids[0].ro;
    DIR *dir = opendir(disk);
    if (!dir) return USBSSD_DISK_PROBE_FAIL;
    struct dirent *e;
    char path[800];
    while (errno = 0, (e = readdir(dir))) {
        const char *name = e->d_name;
        if (strncmp(name, s->disk_name, prefix) || !name[prefix] ||
            name[prefix + strspn(name+prefix, "0123456789")]) continue;
        snprintf(path, sizeof path, "%s/%s", disk, name);
        char part[32];
        if (count >= sizeof ids / sizeof ids[0] || !attribute(path, "partition", part, sizeof part) ||
            strcmp(part, name+prefix) || !block_id(path, &ids[count])) {
            closedir(dir);
            return USBSSD_DISK_PROBE_FAIL;
        }
        ++count;
    }
    int err = errno;
    closedir(dir);
    if (err) return USBSSD_DISK_PROBE_FAIL;

    snprintf(path, sizeof path, "%s/proc/self/mountinfo", g_usbssd_root);
    FILE *f = fopen(path, "re");
    if (!f) return USBSSD_DISK_PROBE_FAIL;
    char line[4096];
    int state = USBSSD_DISK_PRESENT, seen = 0;
    while (fgets(line, sizeof line, f)) {
        char *nl = strchr(line, '\n');
        if (!nl) goto fail;
        *nl = 0;
        char *sep = strstr(line, " - ");
        if (!sep) goto fail;
        *sep = 0;
        char *left = line, *right = sep + 3, *field[6];
        for (int i = 0; i < 6; ++i)
            if (!(field[i] = strsep(&left, " ")) || !*field[i]) goto fail;
        char *fs = strsep(&right, " "), *source = strsep(&right, " ");
        if (!fs || !*fs || !source || !*source || !right || !*right) goto fail;
        seen = 1;
        for (size_t i = 0; i < count; ++i) {
            if (strcmp(field[2], ids[i].id)) continue;
            if (state == USBSSD_DISK_MOUNTED) {
                fclose(f);
                return USBSSD_DISK_AMBIGUOUS;
            }
            int mount_ro = mode_ro(field[5]), super_ro = mode_ro(right);
            if (mount_ro < 0 || super_ro < 0 || field[4][0] != '/' ||
                strlen(field[4]) >= sizeof s->disk_mount) goto fail;
            s->read_only |= ids[i].ro || mount_ro || super_ro;
            if (strlen(fs) >= sizeof s->fs || field[3][0] != '/') goto fail;
            s->subtree = strcmp(field[3], "/") != 0;
            strcpy(s->fs, fs);
            strcpy(s->mount_dev, ids[i].id);
            strcpy(s->disk_mount, field[4]);
            state = USBSSD_DISK_MOUNTED;
        }
    }
    if (!seen || ferror(f)) goto fail;
    fclose(f);
    return state;
fail:
    fclose(f);
    return USBSSD_DISK_PROBE_FAIL;
}

static int usbssd_probe_disk(UsbSsdStatus *s)
{
    memset(s, 0, sizeof *s);
    char disk[512], size[32];
    int state = find_disk(s, disk, sizeof disk);
    if (state == USBSSD_DISK_PRESENT) {
        attribute(disk, "device/model", s->disk_model, sizeof s->disk_model);
        attribute(disk, "device/vendor", s->disk_vendor, sizeof s->disk_vendor);
        if (!attribute(disk, "size", size, sizeof size) ||
            !decimal(size, &s->disk_sectors) || !s->disk_sectors)
            state = USBSSD_DISK_PROBE_FAIL;
        else {
            uint64_t kb, nr;
            if (attribute(disk, "queue/max_sectors_kb", size, sizeof size) &&
                decimal(size, &kb) && kb && kb <= UINT32_MAX &&
                attribute(disk, "queue/nr_requests", size, sizeof size) &&
                decimal(size, &nr) && nr && nr <= UINT32_MAX) {
                s->queue_kb = (unsigned)kb;
                s->requests = (unsigned)nr;
            }
            state = mounts(disk, s);
        }
    }
    if (state == USBSSD_DISK_PROBE_FAIL || state == USBSSD_DISK_AMBIGUOUS)
        memset(s, 0, sizeof *s);
    return s->disk_state = state;
}
