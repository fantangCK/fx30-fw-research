"""Linux/WSL offline USB checks. No SDB, camera, mounted volumes or deployment."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess

if __package__:
    from . import local_paths
else:
    import local_paths


PILOT = Path(__file__).resolve().parents[1]
TESTS = ('usbssd', 'usb_lan_menu', 'usb_lan_session', 'usbssd_port_cache', 'usbssd_exfat',
         'usb_port_trace', 'usbssd_daemon')
# Exact device capture, including the Pilot-extended appFw. Not a stock baseline.
IMAGES = {
    'PILOT_TEST_USB_APPFW': ('appFw.so', '7bc8582f98c06554c2e8a84e59a60c61f4bd6501b03c099bc4355d34b02f6ce5'),
    'PILOT_TEST_USBBUSPOWER': ('libUsbBusPower.so', 'c606880c92ecf6028c436233b50e0b08791ff8cf0d9dbae748359b38013f5748'),
    'PILOT_TEST_USBCONTROL': ('libUsbControl.so', '2bf51f28fd5066e56afc8bbb02ddbaa96b36f57ff2a823cecf9f901781754ed9'),
    'PILOT_TEST_MWF': ('libMWF.so', '5b95e59183d2eb9939533915c3b315297520b12c2797b356c7db79c4ae407d1b'),
    'PILOT_TEST_USB_HOST_STORAGE': ('libInfraUsbHostStorage.so', '58675a70aeed2d271badfd5f617fa3dcac8d5f2be407fb6b39a5d9c9e622781a'),
}


def environment(snapshot):
    env = os.environ.copy()
    for key in IMAGES:
        env.pop(key, None)
    if snapshot:
        base = ('firmware', 'device', 'fx30_601', 'files')
        # Verify the device utilities as offline evidence only; never execute them.
        for parts, expected in (
            (('bin', 'busybox'), 'c3297a7086efe9a001c39fa98d74d125992cf3225cf353ab6ff2238d827c7799'),
            (('usr', 'bin', 'usb_insmod.sh'), '5e885d964a9ab9c9e18c23453af42f7ff7da57d0aa446c1812b385206f3d8f7a'),
        ):
            path = local_paths.checked(*base, *parts[:-1]) / parts[-1]
            if (local_paths.is_link(path) or not path.is_file() or
                    hashlib.sha256(path.read_bytes()).hexdigest() != expected):
                raise ValueError(f'Unexpected FX30 6.01 utility: {path.name}')
        folder = local_paths.checked(*base, 'usr', 'lib')
        for key, (name, expected) in IMAGES.items():
            path = folder / name
            if local_paths.is_link(path) or not path.is_file():
                raise ValueError(f'Missing or linked snapshot file: {path}')
            digest = hashlib.sha256()
            with path.open('rb') as stream:
                for block in iter(lambda: stream.read(1 << 20), b''):
                    digest.update(block)
            if digest.hexdigest() != expected:
                raise ValueError(f'Unexpected FX30 6.01 image: {name}')
            env[key] = str(path)
    return env


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--snapshot', action='store_true', help='also require the private FX30 6.01 capture')
    args = cli.parse_args()
    try:
        env = environment(args.snapshot)
    except (OSError, ValueError) as error:
        cli.error(str(error))
    with local_paths.temporary_dir('usbssd', 'offline') as tmp:
        env.update(TMPDIR=str(tmp), ASAN_OPTIONS='detect_leaks=1', UBSAN_OPTIONS='halt_on_error=1')
        for name in TESTS:
            binary = tmp / name
            subprocess.run(['cc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DPILOT_MODEL_FX30',
                            '-Iupstream/patch', '-Iupstream/modules/menu_ui', '-fsanitize=address,undefined',
                            '-fno-omit-frame-pointer', '-no-pie', '-pthread', '-rdynamic',
                            f'modules/tests/test_{name}.c', '-ldl', '-lm', '-o', binary],
                           cwd=PILOT, env=env, check=True)
            subprocess.run([binary], cwd=tmp, env=env, check=True)


if __name__ == '__main__':
    main()
