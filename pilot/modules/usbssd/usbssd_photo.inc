/* No polling, card interception or writes from UI callbacks. g_busy serializes
 * the provider with slot commands. UI owns labels. */
static struct {
    int dir, failure;
    uint64_t generation;
    UsbSsdTarget target;
} photo = {.dir = -1};
static atomic_int photo_enabled;
static int photo_attached(void) { return photo.dir>=0; }

uint64_t pilot_usbssd_photo_attach_v1(int dirfd, const UsbSsdTarget *confirmed)
{
    if (dirfd < 0 || !confirmed || atomic_flag_test_and_set(&g_busy)) return 0;
    uint64_t id = 0;
    if (photo.dir < 0 && !usbssd_slot_reserved() && photo.generation != UINT64_MAX) {
        int dir = fcntl(dirfd, F_DUPFD_CLOEXEC, 3);
        if (dir >= 0 && same_target(dir, confirmed)) {
            photo.dir = dir;
            photo.target = *confirmed;
            photo.failure = 0;
            photo_enabled = 0;
            id = ++photo.generation;
        } else if (dir >= 0) close(dir);
    }
    atomic_flag_clear(&g_busy);
    return id;
}

int pilot_usbssd_photo_detach_v1(uint64_t session)
{
    if (atomic_flag_test_and_set(&g_busy)) return 0;
    int ok = photo.dir >= 0 && session == photo.generation;
    if (ok) {
        photo_enabled = 0;
        close(photo.dir);
        photo.dir = -1;
    }
    atomic_flag_clear(&g_busy);
    return ok;
}

static void photo_toggle(PilotUiOption *o, void *unused)
{
    (void)unused;
    static uint64_t presented;
    o->value = 0;
    /* Switching off stops subsequent files; let an in-flight file finish. */
    if (atomic_exchange(&photo_enabled, 0)) { o->action_text = "Photo copy off"; return; }
    if (atomic_flag_test_and_set(&g_busy)) { o->action_text = "Busy"; return; }
#if PILOT_USBSSD_LAN_RO
    atomic_flag_clear(&g_busy);
    o->action_text="RO test only";
    return;
#endif
    if (photo.dir < 0) o->action_text = "No photo source";
    else if (photo.failure && photo.failure != USBSSD_TARGET) o->action_text = "Check SSD files";
    else {
        UsbSsdStatus s;
        usbssd_sample(&s);
        if (photo.failure || usbssd_slot_reserved() || !snapshot_matches(&s,&photo.target) || usbssd_raw_node(s.disk_name)) {
            photo.failure = USBSSD_TARGET;
            o->action_text = "Reconnect SSD";
        } else if (presented != photo.generation) {
            presented = photo.generation;
            o->action_text = "Press to enable";
        } else {
            photo_enabled = 1;
            o->action_text = "Photo copy on";
        }
    }
    atomic_flag_clear(&g_busy);
}

/* Extension/signature sanity only. The provider, not magic bytes, guarantees
 * that these are complete originals rather than thumbnails or preview buffers. */
static int photo_valid(const char *name, const unsigned char *p, size_t n)
{
    if (!name || !p || n < 8 || n > 256u * 1024 * 1024) return 0;
    size_t len = strnlen(name, 65);
    if (len < 5 || len > 64 || strspn(name, allowed_stem) != len - 4) return 0;
    const char *ext = name + len - 4;
    if (!strcmp(ext, ".JPG")) return p[0]==255 && p[1]==216 && p[2]==255 && p[n-2]==255 && p[n-1]==217;
    if (!strcmp(ext, ".ARW")) return !memcmp(p, "II\x2a\0", 4);
    return !strcmp(ext, ".HIF") && n >= 16 && !memcmp(p+4, "ftyp", 4) &&
           (!memcmp(p+8, "heic", 4) || !memcmp(p+8, "mif1", 4) || !memcmp(p+8, "heix", 4));
}

int pilot_usbssd_photo_save_v1(uint64_t session, const char *filename,
                               const void *data, size_t bytes)
{
    if (atomic_flag_test_and_set(&g_busy)) return USBSSD_BUSY;
    int rc = USBSSD_DISABLED;
    if (photo.dir >= 0 && session == photo.generation && photo_enabled) {
        rc = USBSSD_INVALID;
        if (photo_valid(filename, data, bytes)) {
            rc = usbssd_slot_reserved() ? USBSSD_TARGET :
                 save_photo_locked(photo.dir,&photo.target,filename,data,bytes);
            if (rc != USBSSD_WRITTEN) {
                photo.failure = rc;
                photo_enabled = 0;
            }
        }
    }
    atomic_flag_clear(&g_busy);
    return rc;
}
