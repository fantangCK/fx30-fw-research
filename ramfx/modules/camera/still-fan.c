#ifdef RAMFX_DIAGNOSTICS
#define _GNU_SOURCE
#include "../features.h"
#include <dlfcn.h>
#include <link.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

/* ILME-FX30 6.01 only. The UI thread issues one event, never a BO setter.
 * No timer, persisted switch or replay on wake. Only undo our own request. */
enum fan_session { IDLE, ACTIVE, WAIT_ON, WAIT_OFF };
static _Atomic enum fan_session ownership;
static atomic_flag busy = ATOMIC_FLAG_INIT;

struct still_bus {
    int (*queue)(unsigned, unsigned, uintptr_t);
    int (*alloc)(uint32_t, void **, unsigned, int);
    int (*send)(uint32_t, void *);
    int (*recv)(uint32_t, void **, int);
    int (*size)(void *);
    int (*release)(uint32_t, void *);
};

static int matching_upm(void)
{
    /* GNU build ID in the stock module's note at 0x40. */
    static const unsigned char id[] = {
        0x60,0x6e,0x9d,0xe0,0xba,0x59,0xfb,0xb9,0x46,0x36,
        0x85,0x96,0x80,0xd4,0xb0,0xa7,0xfa,0xd7,0xfd,0xdf
    };
    unsigned char buf[sizeof id];
    FILE *f = fopen("/usr/kmod/upm.ko", "rb");
    if (!f) return 0;
    int ok = !fseek(f, 0x50, SEEK_SET) && fread(buf, 1, sizeof buf, f) == sizeof buf &&
             !memcmp(buf, id, sizeof id);
    fclose(f);
    return ok;
}

#define CONTROLLER_PATH "/usr/lib/libfan.so"
static int controller(struct dl_phdr_info *info, size_t size, void *out)
{
    (void)size;
    if (!info->dlpi_name || strcmp(info->dlpi_name, CONTROLLER_PATH)) return 0;
    int code = 0, data = 0;
    for (unsigned i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) *seg = &info->dlpi_phdr[i];
        if (seg->p_type != PT_LOAD || !(seg->p_flags & PF_R)) continue;
        if ((seg->p_flags & PF_X) && seg->p_vaddr <= 0x1e08 &&
            seg->p_memsz >= 0x4368 - seg->p_vaddr) code = 1;
        if ((seg->p_flags & PF_W) && seg->p_vaddr <= 0x16330 &&
            seg->p_memsz >= 0x16420 - seg->p_vaddr) data = 1;
    }
    const uintptr_t base = info->dlpi_addr;
    if (code && data && *(const uint32_t *)(base + 0x1e08) == 0x5280d222 &&
        *(const uint32_t *)(base + 0x3770) == 0xb9041c40 &&
        *(const uint32_t *)(base + 0x3820) == 0xb9000660 &&
        *(const uint32_t *)(base + 0x4364) == 0xb90332d4)
        *(const volatile uint32_t **)out = (const volatile uint32_t *)(base + 0x16330);
    return 1;
}

/* GET_BATTERY_OPTION, one private reply queue per field. Successful send
 * transfers ownership. The queue release ABI takes the ID, not its address. */
static int bo_read(const struct still_bus *bus, unsigned field)
{
    const uint32_t route = 0x80920871;
    uint32_t q = 0;
    if (bus->queue(0x2a, 0x92, (uintptr_t)&q)) return -1;
    uint32_t request[52] = { [0]=3, [2]=12, [8]=0x920172, [9]=1,
                             [10]=0xff00 | field, [41]=q };
    void *msg = NULL;
    int value = -1;
    if (!bus->alloc(route, &msg, sizeof request, 1) && msg) {
        memcpy(msg, request, sizeof request);
        if (bus->send(route, msg)) {
            bus->release(route, msg);
        } else {
            msg = NULL;
            if (!bus->recv(q, &msg, 100) && msg) {
                const unsigned char *p = msg;
                if (bus->size(msg) >= 34 && !memcmp(p, "\0\0\0\0", 4) && p[32] == field)
                    value = p[33];
                if (bus->release(q, msg)) value = -1;
            }
        }
    }
    return bus->queue(0x4a, 0, q) ? -1 : value;
}

static const char *standby(uintptr_t base, const struct still_bus *bus)
{
    /* Auto is AP row 0 but BO 71 value 1. No other policy is qualified. */
    static const struct { unsigned field, expected; const char *reason; } gates[] = {
        {71, 1, "Auto not confirmed"}, {70, 0, "Rec not idle"},
        {61, 0, "Heat not clear"}, {2, 2, "Switch to Still"}
    };
    unsigned policy = ramfx_fan_get(base);
    if (policy) return policy > 3 ? "Fan unavailable" : "Select Auto";
    for (unsigned i = 0; i < sizeof gates / sizeof gates[0]; ++i) {
        int value = bo_read(bus, gates[i].field);
        if (value < 0) return "Fan read failed";
        if ((unsigned)value != gates[i].expected) return gates[i].reason;
    }
    return NULL;
}

