"""Local browser console for the FX30 navigation driver."""

import json
import os
import re
import subprocess
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from queue import Full, Queue
from threading import Thread
from time import monotonic
from urllib.parse import urlsplit

from ppm2png import ppm_to_png_bytes


# The raw console file remains available for diagnostics. The workbench tail
# omits serial transport framing and the idle input-observer message stream.
IDLE_INPUT_TRACE = re.compile(
    r"^OBS SND_MSG_(?:OTHER|PAYLOAD) tid=\d+ dest=0x5503e0 code=0x15\b"
)
TRANSACTION_MARKER = re.compile(r"FX30_DONE_[0-9a-f]{16}:(?:\d+|\$rc)$")


def display_serial_tail(raw):
    visible = []
    echo_lines = []
    for line in raw.decode(errors='replace').splitlines():
        line = line.strip()
        if not line or IDLE_INPUT_TRACE.match(line):
            continue
        if line.startswith('/ #'):
            echo_lines = []
            if line != '/ #':
                echo_lines.append(line)
            continue
        if TRANSACTION_MARKER.search(line):
            if line.endswith(':$rc'):
                echo_lines = []
            elif echo_lines:
                visible.extend(echo_lines)
                echo_lines = []
            continue
        if echo_lines and not line.startswith(('OBS ', 'FX30_', 'Exception>')):
            echo_lines.append(line)
        else:
            visible.append(line)
    return visible[-70:]


