"""Color only interactive menu text, after translation."""
import os
import re
import sys


def _supports_color():
    if 'NO_COLOR' in os.environ or os.getenv('TERM') == 'dumb' or not sys.stdout.isatty():
        return False
    if os.name != 'nt':
        return True

    import ctypes
    import msvcrt
    try:
        handle = ctypes.c_void_p(msvcrt.get_osfhandle(sys.stdout.fileno()))
        mode = ctypes.c_ulong()
        console = ctypes.windll.kernel32
        if not console.GetConsoleMode(handle, ctypes.byref(mode)):
            return False
        vt = 0x0004  # ENABLE_VIRTUAL_TERMINAL_PROCESSING
        return bool(mode.value & vt or console.SetConsoleMode(handle, mode.value | vt))
    except (OSError, ValueError, AttributeError):
        return False


def _paint(text, code):
    return f'\033[{code}m{text}\033[0m' if _supports_color() else text


def title(text):
    return _paint(text, '1;36')


def warning(text):
    return _paint(text, '1;33')


def option(text):
    return re.sub(r'^ *\d+\.', lambda m: _paint(m[0], '1;32'), text)
