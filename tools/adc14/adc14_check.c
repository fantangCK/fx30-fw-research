/* FX30 6.01 ADC14 enum-table state checker. READ-ONLY.
 *
 * Reuses fx30read.c (unmodified) for syscalls, output, and the single read-only
 * coprocessor transfer path (direction 0: coprocessor -> main memory), exactly as
 * helper_fx30/ddxbase_check.c does. Zero write paths anywhere in this file.
 *
 * What it reads: the one 64-byte cache line at CP VA 0x220dc0 that holds the
 * stills-mode enum->sensor-mode lookup table (six u32 entries at +4):
 *   enum1 0xa000 / enum2 0xa100 = stock; the row periods of the two full-size
 *   modes are the ADC14-candidate and ADC12 timings. The force designs write
 *   entry[1] or entry[0]; this checker reports what the camera holds now.
 *
 * Verdicts (one line, machine-parseable, "adc14 verdict: ..."):
 *   STOCK         entry0 0xa000, entry1 0xa100, all guards as in the 6.01 file
 *   ADC14-FORCED  entry0 0xa000, entry1 0xa000  (the adc14a000 design applied)
 *   ADC12-FORCED  entry0 0xa100, entry1 0xa100  (the adc12a100 design applied)
 *   BOTH-FORCED   entry0 0xa100, entry1 0xa000  (both forces, restored by adc14stock all the same)
 *   FOREIGN       anything else: the write designs would refuse; do not write
 *   NOT READY     a guard mismatch or a read error: this is not the expected table
 */
#define constructor unused
#include "fx30read.c"
#undef constructor

#define ENUM_LINE 0x220dc0U          /* the table's 64-byte cache line */
#define ENUM_TAIL 0xbf004770U        /* bytes 70 47 00 bf read as a little-endian u32 */        /* bx lr; nop -- end of the enum-map function */
static const u8 HEAD16[16] = { 0xf0, 0xb5, 0x03, 0xaf, 0x2d, 0xe9, 0x00, 0x07, 0x05, 0x46, 0x0c, 0x46, 0xe9, 0x6d, 0x8e, 0x68 };

static u32 le32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }

static void put32(u32 v)
{
    u8 b[4] = { (u8)(v >> 24), (u8)(v >> 16), (u8)(v >> 8), (u8)v };
    puts_("0x"); puthex(b, 4);
}

static const char *entry_state(u32 v, int index)
{
    static const u32 virt[4] = { 0xa001, 0xa002, 0xa101, 0xa102 };
    if (index == 0)
        return v == 0xa000 ? "stock 0xa000 (ADC14-candidate full-size)" : v == 0xa100 ? "FORCED 0xa100 (ADC12 full-size)" : "FOREIGN";
    if (index == 1)
        return v == 0xa100 ? "stock 0xa100 (ADC12 full-size)" : v == 0xa000 ? "FORCED 0xa000 (ADC14-candidate full-size)" : "FOREIGN";
    return v == virt[index - 2] ? "stock virtual mode" : "FOREIGN";
}

static void check_adc14(void)
{
    u32 handle = 0;
    cp_phys = cam_dmm_alloc(CP_PAGE, &handle);
    if (!cp_phys) { puts_("!! buffer allocation failed\n"); return; }
    if ((cp_phys & 0x3f) || cp_phys < RAM_LO || cp_phys + CP_PAGE > RAM_HI) {
        puts_("!! buffer address not usable\n");
        cam_dmm_free(handle);
        return;
    }
    i64 fd = sys_open("/dev/mem", F_RDONLY_SYNC, 0);
    if (fd < 0) { puts_("!! /dev/mem open failed\n"); cam_dmm_free(handle); return; }
    u64 lead = cp_phys & 0xfff, maplen = (lead + CP_PAGE + 0xfff) & ~0xfffUL;
    i64 m = sys_mmap_ro((int)fd, maplen, cp_phys - lead);
    if (m == -1) { puts_("!! mmap of the buffer failed\n"); sys_close((int)fd); cam_dmm_free(handle); return; }
    cp_buf = (const u8 *)m + lead;
    cp_ok = 1;

    u8 line[64];
    if (!cp_bytes(ENUM_LINE, line, sizeof line)) {
        puts_("adc14 verdict: NOT READY: the enum-table line could not be read\n");
        goto out;
    }
    puts_("enum line "); puthex(line, sizeof line); puts_("\n");

    int guards_ok = 1;
    if (le32(line) != ENUM_TAIL) { puts_("guard tail MISMATCH\n"); guards_ok = 0; }
    if (!same(line + 0x1c, HEAD16, sizeof HEAD16)) { puts_("guard head MISMATCH\n"); guards_ok = 0; }
    static const u32 virt[4] = { 0xa001, 0xa002, 0xa101, 0xa102 };
    for (int i = 0; i < 4; i++)
        if (le32(line + 0x0c + i * 4) != virt[i]) { puts_("guard virtual-entry MISMATCH\n"); guards_ok = 0; }

    u32 e[6];
    for (int i = 0; i < 6; i++) {
        e[i] = le32(line + 4 + i * 4);
        puts_("entry["); putnum(i); puts_("] "); put32(e[i]); puts_("  "); puts_(entry_state(e[i], i)); puts_("\n");
    }

    if (!guards_ok) {
        puts_("adc14 verdict: NOT READY: guard mismatch -- this is not the expected 6.01 table\n");
    } else if (e[0] == 0xa000 && e[1] == 0xa100) {
        puts_("adc14 verdict: STOCK\n");
    } else if (e[0] == 0xa000 && e[1] == 0xa000) {
        puts_("adc14 verdict: ADC14-FORCED\n");
    } else if (e[0] == 0xa100 && e[1] == 0xa100) {
        puts_("adc14 verdict: ADC12-FORCED\n");
    } else if (e[0] == 0xa100 && e[1] == 0xa000) {
        puts_("adc14 verdict: BOTH-FORCED\n");
    } else {
        puts_("adc14 verdict: FOREIGN\n");
    }
out:
    sys_munmap((void *)m, maplen);
    sys_close((int)fd);
    cam_dmm_free(handle);
}

__attribute__((constructor)) static void adc14_check_ctor(void)
{
    i64 fd = sys_open(RESULT_PATH, F_NEW, 0600);
    if (fd < 0) return;
    out_fd = (int)fd;
    puts_("adc14check 1\n");
    puts_("== ADC14 enum-table state check (read-only)\n");
    check_adc14();
    puts_("== done\n");
    sys_close((int)fd);
    out_fd = -1;
}
