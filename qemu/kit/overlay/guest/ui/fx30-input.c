/* FX30 appFw/libObj input bridge; static evidence and integration: docs/analysis/input-port-audit.md.
 * Link into a preload library before libObj is loaded. After navigation registration,
 * one AP-process worker reads /tmp/fx30-key.request and calls the original App callback.
 * The callback enqueues the event; this bridge reads no appFw address or screen state.
 */
#define _GNU_SOURCE
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* New host headers redirect strtoul to C23; the guest exports the original ABI. */
extern unsigned long input_strtoul(const char *, char **, int) __asm__("strtoul");
static int input_stat(int fd, struct stat *info) {
#ifdef __aarch64__
    extern int __fxstat(int, int, struct stat *);
    _Static_assert(sizeof(struct stat) == 128 && offsetof(struct stat, st_mode) == 16 &&
        offsetof(struct stat, st_size) == 48, "FX30 glibc stat ABI");
    return __fxstat(0, fd, info);
#else
    return fstat(fd, info);
#endif
}

struct fx30_infra_event {
    uint32_t code;
    int16_t touch_x, touch_y;
    int32_t status, previous_status;
    uint32_t ex_info, repeat, from_type;
    uint8_t inhibit, padding[3];
};
struct fx30_key_list { uint32_t key, event, condition; };
typedef void (*input_callback)(int, struct fx30_infra_event *);
typedef int (*set_callback_fn)(void *, int *, input_callback);
typedef int (*set_key_list_fn)(void *, int, struct fx30_key_list *, int);
typedef int (*remove_callback_fn)(void *, int);
_Static_assert(sizeof(struct fx30_infra_event) == 32, "FX30 event ABI");
_Static_assert(offsetof(struct fx30_infra_event, status) == 8, "FX30 status ABI");
_Static_assert(offsetof(struct fx30_infra_event, repeat) == 20, "FX30 repeat ABI");
_Static_assert(offsetof(struct fx30_infra_event, from_type) == 24, "FX30 origin ABI");
_Static_assert(offsetof(struct fx30_infra_event, inhibit) == 28, "FX30 inhibit ABI");
_Static_assert(sizeof(struct fx30_key_list) == 12, "FX30 key list ABI");

static const uint32_t nav_keys[] = { 0x1ab, 0x1ac, 0x3, 0x30, 0x15, 0x1af };
#define NAV_MASK ((1u << (sizeof nav_keys / sizeof nav_keys[0])) - 1u)
struct registration { void *object; input_callback callback; int id, navigation; };
/* shortcut: retain at most 16 App registrations; report overflow before raising this bound. */
static struct registration registrations[16];
static pthread_mutex_t registration_lock = PTHREAD_MUTEX_INITIALIZER;
static set_callback_fn real_set_callback;
static set_key_list_fn real_set_key_list;
static remove_callback_fn real_remove_callback;
static pthread_once_t worker_once = PTHREAD_ONCE_INIT;
static void start_live_worker(void);

