"""Windows FFmpeg capture: clean one-second segments plus independent RGB preview."""
import argparse
from collections import deque
import json
from pathlib import Path
import queue
import re
import shutil
import subprocess
import threading
import time
from PIL import Image
from monitor_preview import load_lut, render
import local_paths


def temperature(line):
    m = re.search(r'\bTHERMAL_V1 zone=(\d{1,2}) mc=(-?\d{1,6})(?=\s|$)', line)
    if m:
        zone, mc = map(int, m.groups())
        if zone < 64 and -40000 <= mc <= 150000:
            return f'Z{zone} {mc/1000:.1f} C'
    if 'THERMAL_CP_V1 ' in line:
        readings = re.findall(r'\b(cmos|body|batt)_mc=(-?\d{1,6})(?=\s|$)', line)
        values = [f'{tag} {int(n)/1000:.1f} C' for tag,n in readings if -40000 < int(n) <= 150000]
        if values:
            return 'CP candidate: ' + ' / '.join(values)


class ThermalLog:
    def __init__(self, path):
        self.path = path
        self.offset = path.stat().st_size  # Ignore historical samples on startup.
        self.value = None
        self.sample = 0

    def read(self, now):
        try:
            size = self.path.stat().st_size
            if size < self.offset or size-self.offset > 65536:
                self.offset, self.value = size, None
            with self.path.open('rb') as stream:
                stream.seek(self.offset)
                for line in stream.read(65536).splitlines(keepends=True):
                    if not line.endswith(b'\n'):
                        break
                    self.offset += len(line)
                    text = line.decode(errors='replace')
                    if 'THERMAL_V1 ' in text or 'THERMAL_CP_V1 ' in text:
                        self.sample, self.value = now, temperature(text)
        except OSError:
            self.value = None
        return self.value if 0 <= now-self.sample < 10 else None


class Photos:
    def __init__(self, seconds=2, limit=64 << 20):
        self.seconds = seconds
        self.limit = limit
        self.cancel()

    def cancel(self):
        self.frames = deque()
        self.start = self.last = None
        self.used = 0

    def arm(self, now):
        self.cancel()
        self.start = self.last = now

    def expire(self, now):
        if self.start is None or now < self.last or now - self.start >= 30:
            self.cancel()
            return
        self.last = now
        while self.frames and now - self.frames[0][0] > self.seconds:
            _, old = self.frames.popleft()
            self.used -= old.width * old.height * 3

    def push(self, now, frame):
        self.expire(now)
        if self.start is None:
            return
        size = frame.width * frame.height * 3
        if size > self.limit or frame.mode != 'RGB':
            self.cancel()
            return
        while self.used + size > self.limit:
            _, old = self.frames.popleft()
            self.used -= old.width * old.height * 3
        self.frames.append((now, frame.copy()))
        self.used += size

    def commit(self, now):
        self.expire(now)
        result = list(self.frames)
        self.cancel()
        return result


def prune(folder, seconds, limit=256 << 20):
    # One-second GOPs. The newest file may still be open: never unlink it.
    parts = sorted(folder.glob('[0-9]*.ts'))
    total = sum(p.stat().st_size for p in parts)
    for i, path in enumerate(parts[:-1]):
        if len(parts)-i <= seconds+1 and total <= limit:
            break
        total -= path.stat().st_size
        path.unlink()
    if total > limit:
        raise BufferError('Current segment exceeds preroll budget')


def command(args, spool):
    cmd = ['ffmpeg','-hide_banner','-loglevel','warning','-n']
    if args.file:
        cmd += ['-re','-threads:v','2','-i',str(args.file.resolve())]
    else:
        source = 'video=' + args.device
        if args.audio:
            source += ':audio=' + args.audio
        cmd += ['-f','dshow','-threads:v','2','-i',source]
    return cmd + [
        '-map','0:v:0','-map','0:a:0' if args.audio else '0:a:0?',
        '-fps_mode','passthrough','-enc_time_base:v','1:90000','-c:v','libx264','-preset','veryfast','-tune','zerolatency','-crf','18','-pix_fmt','yuv420p',
        '-force_key_frames','expr:gte(t,n_forced*1)','-flags','+cgop','-bf','0',
        '-c:a','aac','-f','segment','-segment_time','1','-segment_format','mpegts','-segment_format_options','mpegts_copyts=1:mpegts_flags=+initial_discontinuity',
        str(spool/'%08d.ts'),
        '-map','0:v:0','-vf','fps=8,scale=768:-2','-c:v','ppm','-threads:v','1','-f','image2pipe','pipe:1']


