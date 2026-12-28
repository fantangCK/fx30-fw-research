"""Host buffers. The spool directory must be private to this capture."""
from collections import deque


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