#ifndef FX30_INPUT_SELFTEST
static pthread_once_t resolve_once = PTHREAD_ONCE_INIT;
static void resolve_symbols(void) {
    /* App dependencies may be RTLD_LOCAL; an explicit handle also avoids dlsym interposition loops. */
    void *object = dlopen("libObj.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!object) return;
    real_set_callback = (set_callback_fn)dlsym(object,
        "_ZN10InfraInput11SetCallbackEPiPFviP16_InfraInputEventE");
    real_set_key_list = (set_key_list_fn)dlsym(object,
        "_ZN10InfraInput15SetEventKeyListEiP18_InfraInputKeyListi");
    real_remove_callback = (remove_callback_fn)dlsym(object,
        "_ZN10InfraInput10RmCallbackEi");
    dlclose(object);
}
static void resolve(void) { pthread_once(&resolve_once, resolve_symbols); }
static int app_callback(input_callback callback) {
    Dl_info owner;
    if (!callback || !dladdr((void *)callback, &owner) || !owner.dli_fname) return 0;
    const char *name = strrchr(owner.dli_fname, '/');
    return !strcmp(name ? name + 1 : owner.dli_fname, "appFw.so");
}
#else
static void test_callback(int, struct fx30_infra_event *);
static void second_callback(int, struct fx30_infra_event *);
static void resolve(void) {}
static int app_callback(input_callback callback) {
    return callback == test_callback || callback == second_callback;
}
#endif

static unsigned key_mask(uint32_t code) {
    for (unsigned i = 0; i < sizeof nav_keys / sizeof nav_keys[0]; ++i)
        if (nav_keys[i] == code) return 1u << i;
    if (code == 0x1f1) return 1u << 10;
    if (code == 0x1f8) return 1u << 11;
    /* Original UIBIZ_KEY_TACT_FN is in the same App subscription table. */
    if (code == 0x7095) return 1u << 9;
    /* Exposure mode dial key: required for movie-mode switching. */
    if (code == 0x71c7) return 1u << 8;
    /* Original FX30 subscription table has both raw keys; opt-in capture probe only. */
    if (getenv("FX30_CAPTURE_INPUT_PROBE") && !strcmp(getenv("FX30_CAPTURE_INPUT_PROBE"), "1")) {
        if (code == 0xa7) return 1u << 6;
        if (code == 0x1f1) return 1u << 7;
    }
    return 0;
}
static struct registration *find_registration(void *object, int id) {
    for (unsigned i = 0; i < sizeof registrations / sizeof registrations[0]; ++i)
        if (registrations[i].callback && registrations[i].object == object &&
            registrations[i].id == id) return &registrations[i];
    return NULL;
}

int fx30_set_callback(void *, int *, input_callback)
    __asm__("_ZN10InfraInput11SetCallbackEPiPFviP16_InfraInputEventE");
int fx30_set_callback(void *object, int *id, input_callback callback) {
    resolve();
    if (!real_set_callback) {
        fprintf(stderr, "FX30_INPUT_UNAVAILABLE symbol=SetCallback\n");
        return 0;
    }
    int result = real_set_callback(object, id, callback);
    if (!result || !id || *id < 0 || !app_callback(callback)) return result;
    pthread_mutex_lock(&registration_lock);
    struct registration *slot = find_registration(object, *id);
    for (unsigned i = 0; !slot && i < sizeof registrations / sizeof registrations[0]; ++i)
        if (!registrations[i].callback) slot = &registrations[i];
    if (slot) *slot = (struct registration){ object, callback, *id, 0 };
    pthread_mutex_unlock(&registration_lock);
    fprintf(stderr, "FX30_INPUT_REGISTER id=%d captured=%d\n", *id, slot != NULL);
    return result;
}

int fx30_set_key_list(void *, int, struct fx30_key_list *, int)
    __asm__("_ZN10InfraInput15SetEventKeyListEiP18_InfraInputKeyListi");
int fx30_set_key_list(void *object, int id, struct fx30_key_list *list, int count) {
    resolve();
    if (!real_set_key_list) {
        fprintf(stderr, "FX30_INPUT_UNAVAILABLE symbol=SetEventKeyList\n");
        return 0;
    }
    int result = real_set_key_list(object, id, list, count);
    unsigned mask = 0;
    if (result && list && count > 0 && count <= 2048)
        for (int i = 0; i < count; ++i)
            if (list[i].key == list[i].event && list[i].condition == 0x7ffffffeu)
                mask |= key_mask(list[i].key);
    pthread_mutex_lock(&registration_lock);
    struct registration *slot = find_registration(object, id);
    if (slot && result) slot->navigation = (mask & NAV_MASK) == NAV_MASK;
    int ready = slot && slot->navigation;
    pthread_mutex_unlock(&registration_lock);
    if (result && ready) {
        fprintf(stderr, "FX30_INPUT_READY id=%d count=%d\n", id, count);
        pthread_once(&worker_once, start_live_worker);
    }
    return result;
}

int fx30_remove_callback(void *, int) __asm__("_ZN10InfraInput10RmCallbackEi");
int fx30_remove_callback(void *object, int id) {
    resolve();
    pthread_mutex_lock(&registration_lock);
    struct registration *slot = find_registration(object, id);
    if (slot) memset(slot, 0, sizeof *slot);
    pthread_mutex_unlock(&registration_lock);
    if (!real_remove_callback) {
        fprintf(stderr, "FX30_INPUT_UNAVAILABLE symbol=RmCallback\n");
        return 0;
    }
    return real_remove_callback(object, id);
}

/* 0 means the original void callback returned, not delivery or UI acceptance.
 * Registration invalidation waits for this enqueue call; keep appFw loaded and gate UI readiness.
 */
int fx30_input_submit(uint32_t code, uint32_t status) {
    if (!key_mask(code) || status > 1) return -EINVAL;
    input_callback callback = NULL;
    int id = 0;
    pthread_mutex_lock(&registration_lock);
    for (unsigned i = 0; i < sizeof registrations / sizeof registrations[0]; ++i) {
        struct registration *slot = &registrations[i];
        if (!slot->callback || !slot->navigation) continue;
        if (callback) {
            pthread_mutex_unlock(&registration_lock);
            return -EEXIST;
        }
        callback = slot->callback;
        id = slot->id;
    }
    if (!callback) {
        pthread_mutex_unlock(&registration_lock);
        return -EAGAIN;
    }
    struct fx30_infra_event event = { .code = code, .status = (int32_t)status,
        .previous_status = status ? 0 : 1, .from_type = 1 };
    callback(id, &event);
    pthread_mutex_unlock(&registration_lock);
#ifndef FX30_INPUT_SELFTEST
    extern void fx30_log_drive_state(void);
    const char *burst = getenv("FX30_BURST_CONFIG");
    const char *native_still = getenv("FX30_NATIVE_STILL");
    if ((burst && !strcmp(burst, "1")) || (native_still && !strcmp(native_still, "1")))
        fx30_log_drive_state();
#endif
#ifndef FX30_INPUT_SELFTEST
    const char *pixel = getenv("FX30_PIXEL_SHIFT_OBSERVE");
    if (pixel && !strcmp(pixel, "1")) {
        extern void fx30_log_pixel_shift_state(void);
        fx30_log_pixel_shift_state();
    }
    const char *video = getenv("FX30_VIDEO_OBSERVE");
    if (video && !strcmp(video, "1")) {
        extern void fx30_log_video_state(void);
        fx30_log_video_state();
    }
#endif
    fprintf(stderr, "FX30_INPUT_CALLBACK_RETURNED id=%d raw=%#x status=%u\n", id, code, status);
    return 0;
}

static int parse_request(char *text, uint32_t *code, uint32_t *status) {
    while (isspace((unsigned char)*text)) ++text;
    if (!isxdigit((unsigned char)*text)) return 0;
    char *end;
    errno = 0;
    unsigned long raw = input_strtoul(text, &end, 16);
    if (errno || end == text || raw > UINT32_MAX || !isspace((unsigned char)*end)) return 0;
    text = end;
    while (isspace((unsigned char)*text)) ++text;
    if (*text != '0' && *text != '1') return 0;
    uint32_t down = (uint32_t)(*text++ - '0');
    while (isspace((unsigned char)*text)) ++text;
    if (*text) return 0;
    *code = (uint32_t)raw; *status = down;
    return 1;
}

/* Single outstanding request: publish a complete regular file by atomic rename,
 * then wait for its removal before publishing another. Removal is not a UI ACK.
 */
static int consume_request(const char *path) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return errno == ENOENT ? 0 : -errno;
    struct stat info;
    if (input_stat(fd, &info) < 0) { int error = errno; close(fd); return -error; }
    if (!S_ISREG(info.st_mode)) { close(fd); return -EINVAL; }
    char buffer[96];
    ssize_t length = read(fd, buffer, sizeof buffer - 1);
    int error = errno;
    close(fd);
    if (length < 0) return -error;
    if (unlink(path) < 0) return -errno;
    uint32_t code = 0, status = 0;
    if (!length || length != info.st_size || info.st_size >= (off_t)sizeof buffer ||
        memchr(buffer, 0, (size_t)length)) {
        fprintf(stderr, "FX30_INPUT_REQUEST_REJECTED malformed=1\n");
        return 1;
    }
    buffer[length] = 0;
    if (!parse_request(buffer, &code, &status)) {
        fprintf(stderr, "FX30_INPUT_REQUEST_REJECTED malformed=1\n");
        return 1;
    }
    int result = fx30_input_submit(code, status);
    fprintf(stderr, "FX30_INPUT_REQUEST raw=%#x status=%u result=%d\n", code, status, result);
    return 1;
}

