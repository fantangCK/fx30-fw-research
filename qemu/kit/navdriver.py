#!/usr/bin/env python3
"""Interactive FX30 menu navigator, queue-based.

Key producers (keypad.py etc.) drop numbered files into /tmp/navq/.
Driver consumes them in order, one key at a time, screendump after each.
Commands: MENU ENTER UP DOWN LEFT RIGHT FN SHUTTER SHUTTER_HALF EXPOSURE_MODE
Special: DUMP, IMLOG, QUIT, SEQ:A,B,C
"""
import json
import os
import re
import sys
import time
from contextlib import ExitStack
from pathlib import Path
from queue import Empty

KIT = Path('/root/fx30/fx30-qemu/runtime/analysis')
sys.path.insert(1, str(KIT))
if os.environ.get('FX30_RAMFX_CHECKPOINT') == '1':
    overlay = Path(__file__).resolve().parent / 'overlay/runtime/analysis'
    if (overlay / 'fx30_qemu.py').is_file():
        os.environ['FX30_RUNTIME_ANALYSIS'] = str(KIT)
        sys.path.insert(1, str(overlay))
from fx30_qemu import Guest

CMDS = {'MENU': '1ab', 'FN': '7095', 'ENTER': '1ac', 'UP': '3', 'DOWN': '30',
        'LEFT': '15', 'RIGHT': '1af', 'EXPOSURE_MODE': '71c7', 'SHUTTER': 'a7',
        'SHUTTER_HALF': '1f1', 'DELETE': '1f8'}

EXTRA = ('fx30.run=1 memrsv=0x00020000@0x41d000000:uc fullsystem.sound-owner=1 '
         'memrsv=0x00500000@0x41e100000:uc memrsv=0x00160000@0x41c000000:uc '
         'fullsystem.pin-control-memory=1 memrsv=0x00002000@0x500000000:uc')

QDIR = Path('/tmp/navq')
TOUCH_REQUEST = '/tmp/fx30-touch.request'
IMLOG_COMMAND = ("printf '%s\\n' FX30_IMLOG_BEGIN && "
                 "grep -a FX30_RAMFX /tmp/im.log; "
                 "result=$?; printf '\\n%s\\n' FX30_IMLOG_END; (exit \"$result\")")


def parse_imlog(raw):
    lines = raw.splitlines()
    try:
        start = lines.index(b'FX30_IMLOG_BEGIN')
        end = lines.index(b'FX30_IMLOG_END', start + 1)
    except ValueError as exc:
        raise ValueError('missing IMLOG serial delimiters') from exc
    return [line for line in lines[start + 1:end] if line.startswith(b'FX30_RAMFX')]


def guest_in_exception_monitor(console):
    with console.open('rb') as stream:
        size = stream.seek(0, os.SEEK_END)
        stream.seek(max(0, size - 128 * 1024))
        tail = stream.read()
        return any(marker in tail for marker in (
            b'Entering exception monitor.', b'Exception>', b'kernel BUG at mm/slab.c:2984',
        ))


def send_monitor_help(vm):
    with vm.console.open('rb') as stream:
        size = stream.seek(0, os.SEEK_END)
        stream.seek(max(0, size - 128 * 1024))
        tail = stream.read()
    if b'Entering exception monitor.' not in tail or not tail.rstrip().endswith(b'Exception>'):
        return False
    try:
        vm.proc.stdin.write(b'help\r')
        vm.proc.stdin.flush()
        print('MONITOR_HELP_SENT console_offset=%d' % size, flush=True)
    except OSError as exc:
        print('MONITOR_HELP_FAILED', exc, flush=True)
    return True


def guest_clock_seconds(console):
    """Last kernel printk timestamp visible in the serial log, if any."""
    try:
        with console.open('rb') as stream:
            size = stream.seek(0, os.SEEK_END)
            stream.seek(max(0, size - 256 * 1024))
            tail = stream.read()
        stamps = re.findall(rb'\[\s*([0-9]+)\.[0-9]+\]', tail)
        return float(stamps[-1]) if stamps else None
    except Exception:
        return None