/* sent / target / selector. A controller level is not an RPM measurement. */
static int output(const volatile uint32_t *ctrl)
{
    uint32_t sent = ctrl[0], target = ctrl[1], selector = ctrl[59];
    if (sent != target) return -1;
    if (!sent && !selector) return 0;
    return sent == 7 && selector == 2 ? 7 : -1;
}

static const char *still_request(uintptr_t base, const struct still_bus *bus,
                                 const volatile uint32_t *ctrl, enum still_fan_op op, int *level)
{
    const char *error = standby(base, bus);
    if (error) return error;
    int before = output(ctrl);
    if (before < 0 || output(ctrl) != before) return "Fan state unknown";
    if (op == STILL_READ) {
        *level = before;
        return NULL;
    }
    /* A late event can still change the controller. Do not treat the old
     * tuple as a successful Off or allow a second On while it is pending.
     * Only an explicit Off may reconcile a previously unconfirmed request. */
    if (ownership == WAIT_ON || ownership == WAIT_OFF) {
        if (op != STILL_OFF) return "Check fan first";
        if (before != (ownership == WAIT_ON ? 7 : 0)) return "Restart Required";
    }
    if (before == 7 && ownership == IDLE) return "Fan not owned";
    int wanted = op == STILL_ON ? 7 : 0;
    if (before == wanted) {
        if (!wanted) ownership = IDLE;
        *level = before;
        return NULL;
    }

    const uint32_t route = 0x80920915; /* UPM_TSK_FAN */
    void *msg = NULL;
    if (bus->alloc(route, &msg, 8, 1) || !msg) return "Fan queue unavailable";
    /* GETs are not atomic: recheck every interlock after allocation. */
    error = standby(base, bus);
    if (!error && output(ctrl) != before) error = "Fan state changed";
    if (error) {
        bus->release(route, msg);
        return error;
    }
    /* Movie standby Off-in-Rec exists only inside the On event. Off sends
     * the verified actual Still/Auto pair. Neither changes the camera mode. */
    const uint8_t event[8] = {1, 0, 0, 0x80, wanted ? 1 : 2, wanted ? 3 : 1, 0, 0};
    memcpy(msg, event, sizeof event);
    if (bus->send(route, msg)) {
        bus->release(route, msg);
        return "Fan request failed";
    }
    ownership = wanted ? WAIT_ON : WAIT_OFF;
    for (unsigned i = 0; i < 20 && output(ctrl) != wanted; ++i)
        nanosleep(&(struct timespec){0, 10000000L}, NULL);
    /* Don't retry or send a blind rollback: Sony may have taken control. */
    if (output(ctrl) != wanted || standby(base, bus) || output(ctrl) != wanted)
        return "Fan output unconfirmed";
    ownership = wanted ? ACTIVE : IDLE;
    *level = wanted;
    return NULL;
}

int ramfx_still_fan_pending(void)
{
    return ownership != IDLE;
}

const char *ramfx_still_fan(uintptr_t base, enum still_fan_op op, int *level)
{
    if (!level || (unsigned)op > STILL_RESET) return "Bad fan request";
    *level = -1;
    if (atomic_flag_test_and_set(&busy)) return "Fan busy";
    const char *error = NULL;
    if (op != STILL_RESET || ownership != IDLE) {
        error = "Fan unavailable";
        const volatile uint32_t *ctrl = NULL;
        void *fan = dlopen(CONTROLLER_PATH, RTLD_NOLOAD | RTLD_LAZY);
        void *osal = dlopen("/usr/lib/libosal_uipc.so", RTLD_NOLOAD | RTLD_LAZY);
        if (fan && osal && matching_upm()) {
            dl_iterate_phdr(controller, &ctrl);
            struct still_bus bus = {
                dlsym(osal, "osal_dynamic_id"), dlsym(osal, "osal_valloc_msg_wait"),
                dlsym(osal, "osal_snd_msg"), dlsym(osal, "osal_rcv_msg_tmo"),
                dlsym(osal, "osal_msg_size"), dlsym(osal, "osal_free_msg")
            };
            if (ctrl && bus.queue && bus.alloc && bus.send && bus.recv && bus.size && bus.release)
                error = still_request(base, &bus, ctrl, op, level);
        }
        if (osal) dlclose(osal);
        if (fan) dlclose(fan);
    }
    atomic_flag_clear(&busy);
    return error;
}
#endif