class WebConsole:
    def __init__(self, port, run, keys):
        self.run = run
        self.keys = keys
        self.pending = Queue(maxsize=1)
        self.touch_pending = Queue(maxsize=32)
        self.touch_ready = False
        self.touch_active = False
        self.touch_result = ''
        self.phase = 'booting'
        self.result = ''
        self.frame = (0, b'')
        self.previous_ppm = b''
        self.last_frame_request = float('-inf')
        self.html = Path(__file__).with_name('astra_web_ui.html').read_bytes()
        self.server = ThreadingHTTPServer(('127.0.0.1', port), self.handler())

    def __enter__(self):
        self.thread = Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        print(f'FX30_WEB_READY http://127.0.0.1:{self.server.server_port}/', flush=True)
        return self

    def __exit__(self, *exc):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()

    def open_windows_browser(self):
        url = f'http://127.0.0.1:{self.server.server_port}/'
        try:
            subprocess.Popen(['cmd.exe', '/c', 'start', '', url],
                             stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except OSError as exc:
            print('WEB_BROWSER_FAILED', exc, flush=True)

    def publish(self, ppm):
        data = ppm.read_bytes()
        if data == self.previous_ppm:
            return
        png, _, _ = ppm_to_png_bytes(data)
        self.frame = (self.frame[0] + 1, png)
        self.previous_ppm = data

    def put_touch(self, event):
        """Enqueue a touch event, coalescing moves and prioritizing release.

        HTTP handler threads are producers and navdriver is the only consumer.
        A terminal event must not be trapped behind stale drag samples.
        """
        queue = self.touch_pending
        phase = event[0]
        with queue.mutex:
            if phase in ('up', 'cancel'):
                kept = [item for item in queue.queue if item[0] != 'move']
                dropped = len(queue.queue) - len(kept)
                queue.queue.clear()
                queue.queue.extend(kept)
                queue.unfinished_tasks = max(0, queue.unfinished_tasks - dropped)
            if len(queue.queue) >= queue.maxsize:
                if phase not in ('up', 'cancel'):
                    raise Full
                for item in list(queue.queue):
                    if item[0] == 'move':
                        queue.queue.remove(item)
                        queue.unfinished_tasks = max(0, queue.unfinished_tasks - 1)
                        break
                else:
                    raise Full
            if phase == 'move' and queue.queue and queue.queue[-1][0] == 'move':
                queue.queue[-1] = event
            else:
                queue.queue.append(event)
                queue.unfinished_tasks += 1
            queue.not_empty.notify()

    def capture(self, vm):
        if monotonic() - self.last_frame_request > 3:
            return
        ppm = self.run / '.web-frame.ppm'
        try:
            vm.screendump(ppm)
            self.publish(ppm)
        except (OSError, RuntimeError, ValueError, AssertionError) as exc:
            print('WEB_FRAME_FAILED', exc, flush=True)

    def state(self):
        try:
            with (self.run / 'console.log').open('rb') as stream:
                start = max(0, stream.seek(0, 2) - 131_072)
                stream.seek(start)
                if start:
                    stream.readline()
                logs = display_serial_tail(stream.read(131_072))
        except FileNotFoundError:
            logs = []
        return {'phase': self.phase, 'result': self.result, 'logs': logs,
                'pilot_menu': os.environ.get('FX30_WEB_PILOT') == '1',
                'menu_swipe': os.environ.get('FX30_MENU_SWIPE', os.environ.get('FX30_RAMFX_MENU_SWIPE')) == '1',
                'touch_ready': self.touch_ready, 'touch_active': self.touch_active,
                'touch_result': self.touch_result}

    def handler(self):
        console = self

        class Handler(BaseHTTPRequestHandler):
            def setup(self):
                self.request.settimeout(5)
                super().setup()

            def log_message(self, *_):
                pass

            def respond(self, status, body=b'', content_type=None, headers=()):
                self.send_response(status)
                self.send_header('Cache-Control', 'no-store')
                self.send_header('X-Content-Type-Options', 'nosniff')
                self.send_header('Content-Length', str(len(body)))
                if content_type:
                    self.send_header('Content-Type', content_type)
                for key, value in headers:
                    self.send_header(key, value)
                self.end_headers()
                if body:
                    self.wfile.write(body)

            def local_request(self):
                port = self.server.server_port
                host = self.headers.get('Host')
                return host in (f'127.0.0.1:{port}', f'localhost:{port}') and (
                    self.headers.get('Origin') in (None, f'http://{host}'))

            def do_GET(self):
                if not self.local_request():
                    self.respond(403)
                    return
                path = urlsplit(self.path).path
                if path == '/':
                    self.respond(200, console.html, 'text/html; charset=utf-8')
                elif path == '/api/state':
                    self.respond(200, json.dumps(console.state()).encode(), 'application/json')
                elif path in ('/api/frame.png', '/api/snapshot.png'):
                    console.last_frame_request = monotonic()
                    seq, png = console.frame
                    tag = f'"{seq}"'
                    if not png:
                        self.respond(204)
                    elif path == '/api/frame.png' and self.headers.get('If-None-Match') == tag:
                        self.respond(304)
                    else:
                        headers = [('ETag', tag)]
                        if path == '/api/snapshot.png':
                            headers.append(('Content-Disposition', 'attachment; filename="fx30.png"'))
                        self.respond(200, png, 'image/png', headers)
                else:
                    self.respond(404)

            def do_POST(self):
                if not self.local_request():
                    self.respond(403)
                    return
                if self.path not in ('/api/key', '/api/touch'):
                    self.respond(404)
                    return
                try:
                    length = int(self.headers.get('Content-Length', '0'))
                    if self.headers.get_content_type() != 'application/json' or not 0 < length <= 128:
                        raise ValueError
                    payload = json.loads(self.rfile.read(length))
                    if not isinstance(payload, dict):
                        raise ValueError
                    if self.path == '/api/key':
                        event = payload.get('key')
                        if not isinstance(event, str) or event not in console.keys:
                            raise ValueError
                        queue = console.pending
                    else:
                        phase, x, y = (payload.get(field) for field in ('phase', 'x', 'y'))
                        if phase not in ('down', 'move', 'up', 'cancel'):
                            raise ValueError
                        if type(x) is not int or type(y) is not int or not (0 <= x < 640 and 0 <= y < 480):
                            raise ValueError
                        event = (phase, x, y)
                        queue = console.touch_pending
                except (ValueError, UnicodeError):
                    self.respond(400)
                    return
                terminal_touch = self.path == '/api/touch' and event[0] in ('up', 'cancel')
                if console.phase != 'ready' or (
                        self.path == '/api/touch' and not console.touch_ready and not terminal_touch):
                    self.respond(409)
                    return
                try:
                    if self.path == '/api/touch':
                        console.put_touch(event)
                    else:
                        queue.put_nowait(event)
                except Full:
                    self.respond(429)
                else:
                    self.respond(202)

        return Handler