def host_qemu_stats(pid):
    stats = {}
    try:
        for line in Path('/proc/%d/status' % pid).read_text().splitlines():
            if line.startswith(('VmSize:', 'VmRSS:', 'RssAnon:', 'RssFile:')):
                key, value = line.split(':', 1)
                number = value.strip().split()[0]
                stats[key.lower() + '_kb'] = int(number)
    except Exception:
        pass
    return stats


def send_touch(vm, phase, x, y):
    command = (
        f"test ! -e {TOUCH_REQUEST} && "
        f"printf '%s\\n' '{phase} {x} {y}' > {TOUCH_REQUEST}.new && "
        f"mv {TOUCH_REQUEST}.new {TOUCH_REQUEST} && "
        f"(for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do "
        f"test ! -e {TOUCH_REQUEST} && exit 0; sleep 0.1; done; "
        f"test ! -e {TOUCH_REQUEST} || {{ rm -f {TOUCH_REQUEST}; exit 1; }} )"
    )
    try:
        _, rc = vm.run(command, timeout=6)
        if rc:
            print('TOUCH_FAILED', phase, x, y, 'rc', rc, flush=True)
        elif phase != 'ping':
            print('TOUCH_CONSUMED', phase, x, y, flush=True)
        return rc == 0
    except (OSError, RuntimeError, TimeoutError) as exc:
        print('TOUCH_FAILED', phase, x, y, exc, flush=True)
        return False


def capture_ui_stall(vm, run):
    """Capture safe procfs wait channels once per unresponsive interval."""
    command = (
        'for p in $(pidof im.elf); do '
        'for t in /proc/$p/task/*; do '
        'IFS= read -r w < "$t/wchan" || continue; '
        'case "$w" in vpool_alloc) echo "VPOOL_WAIT $t"; '
        'cat "$t/comm" "$t/stack";; esac; done; done'
    )
    try:
        out, rc = vm.run(command, timeout=8)
        path = run / f'ui-stall-{time.monotonic_ns()}.txt'
        path.write_bytes(out if isinstance(out, bytes) else out.encode())
        print('UI_STALL_DIAGNOSTICS', rc, path, flush=True)
    except (OSError, RuntimeError, TimeoutError) as exc:
        print('UI_STALL_DIAGNOSTICS_FAILED', exc, flush=True)