/* Called on the firmware UI thread before its normal processEvent pass. */
static const char touch_path[] = "/tmp/fx30-touch.request";
typedef void (*widget_update_fn)(void *);
typedef void (*widget_move_fn)(void *, uint8_t, int16_t, int16_t, const uint64_t *);
typedef void (*widget_button_fn)(void *, uint8_t, uint8_t, const uint64_t *);
static widget_update_fn widget_update;
static widget_move_fn widget_move;
static widget_button_fn widget_press, widget_release;
static pthread_once_t widget_symbols_once = PTHREAD_ONCE_INIT;

static void resolve_widget_symbols(void) {
    void *lib = dlopen("libObj.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!lib) return;
    widget_update = (widget_update_fn)dlsym(lib, "_ZN2ux6wgtsys12WidgetSystem17updateCurrentTimeEv");
    widget_move = (widget_move_fn)dlsym(lib, "_ZN2ux6wgtsys12WidgetSystem13postMouseMoveEhssNS_4core8MsecTimeE");
    widget_press = (widget_button_fn)dlsym(lib, "_ZN2ux6wgtsys12WidgetSystem14postMousePressEhhNS_4core8MsecTimeE");
    widget_release = (widget_button_fn)dlsym(lib, "_ZN2ux6wgtsys12WidgetSystem16postMouseReleaseEhhNS_4core8MsecTimeE");
    dlclose(lib);
}

#define TOUCH_TIMEOUT_MS 30000ull
/* Touch requests are process-global even if more than one appFw thread reaches
 * updateCurrentTime. Serialize the gesture so down/move/up cannot split across
 * per-thread instances. */
static uint64_t touch_deadline;
static pthread_mutex_t touch_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned touch_missing_logged;

static unsigned widget_symbols_missing(void) {
    unsigned missing = 0;
    if (!widget_update) missing |= 1u;
    if (!widget_move) missing |= 2u;
    if (!widget_press) missing |= 4u;
    if (!widget_release) missing |= 8u;
    if ((missing & 1u) && !(touch_missing_logged & 1u))
        fprintf(stderr, "TOUCH_SYMBOLS_MISSING symbol=updateCurrentTime\n");
    if ((missing & 2u) && !(touch_missing_logged & 2u))
        fprintf(stderr, "TOUCH_SYMBOLS_MISSING symbol=postMouseMove\n");
    if ((missing & 4u) && !(touch_missing_logged & 4u))
        fprintf(stderr, "TOUCH_SYMBOLS_MISSING symbol=postMousePress\n");
    if ((missing & 8u) && !(touch_missing_logged & 8u))
        fprintf(stderr, "TOUCH_SYMBOLS_MISSING symbol=postMouseRelease\n");
    touch_missing_logged |= missing;
    return missing;
}

static int touch_api_available(void) {
    return !(widget_symbols_missing() & (2u | 4u | 8u));
}

/* Caller must hold touch_lock. The widget methods are enqueue-style void
 * callbacks; the log means injection into WidgetSystem, not UI acceptance. */
static void dispatch_touch(void *widget, const char *phase, int x, int y, uint64_t now) {
    if (!touch_api_available()) return;
    if (!strcmp(phase, "ping")) return;
    if (!strcmp(phase, "down")) {
        if (touch_deadline) {
            widget_release(widget, 0, 1, &now);
            fprintf(stderr, "TOUCH_CANCEL reason=restart\n");
        }
        widget_move(widget, 0, (int16_t)x, (int16_t)y, &now);
        widget_press(widget, 0, 1, &now);
        touch_deadline = now + TOUCH_TIMEOUT_MS;
        fprintf(stderr, "TOUCH_DOWN x=%d y=%d\n", x, y);
    } else if (!strcmp(phase, "move")) {
        if (!touch_deadline) {
            fprintf(stderr, "TOUCH_MOVE x=%d y=%d ignored=not-active\n", x, y);
            return;
        }
        widget_move(widget, 0, (int16_t)x, (int16_t)y, &now);
        touch_deadline = now + TOUCH_TIMEOUT_MS;
        fprintf(stderr, "TOUCH_MOVE x=%d y=%d\n", x, y);
    } else if (!strcmp(phase, "up") || !strcmp(phase, "cancel")) {
        int cancel = !strcmp(phase, "cancel");
        if (!touch_deadline) {
            fprintf(stderr, "%s x=%d y=%d ignored=not-active\n",
                    cancel ? "TOUCH_CANCEL" : "TOUCH_UP", x, y);
            return;
        }
        widget_move(widget, 0, (int16_t)x, (int16_t)y, &now);
        widget_release(widget, 0, 1, &now);
        touch_deadline = 0;
        fprintf(stderr, "%s x=%d y=%d\n", cancel ? "TOUCH_CANCEL" : "TOUCH_UP", x, y);
    }
}

/* Caller must hold touch_lock. */
static void expire_touch(void *widget, uint64_t now) {
    if (!touch_deadline || now < touch_deadline) return;
    if (widget_release) widget_release(widget, 0, 1, &now);
    else (void)widget_symbols_missing();
    touch_deadline = 0;
    fprintf(stderr, "TOUCH_TIMEOUT\n");
}

static int touch_space(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

/* New host headers redirect sscanf to __isoc23_sscanf, absent in guest glibc 2.25.
 * Parse "<phase> <x> <y>" with trailing whitespace only, no garbage. */
static int parse_touch_message(const char *message, char phase[8], unsigned *x, unsigned *y) {
    const char *p = message;
    while (touch_space(*p)) ++p;
    size_t len = 0;
    while (p[len] && !touch_space(p[len])) ++len;
    if (!len || len > 7) return 0;
    memcpy(phase, p, len);
    phase[len] = 0;
    p += len;
    unsigned *out[2] = {x, y};
    for (int field = 0; field < 2; ++field) {
        while (touch_space(*p)) ++p;
        unsigned value = 0;
        int digits = 0;
        while (*p >= '0' && *p <= '9') {
            if (++digits > 4) return 0;
            value = value * 10 + (unsigned)(*p - '0');
            ++p;
        }
        if (!digits) return 0;
        *out[field] = value;
    }
    while (touch_space(*p)) ++p;
    return *p == 0;
}

static int known_touch_phase(const char *phase) {
    return !strcmp(phase, "down") || !strcmp(phase, "move") ||
           !strcmp(phase, "up") || !strcmp(phase, "cancel") ||
           !strcmp(phase, "ping");
}

/* Caller must hold touch_lock. */
static void poll_touch_locked(void *widget) {
    int fd = open(touch_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0 && !touch_deadline) return;
    struct timespec clock;
    if (clock_gettime(CLOCK_MONOTONIC, &clock) != 0) {
        if (fd >= 0) close(fd);
        return;
    }
    uint64_t now = (uint64_t)clock.tv_sec * 1000 + (uint64_t)clock.tv_nsec / 1000000;
    expire_touch(widget, now);
    if (fd < 0) return;
    struct stat info;
    char message[32];
    ssize_t count = -1;
    if (input_stat(fd, &info) == 0 && S_ISREG(info.st_mode))
        count = read(fd, message, sizeof message - 1);
    close(fd);
    if (count > 0 && count == info.st_size && !memchr(message, 0, (size_t)count)) {
        message[count] = 0;
        char phase[8];
        unsigned x, y;
        if (parse_touch_message(message, phase, &x, &y) && known_touch_phase(phase) &&
            x < 640 && y < 480) {
            dispatch_touch(widget, phase, (int)x, (int)y, now);
            if (strcmp(phase, "ping"))
                fprintf(stderr, "TOUCH_CONSUMED phase=%s x=%u y=%u\n", phase, x, y);
        } else {
            fprintf(stderr, "TOUCH_REJECTED malformed=1\n");
        }
    } else if (count >= 0) {
        fprintf(stderr, "TOUCH_REJECTED malformed=1\n");
    }
    unlink(touch_path);
}

static void poll_touch(void *widget) {
    if (pthread_mutex_trylock(&touch_lock) != 0) return;
    poll_touch_locked(widget);
    pthread_mutex_unlock(&touch_lock);
}

void fx30_widget_update_time(void *) __asm__("_ZN2ux6wgtsys12WidgetSystem17updateCurrentTimeEv");
void fx30_widget_update_time(void *widget) {
    pthread_once(&widget_symbols_once, resolve_widget_symbols);
    unsigned missing = widget_symbols_missing();
    if (!widget_update) return;
    widget_update(widget);
    if (missing & (2u | 4u | 8u)) return;
    /* Track only the App's WidgetSystem loop. Other libObj clients keep native behavior. */
    static __thread int app_ui;
    if (!app_ui) {
        Dl_info owner;
        if (dladdr(__builtin_return_address(0), &owner) && owner.dli_fname) {
            const char *name = strrchr(owner.dli_fname, '/');
            if (!strcmp(name ? name + 1 : owner.dli_fname, "appFw.so")) {
                app_ui = 1;
                int fd = open("/tmp/fx30-touch.ready", O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
                if (fd >= 0) close(fd);
            }
        }
    }
    if (app_ui) poll_touch(widget);
}

#ifndef FX30_INPUT_SELFTEST
static void *live_key_worker(void *unused) {
    (void)unused;
    /* The explicit still profile requests its initial mode once, independently
       of the navigation keys. MENU must preserve subsequent dial selections. */
    const char *still = getenv("FX30_NATIVE_STILL");
    if (still && !strcmp(still, "1")) {
        extern int fx30_drive_mode_request_still(void);
        (void)fx30_drive_mode_request_still();
    }
    for (;;) {
        int result = consume_request("/tmp/fx30-key.request");
        if (result < 0) {
            fprintf(stderr, "FX30_INPUT_WORKER_STOP error=%d\n", result);
            return NULL;
        }
        usleep(20000);
    }
}
static void start_live_worker(void) {
    pthread_t thread;
    int result = pthread_create(&thread, NULL, live_key_worker, NULL);
    int detach = result ? 0 : pthread_detach(thread);
    fprintf(stderr, "FX30_INPUT_WORKER_START result=%d detach=%d path=/tmp/fx30-key.request\n", result, detach);
}
#else
#include <assert.h>
static unsigned worker_starts;
static void start_live_worker(void) { ++worker_starts; }
static unsigned calls;
static int seen_id, next_id, mock_result = 1;
static struct fx30_infra_event seen_event;
static void test_callback(int id, struct fx30_infra_event *event) {
    ++calls; seen_id = id; seen_event = *event;
}
static void second_callback(int id, struct fx30_infra_event *event) { test_callback(id, event); }
static void unrelated_callback(int id, struct fx30_infra_event *event) { test_callback(id, event); }
static int mock_set(void *object, int *id, input_callback callback) {
    assert(object && callback);
    if (mock_result) *id = next_id++;
    return mock_result;
}
static int mock_list(void *object, int id, struct fx30_key_list *list, int count) {
    assert(object && id >= 0 && list && count > 0);
    return mock_result;
}
static int mock_remove(void *object, int id) { assert(object && id >= 0); return 1; }
static unsigned mock_touch_moves, mock_touch_presses, mock_touch_releases;
static int16_t mock_touch_x, mock_touch_y;
static void mock_widget_move(void *widget, uint8_t id, int16_t x, int16_t y, const uint64_t *now) {
    (void)widget; (void)id; (void)now;
    ++mock_touch_moves; mock_touch_x = x; mock_touch_y = y;
}
static void mock_widget_button(void *widget, uint8_t id, uint8_t button, const uint64_t *now) {
    (void)widget; (void)id; (void)button; (void)now;
    if (button) ++mock_touch_presses; else ++mock_touch_releases;
}
static void mock_widget_release(void *widget, uint8_t id, uint8_t button, const uint64_t *now) {
    (void)widget; (void)id; (void)button; (void)now;
    ++mock_touch_releases;
}
int main(void) {
    int object, other_object, id, other_id;
    struct fx30_key_list list[6];
    for (unsigned i = 0; i < 6; ++i)
        list[i] = (struct fx30_key_list){ nav_keys[i], nav_keys[i], 0x7ffffffeu };
    real_set_callback = mock_set; real_set_key_list = mock_list;
    real_remove_callback = mock_remove;
    assert(fx30_input_submit(0x1ab, 1) == -EAGAIN);
    assert(fx30_input_submit(0x6000f, 1) == -EINVAL);
    assert(fx30_input_submit(0x1ab, 2) == -EINVAL);
    assert(fx30_set_callback(&object, &id, test_callback) == 1 && id == 0);
    assert(fx30_input_submit(0x1ab, 1) == -EAGAIN);
    assert(fx30_set_key_list(&object, id, list, 5) == 1);
    assert(fx30_input_submit(0x1ab, 1) == -EAGAIN);
    assert(fx30_set_key_list(&object, id, list, 6) == 1);
    assert(worker_starts == 1);
    assert(fx30_input_submit(0x7095, 1) == 0 && seen_event.code == 0x7095 && seen_event.status == 1);
    assert(seen_event.previous_status == 0 && seen_event.from_type == 1 && !seen_event.repeat);
    assert(fx30_input_submit(0x7095, 0) == 0 && seen_event.status == 0 && seen_event.previous_status == 1);
    assert(fx30_input_submit(0x1ad, 1) == -EINVAL);
    assert(fx30_input_submit(0x71c7, 1) == 0 && seen_event.code == 0x71c7 && seen_event.status == 1);
    assert(seen_event.previous_status == 0 && seen_event.from_type == 1 && !seen_event.repeat);
    assert(fx30_input_submit(0x71c7, 0) == 0 && seen_event.status == 0 && seen_event.previous_status == 1);
    assert(fx30_input_submit(0x1f8, 1) == 0 && seen_event.code == 0x1f8 && seen_event.status == 1);
    assert(fx30_input_submit(0xa7, 1) == -EINVAL);
    setenv("FX30_CAPTURE_INPUT_PROBE", "1", 1);
    assert(fx30_input_submit(0xa7, 1) == 0 && seen_event.code == 0xa7);
    assert(fx30_input_submit(0x1f1, 0) == 0 && seen_event.code == 0x1f1);
    unsetenv("FX30_CAPTURE_INPUT_PROBE");
    assert(fx30_input_submit(0xa7, 1) == -EINVAL);
    uint32_t code, status;
    char valid[] = "0x1ab 1\n";
    assert(parse_request(valid, &code, &status) && code == 0x1ab && status == 1);
    const char *invalid[] = { "1ab 2", "1ab 01", "1ab 1 junk", "+1ab 1", "-1ab 1",
        "100000001ab 1", "ffffffffffffffffffffffffffff 1" };
    for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        char text[96]; snprintf(text, sizeof text, "%s", invalid[i]);
        assert(!parse_request(text, &code, &status));
    }
    char directory[] = "/tmp/fx30-input-selftest-XXXXXX", path[128];
    assert(mkdtemp(directory));
    snprintf(path, sizeof path, "%s/request", directory);
    FILE *request = fopen(path, "w"); assert(request);
    assert(fputs("1ac 1\n", request) >= 0 && !fclose(request));
    unsigned mailbox_before = calls;
    assert(consume_request(path) == 1 && calls == mailbox_before + 1 && seen_event.code == 0x1ac);
    assert(access(path, F_OK) < 0 && errno == ENOENT);
    assert(consume_request(path) == 0 && calls == mailbox_before + 1);
    request = fopen(path, "w"); assert(request);
    assert(fputs("6000f 1\n", request) >= 0 && !fclose(request));
    assert(consume_request(path) == 1 && calls == mailbox_before + 1);
    assert(!rmdir(directory));
    for (unsigned i = 0; i < 6; ++i) {
        for (uint32_t down = 0; down <= 1; ++down) {
            unsigned before = calls;
            assert(fx30_input_submit(nav_keys[i], down) == 0 && calls == before + 1);
            assert(seen_id == 0 && seen_event.code == nav_keys[i] && seen_event.status == (int32_t)down);
            assert(seen_event.previous_status == (down ? 0 : 1) && seen_event.from_type == 1);
            assert(!seen_event.repeat && !seen_event.ex_info && !seen_event.inhibit);
        }
    }
    assert(fx30_set_callback(&other_object, &other_id, unrelated_callback) == 1);
    assert(fx30_set_key_list(&other_object, other_id, list, 6) == 1);
    assert(fx30_input_submit(0x1ac, 1) == 0);
    assert(fx30_set_callback(&other_object, &other_id, second_callback) == 1);
    assert(fx30_set_key_list(&other_object, other_id, list, 6) == 1);
    unsigned before = calls;
    assert(fx30_input_submit(0x1ab, 1) == -EEXIST && calls == before);
    assert(fx30_remove_callback(&other_object, other_id) == 1);
    mock_result = 0;
    assert(fx30_set_callback(&object, &id, test_callback) == 0);
    assert(fx30_set_key_list(&object, id, list, 5) == 0);
    assert(fx30_input_submit(0x1ab, 1) == 0);
    assert(fx30_remove_callback(&object, id) == 1);
    assert(fx30_input_submit(0x1ab, 1) == -EAGAIN);
    assert(worker_starts == 1);

    char touch_phase[8];
    unsigned touch_x, touch_y;
    char cancel_msg[] = "cancel 319 239\n";
    assert(parse_touch_message(cancel_msg, touch_phase, &touch_x, &touch_y));
    assert(!strcmp(touch_phase, "cancel") && touch_x == 319 && touch_y == 239);
    char bad_phase[] = "cancelx 1 1";
    assert(!parse_touch_message(bad_phase, touch_phase, &touch_x, &touch_y) ||
           !known_touch_phase(touch_phase));

    widget_move = mock_widget_move;
    widget_press = mock_widget_button;
    widget_release = mock_widget_release;
    touch_deadline = 0;
    dispatch_touch(&object, "down", 100, 100, 1000);
    assert(mock_touch_moves == 1 && mock_touch_presses == 1 && !mock_touch_releases);
    assert(touch_deadline == 1000 + TOUCH_TIMEOUT_MS);
    dispatch_touch(&object, "move", 150, 100, 1100);
    assert(mock_touch_moves == 2 && mock_touch_x == 150 && mock_touch_y == 100);
    dispatch_touch(&object, "up", 150, 100, 1200);
    assert(mock_touch_releases == 1 && !touch_deadline);
    dispatch_touch(&object, "up", 150, 100, 1300);
    assert(mock_touch_releases == 1);
    dispatch_touch(&object, "down", 100, 100, 2000);
    dispatch_touch(&object, "cancel", 110, 100, 2100);
    assert(mock_touch_releases == 2 && !touch_deadline);
    dispatch_touch(&object, "down", 100, 100, 3000);
    expire_touch(&object, 3000 + TOUCH_TIMEOUT_MS);
    assert(mock_touch_releases == 3 && !touch_deadline);
    widget_release = NULL;
    dispatch_touch(&object, "down", 100, 100, 4000);
    assert(mock_touch_presses == 3 && !touch_deadline);
    widget_release = mock_widget_release;
    puts("FX30_INPUT_SELFTEST_OK (mock callbacks, mailbox and touch state; no firmware execution)");
    return 0;
}
#endif