def frames(pipe):
    while magic := pipe.readline():
        if magic != b'P6\n':
            raise ValueError('Invalid preview stream')
        w,h = map(int, pipe.readline().split())
        if w != 768 or not 0 < h <= 4096 or pipe.readline() != b'255\n':
            raise ValueError('Unexpected preview dimensions or depth')
        yield Image.frombytes('RGB',(w,h),pipe.read(w*h*3))


def finish(spool, output):
    parts = sorted(spool.glob('[0-9]*.ts'))
    if not parts:
        raise RuntimeError('No video segments')
    # TS segments retain the same clock, including AAC across GOP boundaries.
    with subprocess.Popen(['ffmpeg','-v','error','-xerror','-n','-f','mpegts','-i','pipe:0',
                           '-map','0','-c','copy','-bsf:a','aac_adtstoasc',str(output)],
                          stdin=subprocess.PIPE) as mux:
        for part in parts:
            with part.open('rb') as stream:
                shutil.copyfileobj(stream, mux.stdin)
    if mux.returncode:
        raise RuntimeError('Remux failed; original segments retained')


class Session:
    def __init__(self, args):
        self.args = args
        self.record = args.record
        self.lock = threading.Lock()
        self.latest = queue.Queue(maxsize=1)
        self.stop = threading.Event()
        self.error = None
        self.folder = local_paths.experiment_dir('precapture', args.topic)

    def photo_folder(self):
        return local_paths.allocate_run(self.folder / 'photos')

    def receive(self, proc):
        try:
            for image in frames(proc.stdout):
                with self.lock:
                    if not self.record:
                        prune(self.spool,self.args.seconds)
                if shutil.disk_usage(self.folder).free < 512 << 20:
                    raise OSError('Less than 512 MiB free; stopping')
                if not self.latest.full():
                    self.latest.put_nowait((time.monotonic(),image))
        except Exception as exc:
            self.error = exc
            self.stop.set()

    def run(self):
        # Reserve a scratch run separately. Never auto-delete the only copy
        # of recorded footage if recovery itself fails (e.g. file locked).
        self.spool = local_paths.allocate_run(local_paths.checked('temp', 'tests', 'precapture', 'usb_capture'))
        try:
            self.capture()
        except BaseException:
            if any(self.spool.iterdir()):
                dest = self.folder / 'recovery'
                if dest.exists() or local_paths.is_link(dest):
                    raise FileExistsError(f'Recovery occupied; segments remain in {self.spool}')
                self.spool.rename(dest)
                print(f'Capture interrupted; segments preserved in {dest}')
            else:
                self.spool.rmdir()
            raise
        for part in self.spool.glob('[0-9]*.ts'):
            part.unlink()
        self.spool.rmdir()

    def capture(self):
        with subprocess.Popen(command(self.args,self.spool),stdin=subprocess.PIPE,
                              stdout=subprocess.PIPE) as proc:
            reader = threading.Thread(target=self.receive,args=(proc,))
            reader.start()
            try:
                if self.args.headless:
                    while proc.poll() is None and not self.stop.wait(.1):
                        pass
                else:
                    monitor(self,proc)
            except KeyboardInterrupt:
                self.stop.set()
            finally:
                if proc.poll() is None:
                    try:
                        proc.stdin.write(b'q\n'); proc.stdin.flush()
                    except BrokenPipeError:
                        pass
                    try:
                        proc.wait(timeout=10)
                    except subprocess.TimeoutExpired:
                        proc.kill(); proc.wait()
                reader.join()
        if self.error or proc.returncode:
            raise RuntimeError(f'Capture stopped ({proc.returncode})') from self.error
        if self.record:
            finish(self.spool, self.folder/'recording.mkv')


