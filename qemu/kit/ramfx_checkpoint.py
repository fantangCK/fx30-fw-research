"""RAMFX full-machine checkpoints, stored beside the run that produced them."""
import hashlib
import json
import os
import socket
import shutil
import tempfile
from pathlib import Path
import time

from fx30_qemu import QEMU


def identity(vm):
    def digest(path):
        with path.open('rb') as stream:
            return hashlib.file_digest(stream, 'sha256').hexdigest()
    return {name: digest(path) for name, path in (
        ('qemu', QEMU), ('initrd', vm.rootfs), ('kernel', vm.kernel), ('dtb', vm.dtb)
    )}


def wait_transfer(vm):
    while True:
        reply = vm.qmp('query-migrate')
        status = reply.get('status')
        if status == 'completed':
            return
        if status in ('failed', 'cancelled'):
            raise RuntimeError(reply)
        time.sleep(0.25)


def sony_timers(vm, saved=None):
    # The local sony-hwtimer device has no VMStateDescription. Capture its
    # four register banks with the vCPUs stopped, using the board timer ABI.
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(5)
        sock.connect(str(vm.qtest_path))
        with sock.makefile('rwb', buffering=0) as port:
            def request(command):
                port.write((command + '\n').encode())
                reply = port.readline().split()
                if not reply or reply[0] != b'OK':
                    raise RuntimeError(f'qtest {command}: {reply!r}')
                return int(reply[1], 0) if len(reply) == 2 else None
            registers = []
            for i in range(4):
                base = 0xf1042000 + i * 0x1000
                if saved is None:
                    registers.append([request(f'readl {base + off:#x}') for off in (0, 8, 12)])
                else:
                    control, compare, count = saved[i]
                    for offset, value in ((8, compare), (16, count), (0, control)):
                        request(f'writel {base + offset:#x} {value:#x}')
            return registers


def save(vm):
    folder = vm.dir / 'checkpoint'
    if folder.exists():
        raise FileExistsError(folder)
    stage = Path(tempfile.mkdtemp(prefix='.checkpoint-', dir=vm.dir))
    started = False
    try:
        (stage / 'identity.json').write_text(json.dumps(identity(vm)))
        (stage / 'initrd.path').write_text(str(vm.rootfs) + '\n')
        vm.qmp('stop')
        try:
            (stage / 'sony-timers.json').write_text(json.dumps(sony_timers(vm)))
            vm.qmp('migrate', {'uri': 'file:' + str(stage / 'state.bin')})
            started = True
            wait_transfer(vm)
        finally:
            if started and vm.qmp('query-migrate').get('status') not in ('completed', 'failed', 'cancelled'):
                vm.qmp('migrate_cancel')
            vm.qmp('cont')
        os.rename(stage, folder)
        print('RAMFX_SAVED', folder, flush=True)
    except Exception:
        shutil.rmtree(stage)
        raise


def restore(vm, folder):
    if json.loads((folder / 'identity.json').read_text()) != identity(vm):
        raise ValueError('Snapshot kernel, initrd, board or QEMU differs')
    timer_file = folder / 'sony-timers.json'
    if not timer_file.is_file():
        raise ValueError('Checkpoint lacks Sony timer state; save a new checkpoint from a cold boot')
    timers = json.loads(timer_file.read_text())
    if (not isinstance(timers, list) or len(timers) != 4 or
            any(not isinstance(bank, list) or len(bank) != 3 or
                any(type(v) is not int or not 0 <= v <= 0xffffffff for v in bank)
                for bank in timers)):
        raise ValueError('Invalid Sony timer register state')
    vm.qmp('migrate-incoming', {'uri': 'file:' + str(folder / 'state.bin')})
    wait_transfer(vm)
    sony_timers(vm, timers)
    if not vm.qmp('query-status')['running']:
        vm.qmp('cont')
    print('RAMFX_RESTORED', folder, flush=True)