def main():
    run = Path(sys.argv[1])
    settle = 150
    if '--seconds' in sys.argv:
        settle = int(sys.argv[sys.argv.index('--seconds') + 1])
    run.mkdir(parents=True, exist_ok=True)
    QDIR.mkdir(exist_ok=True)
    for old in QDIR.iterdir():
        old.unlink()
    frame = [0]
    web_port = os.environ.get('FX30_WEB_PORT') or '8765'
    web = None
    telemetry_path = run / 'stability.jsonl'
    telemetry_started = time.monotonic()
    telemetry_last = [0.0]
    display_debug = None
    if os.environ.get('FX30_DISPLAY_DEBUG') == '1':
        from display_debug import DisplayDebug
        display_debug = DisplayDebug(run, pin_ap=os.environ.get('FX30_DISPLAY_DEBUG_PIN_AP') == '1')

    def telemetry(vm, state):
        now = time.monotonic()
        if state == 'tick' and now - telemetry_last[0] < 5.0:
            return
        telemetry_last[0] = now
        try:
            row = {
                'wall_elapsed': round(now - telemetry_started, 3),
                'state': state,
                'qemu_pid': vm.proc.pid,
                'qemu_rc': vm.proc.poll(),
                'console_bytes': vm.console.stat().st_size if vm.console.exists() else None,
                'guest_clock': guest_clock_seconds(vm.console),
            }
            row.update(host_qemu_stats(vm.proc.pid))
            with telemetry_path.open('a') as stream:
                stream.write(json.dumps(row, sort_keys=True) + '\n')
        except Exception:
            pass

    def dump(vm, tag=''):
        n = frame[0]
        frame[0] += 1
        ppm = run / ('frame-%03d%s.ppm' % (n, ('-' + tag) if tag else ''))
        vm.screendump(ppm)
        if web:
            web.publish(ppm)
        print('DUMPED', ppm, flush=True)
        if display_debug and not guest_in_exception_monitor(vm.console):
            try:
                display_debug.observe(vm, ppm)
            except (OSError, ValueError) as exc:
                print('DISPLAY_DEBUG_ERROR', exc, flush=True)

    imlog = [0]

    def dump_imlog(vm):
        """Copy filtered guest /tmp/im.log lines into the run directory."""
        n = imlog[0]
        imlog[0] += 1
        out, rc = vm.run(IMLOG_COMMAND, timeout=45)
        raw = out if isinstance(out, bytes) else str(out).encode()
        (run / ('imlog-%03d.raw.txt' % n)).write_bytes(raw)
        lines = parse_imlog(raw)
        target = run / ('imlog-%03d.txt' % n)
        target.write_bytes(b''.join(line + b'\n' for line in lines))
        print('IMLOG rc', rc, 'lines', len(lines), target, flush=True)

    def press(vm, key, code=None, interactive=False):
        code = code or CMDS[key]
        for status in (1, 0):
            if guest_in_exception_monitor(vm.console):
                print('GUEST_EXCEPTION: input stopped before', key, status, flush=True)
                return False
            # Preserve the pending edge if the guest's input worker stops.
            command = ("if test -e /tmp/fx30-key.request; then false; else "
                       "echo '%s %d' > /tmp/fx30-key.request.new && "
                       "mv /tmp/fx30-key.request.new /tmp/fx30-key.request && ("
                       "%s tries=0; "
                       "while test -e /tmp/fx30-key.request && test $tries -lt 50; do "
                       "sleep 0.1; tries=$((tries + 1)); done; "
                       "test ! -e /tmp/fx30-key.request); fi" % (code, status, "" if interactive else "sleep 0.8;"))
            # rc can be corrupted by OBS serial noise; verify delivery by
            # checking whether the request file was consumed, retry if not.
            delivered = False
            for attempt in range(3):
                try:
                    out, rc = vm.run(command, timeout=45)
                except Exception as exc:
                    print('KEY', key, status, 'TIMEOUT', exc, flush=True)
                    rc = 1
                print('KEY', key, status, 'rc', rc, 'attempt', attempt, flush=True)
                if not rc:
                    delivered = True
                    break
                try:
                    chk, crc = vm.run('test -e /tmp/fx30-key.request && echo HELD || echo GONE', timeout=15)
                    if not crc and b'GONE' in chk.splitlines():
                        print('KEY', key, status, 'delivered-despite-rc', flush=True)
                        delivered = True
                        break
                    # still held: drop the stale request so the retry is not a double press
                    vm.run('rm -f /tmp/fx30-key.request', timeout=15)
                except Exception as exc:
                    print('KEY', key, status, 'verify-failed', exc, flush=True)
            if not delivered:
                return False
        return True

    def handle(vm, text):
        rawtext = text.strip()
        if rawtext.startswith('RAMFX:'):
            fields = rawtext.split(':')
            if (len(fields) != 3 or fields[1] != run.name or
                    fields[2] not in ('ENTER', 'MENU', 'LEFT', 'IMLOG')):
                return True
            rawtext = fields[2]
        text = rawtext.upper()
        if not text:
            return True
        if text == 'RAMFX_SAVE' and os.environ.get('FX30_RAMFX_CHECKPOINT') == '1':
            try:
                from ramfx_checkpoint import save
                save(vm)
            except Exception as exc:
                print('RAMFX_SAVE_FAILED', exc, flush=True)
            return True
        if text == 'QUIT':
            return False
        if text == 'DUMP':
            dump(vm)
        elif text == 'IMLOG':
            if guest_in_exception_monitor(vm.console):
                print('IMLOG_FAILED guest in exception monitor', flush=True)
            else:
                try:
                    dump_imlog(vm)
                except Exception as exc:
                    print('IMLOG_FAILED', exc, flush=True)
        elif text in CMDS:
            ok = press(vm, text)
            time.sleep(2)
            dump(vm, text.lower())
            if not ok:
                print('PRESS_FAILED', text, flush=True)
        elif text.startswith('RAW:'):
            hexcode = text[4:].strip().lower()
            try:
                int(hexcode, 16)
            except ValueError:
                print('BAD_RAW_CODE', hexcode, flush=True)
                return True
            ok = press(vm, 'RAW:' + hexcode, code=hexcode)
            time.sleep(2)
            dump(vm, 'raw' + hexcode)
            if not ok:
                print('PRESS_FAILED', hexcode, flush=True)
        elif text.startswith('SEQ:'):
            for key in text[4:].split(','):
                key = key.strip()
                if key in CMDS:
                    ok = press(vm, key)
                    time.sleep(2)
                    dump(vm, key.lower())
                    if not ok:
                        print('SEQ_STOPPED', key, flush=True)
                        break
        elif text == 'PROBE':
            cmd = ('P=$(pidof im.elf); echo "== product_column (7=FX30):"; '
                   '/simulation/menu-readmem /proc/$P/mem 0x47d20b0 4 appFw.so 2>&1; '
                   'echo "== mode/drive evidence:"; '
                   'grep -aE "MODE_PROBE|DRIVE|still|general|exposure" /tmp/im.log 2>/dev/null | tail -8; '
                   'echo "== key thread states:"; '
                   'for t in /proc/$P/task/*; do read N < $t/comm; read W < $t/wchan; echo "$N $W"; done 2>/dev/null | grep -aE "AppFw|IMD|Seq" | head -8')
            try:
                out, rc = vm.run(cmd, timeout=45)
                Path('/tmp/probe.txt').write_bytes(out if isinstance(out, bytes) else str(out).encode())
                print('PROBE rc', rc, '-> /root/probe.txt', flush=True)
            except Exception as exc:
                print('PROBE_TIMEOUT', exc, flush=True)
        elif rawtext.startswith('WILDCARD:') and os.environ.get('FX30_NAV_WILDCARD') == '1':
            fields = rawtext.split(':')
            if (len(fields) != 4 or fields[1] != run.name or
                    not re.fullmatch(r'[0-9a-f]{32}', fields[2]) or
                    fields[3] not in ('status', 'raw-on', 'raw-off')):
                return True
            token, action = fields[2:]
            request = '/tmp/fx30-wildcard.request'
            status = '/tmp/fx30-wildcard.status'
            command = (
                'test -f {status} && test ! -e {request} && '
                "printf '%s\\n' '{action}' > {request}.new && "
                'mv {request}.new {request} && '
                '( for x in 1 2 3 4 5; do '
                'if test ! -e {request}; then cat {status}; exit 0; fi; '
                'sleep 1; done; exit 1 )'
            ).format(status=status, request=request, action=action)
            # Keep the request and the completion marker in the same shell transaction.
            try:
                out, rc = vm.run(command, timeout=15)
                decoded = out.decode(errors='replace') if isinstance(out, bytes) else str(out)
                lines = [line for line in decoded.splitlines() if line.startswith(
                    ('Wildcard FX30: ', 'RAW menu (RAM): ', 'Color filter (RAM): '))]
                if rc or not lines:
                    lines = ['Wildcard request not acknowledged; check /tmp/fx30-wildcard.status.']
            except Exception as exc:
                lines = [f'Wildcard request failed: {exc}']
            reply = run / f'wildcard-{token}.txt'
            staged = reply.with_suffix('.tmp')
            staged.write_text('\n'.join(lines) + '\n', encoding='utf-8')
            staged.replace(reply)
        elif rawtext.startswith('SHX:'):
            try:
                cmd = bytes.fromhex(rawtext[4:].strip()).decode()
            except Exception as exc:
                print('SHX_BAD_HEX', exc, flush=True)
                return True
            print('SHX_EXEC len', len(cmd), flush=True)
            try:
                out, rc = vm.run(cmd, timeout=300)
                n = len(list(Path('/tmp').glob('sh-out-*.txt')))
                data = out if isinstance(out, bytes) else str(out).encode()
                (Path('/tmp') / ('sh-out-%02d.txt' % n)).write_bytes(data)
                Path('/tmp/sh-out.txt').write_bytes(data)
                print('SHX_DONE rc', rc, flush=True)
            except Exception as exc:
                print('SHX_TIMEOUT', exc, flush=True)
        else:
            print('UNKNOWN_CMD', text, flush=True)
        return True

    initrd = Path(os.environ.get('FX30_NAV_INITRD', KIT / 'ui.cpio'))
    monitor_help_pending = os.environ.get('FX30_NAV_MONITOR_HELP') == '1'
    with ExitStack() as stack:
        if web_port:
            from web_console import WebConsole
            web = stack.enter_context(WebConsole(int(web_port), run, {
                'MENU', 'FN', 'EXPOSURE_MODE', 'DELETE', 'ENTER', 'UP', 'DOWN', 'LEFT', 'RIGHT',
            }))
        vm = stack.enter_context(Guest(run, initrd, smp=1, display='none', extra_cmdline=EXTRA))
        if web and os.environ.get('FX30_WEB_OPEN') == '1':
            web.open_windows_browser()
        restored = os.environ.get('FX30_NAV_RESTORE')
        if restored:
            from ramfx_checkpoint import restore
            restore(vm, Path(restored))
            _, rc = vm.run('stty -echo 2>/dev/null || true', timeout=15)
            if rc:
                raise RuntimeError('Restored guest shell failed')
        else:
            vm.wait_ready(240)
            if web:
                vm.run('stty -echo 2>/dev/null || true', timeout=15)
        telemetry(vm, 'ready')
        if not restored:
            print('READY, settling %ds' % settle, flush=True)
            time.sleep(settle)
        dump(vm, 'initial')
        bootseq = Path(os.environ.get('FX30_NAV_BOOTSEQ', '/nonexistent-no-bootseq-default'))
        crashed = guest_in_exception_monitor(vm.console)
        if not restored and bootseq.exists() and not crashed:
            keys = [k.strip().upper() for k in bootseq.read_text().replace('\n', ',').split(',') if k.strip()]
            print('BOOTSEQ replay:', keys, flush=True)
            for key in keys:
                if key in CMDS:
                    ok = press(vm, key)
                    time.sleep(2)
                    dump(vm, 'boot-' + key.lower())
                    if not ok:
                        print('BOOTSEQ_STOPPED', key, flush=True)
                        break
            else:
                print('BOOTSEQ done', flush=True)
        crashed = crashed or guest_in_exception_monitor(vm.console)
        if crashed:
            telemetry(vm, 'guest-exception')
            print('GUEST_EXCEPTION: boot failed; preserving VM (DUMP or QUIT only)', flush=True)
        else:
            print('NAVLOOP_START', flush=True)
        if web:
            web.phase = 'exception' if crashed else 'ready'
        next_touch_probe = 0
        touch_was_ready = False
        touch_probe_failures = 0
        touch_active = False
        next_frame = 0
        while True:
            if web and vm.proc.poll() is not None:
                raise RuntimeError(f'QEMU exited with status {vm.proc.returncode}; see {vm.console}')
            if not crashed and guest_in_exception_monitor(vm.console):
                crashed = True
                if web:
                    web.phase = 'exception'
                telemetry(vm, 'guest-exception')
                print('GUEST_EXCEPTION: preserving VM (DUMP or QUIT only)', flush=True)
            if crashed and monitor_help_pending and send_monitor_help(vm):
                monitor_help_pending = False
            telemetry(vm, 'tick')
            if display_debug and not crashed:
                try:
                    display_debug.poll(vm)
                except Exception as exc:
                    display_debug.next_poll = time.monotonic() + 5
                    print('DISPLAY_DEBUG_ERROR', exc, flush=True)
            if web and time.monotonic() >= next_frame:
                web.capture(vm)
                next_frame = time.monotonic() + 0.12
            if web and not crashed:
                if (time.monotonic() >= next_touch_probe and not touch_active and
                        web.touch_pending.empty()):
                    was_ready = web.touch_ready
                    try:
                        _, rc = vm.run('test -f /tmp/fx30-touch.ready', timeout=4)
                        # A marker survives a stalled UI. The widget loop must consume
                        # a no-op request before the console accepts another gesture.
                        web.touch_ready = rc == 0 and send_touch(vm, 'ping', 0, 0)
                        if web.touch_ready:
                            if not was_ready:
                                print('TOUCH_READY', flush=True)
                                web.touch_result = ''
                            touch_was_ready = True
                            touch_probe_failures = 0
                    except (OSError, RuntimeError, TimeoutError) as exc:
                        web.touch_ready = False
                        print('TOUCH_PROBE_FAILED', exc, flush=True)
                    if not web.touch_ready and touch_was_ready:
                        if was_ready:
                            web.touch_result = '相机界面未响应触控，正在重新检测'
                        touch_probe_failures += 1
                        if touch_probe_failures == 3:
                            web.touch_result = '相机界面持续未响应，正在保存等待栈'
                            capture_ui_stall(vm, run)
                    probe_delay = 10 if web.touch_ready or touch_probe_failures >= 3 else 2
                    next_touch_probe = time.monotonic() + probe_delay
                try:
                    touch = web.touch_pending.get_nowait()
                except Empty:
                    pass
                else:
                    ok = send_touch(vm, *touch)
                    if ok:
                        if touch[0] == 'down':
                            touch_active = True
                        elif touch[0] in ('up', 'cancel'):
                            touch_active = False
                        web.touch_active = touch_active
                    if not ok:
                        # A failed terminal is ambiguous over the serial transport. Make one
                        # semantic recovery attempt, then clear host state; the guest timeout is
                        # the final backstop. Do not keep replaying the gesture blindly.
                        if touch_active or touch[0] in ('up', 'cancel'):
                            recovered = send_touch(vm, 'cancel', touch[1], touch[2])
                            print('TOUCH_CANCEL_RECOVERY', 'ok' if recovered else 'failed', flush=True)
                        touch_active = False
                        web.touch_active = False
                        web.touch_ready = False
                        next_touch_probe = time.monotonic() + 2
                        web.touch_result = '相机界面未响应触控，手势已清空'
                        while True:
                            try:
                                web.touch_pending.get_nowait()
                            except Empty:
                                break
                    elif touch[0] in ('up', 'cancel'):
                        web.touch_result = f'触控已发送 ({touch[1]}, {touch[2]})'
                    next_frame = 0
                try:
                    key = web.pending.get_nowait()
                except Empty:
                    pass
                else:
                    ok = press(vm, key, interactive=True)
                    next_frame = 0
                    web.result = f'{key} · 已注入' if ok else f'{key} · 注入失败'
            jobs = sorted(QDIR.iterdir()) if QDIR.exists() else []
            for job in jobs:
                try:
                    text = job.read_text()
                except Exception:
                    text = ''
                try:
                    job.unlink()
                except Exception:
                    pass
                if crashed and text.strip().upper() not in ('DUMP', 'QUIT'):
                    continue
                if not handle(vm, text):
                    print('NAVLOOP_END quit', flush=True)
                    return
            time.sleep(0.03 if web and web.touch_ready else 0.4)


if __name__ == '__main__':
    main()