def monitor(session,proc):
    import tkinter as tk
    from PIL import ImageTk
    args = session.args
    thermal = ThermalLog(args.log) if args.log else None
    lut = load_lut(json.loads(args.lut.read_text(encoding='utf8'))) if args.lut else None
    photos = Photos(args.seconds)
    root = tk.Tk()
    root.title('Pilot | USB monitor')
    view = tk.Label(root, text='Waiting for video...'); view.pack()
    status = tk.Label(root); status.pack()
    result = tk.Label(root); result.pack()

    def save():
        batch = photos.commit(time.monotonic())
        if not batch:
            result.config(text='No armed frames'); return
        try:
            folder = session.photo_folder()
            for i,(stamp,frame) in enumerate(batch):
                frame.save(folder/f'frame_{i:03}_{int(1000*(stamp-batch[0][0]))}ms.png')
            result.config(text=f'{len(batch)} frames: {folder.name}')
        except OSError as exc:
            result.config(text=f'Incomplete photo set: {exc}')

    def record():
        photos.cancel()
        with session.lock:
            session.record = True

    def arm():
        if not session.record:
            photos.arm(time.monotonic())

    for text,action in [('Half press',arm),('Save photos',save),('Cancel photos',photos.cancel),
                        ('Record + preroll',record),('Stop and exit',session.stop.set)]:
        tk.Button(root,text=text,command=action).pack(side='left',expand=True,fill='x')
    root.protocol('WM_DELETE_WINDOW',session.stop.set)
    last = time.monotonic()
    try:
        while not session.stop.is_set() and proc.poll() is None:
            root.update()
            if session.stop.is_set():
                break
            try:
                stamp,image = session.latest.get(timeout=.03)
            except queue.Empty:
                if time.monotonic()-last > 5:
                    photos.cancel()
                    status.config(text='No recent preview - check source')
                continue
            if time.monotonic()-stamp > 2:
                photos.cancel()
                continue
            if stamp-last > 2:
                photos.cancel()
            last = stamp
            photos.push(stamp,image)
            sheet = render(image,args.primary,args.secondary,lut=lut)
            sheet.thumbnail((min(root.winfo_screenwidth()-40,1280),root.winfo_screenheight()-200))
            view.image = ImageTk.PhotoImage(sheet)
            view.config(image=view.image)
            temp = thermal.read(stamp) if thermal else None
            state = 'REC' if session.record else f'Buffering ~{args.seconds}s'
            status.config(text=f'{state} | Photos: {len(photos.frames)} | {temp or "No recent temperature"}')
    finally:
        photos.cancel()
        root.destroy()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    src = parser.add_mutually_exclusive_group(required=True)
    src.add_argument('--device', help='Exact DirectShow video device name')
    src.add_argument('--file',type=Path,help='Replay a local clip at normal speed')
    parser.add_argument('--audio',help='Exact DirectShow audio device name')
    parser.add_argument('--seconds',type=int,choices=range(1,11),default=3)
    parser.add_argument('--record',action='store_true',help='Record immediately')
    parser.add_argument('--headless',action='store_true')
    parser.add_argument('--primary',default='16:9'); parser.add_argument('--secondary',default='9:16')
    parser.add_argument('--log',type=Path); parser.add_argument('--lut',type=Path)
    parser.add_argument('topic', nargs='?', type=local_paths.component, default='usb_capture',
                        help='snake_case topic under precapture/results (not a path)')
    args = parser.parse_args()
    if args.audio and not args.device:
        parser.error('--audio requires --device')
    if args.headless and not args.record:
        parser.error('--headless requires --record')
    session = Session(args)
    print(f'Session: {session.folder}')
    session.run()


if __name__ == '__main__':
    main()
