#!/usr/bin/env python3
"""FX30 keypad: type keys here, they queue into the camera navigator.

Arrow keys = direction pad, Enter = ENTER, m = MENU, f = FN,
h = shutter half, s = shutter full, t = delete/trash, d = dump screen, q = quit keypad.
Keys queue up in /tmp/navq/ and execute in order - type ahead freely.
"""
import os
import select
import sys
import tempfile
import time
import tty
import termios

QDIR = '/tmp/navq'
ARROWS = {'\x1b[A': 'UP', '\x1b[B': 'DOWN', '\x1b[C': 'RIGHT', '\x1b[D': 'LEFT'}
KEYS = {'\r': 'ENTER', '\n': 'ENTER', 'm': 'MENU', 'M': 'MENU',
        'f': 'FN', 'F': 'FN', 'h': 'SHUTTER_HALF', 'H': 'SHUTTER_HALF',
        't': 'DELETE', 'T': 'DELETE',
        's': 'SHUTTER', 'S': 'SHUTTER', 'd': 'DUMP', 'D': 'DUMP', 'p': 'PROBE', 'P': 'PROBE', 'v': 'EXPOSURE_MODE', 'V': 'EXPOSURE_MODE',
        'w': 'UP', 'a': 'LEFT', 'x': 'DOWN', 'e': 'RIGHT',
        '1': 'RAW:1a5', '2': 'RAW:1f4', '3': 'RAW:3e8', '4': 'RAW:1a7', '5': 'RAW:1a9',
        '6': 'RAW:1b2', '7': 'RAW:7092', '8': 'RAW:7098', '9': 'RAW:70a1'}


def send(cmd):
    os.makedirs(QDIR, exist_ok=True)
    name = os.path.join(QDIR, '%020d' % (time.time_ns(),))
    fd, pending = tempfile.mkstemp(prefix='.', dir=QDIR)
    try:
        with os.fdopen(fd, 'w') as f:
            f.write(cmd)
        os.replace(pending, name)
    finally:
        if os.path.exists(pending):
            os.unlink(pending)


def main():
    print('FX30 keypad (queue): arrows/enter/m/f/h/s/t/d, q quits keypad', flush=True)
    fd = sys.stdin.fileno()
    old = termios.tcgetattr(fd)
    try:
        tty.setraw(fd)
        while True:
            ch = os.read(fd, 1).decode('ascii', errors='replace')
            if ch in ('', 'q', 'Q', '\x03', '\x04'):
                break
            if ch == '\x1b':
                if not select.select([fd], [], [], 0.05)[0]:
                    continue
                prefix = os.read(fd, 1)
                if prefix not in (b'[', b'O'):
                    if prefix in (b'q', b'Q', b'\x03', b'\x04'):
                        break
                    continue
                if not select.select([fd], [], [], 0.05)[0]:
                    continue
                seq = '\x1b[' + os.read(fd, 1).decode('ascii', errors='replace')
                cmd = ARROWS.get(seq)
                if cmd:
                    send(cmd)
                    print(cmd, flush=True)
                continue
            cmd = KEYS.get(ch)
            if cmd:
                send(cmd)
                print(cmd, flush=True)
    finally:
        termios.tcsetattr(fd, termios.TCSADRAIN, old)
    print('keypad closed', flush=True)


if __name__ == '__main__':
    main()
