"""Host checks for the RAW/ADC warm-resume watchdog without a camera."""
from pathlib import Path
import subprocess
import tempfile

src = (Path(__file__).resolve().parents[1] / 'modules/menu/menu-core.c').read_text()
start = src.index('static long long raw_adc_boot_ms(')
end = src.index('/* END raw adc watchdog */', start)
fn = src[start:end]
code = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <setjmp.h>
#define MENU_LOG(...) ((void)0)
#define CLOCK_BOOTTIME 7
struct timespec { long tv_sec; long tv_nsec; };
static long long fake_now;
static int clock_gettime(int id, struct timespec *t)
{
    assert(id == CLOCK_BOOTTIME);
    t->tv_sec = (long)(fake_now / 1000);
    t->tv_nsec = (long)((fake_now % 1000) * 1000000LL);
    return 0;
}
static jmp_buf escape;
static unsigned sleeps, max_sleeps, suspend_at;
static int usleep(unsigned us)
{
    assert(us == 250000);
    if (sleeps >= max_sleeps) longjmp(escape, 1);
    ++sleeps;
    fake_now += 250;
    if (sleeps == suspend_at) fake_now += 5000;
    return 0;
}
static uintptr_t app_base;
static int available = 1, adc_rc = 1;
static unsigned mode = 4, calls, modes[64];
static long long times[64];
static int ramfx_raw_available(uintptr_t base)
{
    assert(base == app_base);
    return available;
}
static unsigned ramfx_raw_adc_mode(uintptr_t base)
{
    assert(base == app_base);
    return mode;
}
static int ramfx_adc14_change(unsigned value)
{
    assert(calls < sizeof modes / sizeof modes[0]);
    modes[calls] = value;
    times[calls] = fake_now;
    ++calls;
    return adc_rc;
}
static unsigned hs_calls, cl_calls;
static long long hs_times[64], cl_times[64];
static int cl_current, cl_rc;
static int ramfx_hs200m_sync(void)
{
    assert(hs_calls < sizeof hs_times / sizeof hs_times[0]);
    hs_times[hs_calls++] = fake_now;
    return 1;
}
static int ramfx_cl_current(void) { return cl_current; }
static int ramfx_cl_sync(void)
{
    assert(cl_calls < sizeof cl_times / sizeof cl_times[0]);
    cl_times[cl_calls++] = fake_now;
    return cl_rc;
}
''' + fn + r'''
static void reset(void)
{
    fake_now = 0;
    sleeps = suspend_at = calls = 0;
    available = 1;
    adc_rc = 1;
    mode = 4;
    hs_calls = cl_calls = 0;
    cl_current = 0;
    cl_rc = 0;
}
static void run_case(unsigned sleep_limit)
{
    max_sleeps = sleep_limit;
    if (!setjmp(escape))
        (void)raw_adc_watchdog_main(NULL);
}
static void check_modes(unsigned value)
{
    for (unsigned i = 0; i < calls; ++i)
        assert(modes[i] == value);
}
int main(void)
{
    reset();
    run_case(12);
    assert(calls == 3);
    assert(times[0] == 1000 && times[1] == 2000 && times[2] == 3000);
    check_modes(4);

    reset();
    mode = 3;
    run_case(8);
    assert(calls == 1 && times[0] == 1000);
    check_modes(3);

    reset();
    available = 0;
    run_case(12);
    assert(!calls);

    reset();
    adc_rc = -2;
    run_case(12);
    assert(calls == 3);
    check_modes(4);

    reset();
    suspend_at = 2;
    run_case(4);
    assert(calls == 1 && times[0] == 5500 && modes[0] == 4);
    assert(hs_calls == 1 && hs_times[0] == 5500);
    assert(!cl_calls);

    reset();
    cl_current = 2;
    run_case(40);
    assert(cl_calls == 1 && cl_times[0] == 8000);
    assert(hs_calls >= 2);

    reset();
    cl_current = 2;
    suspend_at = 2;
    run_case(4);
    assert(cl_calls == 1 && cl_times[0] == 5500);
    assert(hs_calls == 1 && hs_times[0] == 5500);

    puts("ADC watchdog cadence, availability, retry, resume and maintenance checks passed");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'watchdog'
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-x', 'c', '-', '-o', str(exe)],
                   input=code, text=True, check=True)
    subprocess.run([str(exe)], check=True)
