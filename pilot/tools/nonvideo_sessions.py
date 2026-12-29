"""Host-only nonvideo state machines. Inputs are observations, never device addresses.

No camera commands or transport. Numerical thresholds here are fixture policy,
not camera limits. An adapter must supply its own validated units and bounds.
"""

from dataclasses import dataclass
from math import isfinite


@dataclass(frozen=True)
class Still:
    format: str = "JPEG"
    photo: bool = True
    idle: bool = True
    hot: bool = False
    space: bool = True
    burst: bool = False
    precapture: bool = False
    raw_transition: bool = False
    looks: bool = False

    def allowed(self):
        return (
            self.photo
            and self.idle
            and self.space
            and self.format in ("JPEG", "RAW+JPEG")
            and not (self.hot or self.burst or self.precapture or self.raw_transition)
        )


@dataclass
class Lut:
    output: int = 0
    display: int = 0

    def select(self, state, assigned, output, display, filters=("Off", "Off")):
        if not state.allowed() or state.looks or filters != ("Off", "Off"):
            return False
        if any(type(i) != int or (i and (not 1 <= i <= 4 or i not in assigned)) for i in (output, display)):
            return False
        self.output, self.display = output, display
        return True

    def observe(self, state, assigned, filters=("Off", "Off")):
        if not self.select(state, assigned, self.output, self.display, filters):
            self.output = self.display = 0


@dataclass
class Shutter:
    stage: str = "idle"
    seq: int = -1
    size: tuple = ()

    def event(self, state, key):
        if key == "cancel" or not state.allowed():
            self.stage, self.seq, self.size = "idle", -1, ()
            return False
        if (self.stage, key) in [("idle", "half"), ("half", "full")]:
            self.stage = key
            return True
        return False

    def accept(self, state, source, seq, size):
        if (
            not state.allowed()
            or self.stage != "full"
            or source != "main-jpeg"
            or seq < 0
            or (self.seq >= 0 and seq != self.seq + 1)
            or len(size) != 2
            or min(size) < 2
            or (self.size and self.size != size)
        ):
            self.event(state, "cancel")
            return False
        self.seq, self.size = seq, size
        return True


@dataclass
class Assist:
    lens: str = ""
    stamp: int = -1
    position: tuple = ()

    def update(self, lens, now, stamp, xy, slow, ttl=250):
        if (
            not slow
            or not lens
            or not 0 <= now - stamp <= ttl
            or stamp < 0
            or not xy
            or len(xy) != 2
            or not all(isfinite(v) and abs(v) <= 1 for v in xy)
        ):
            self.position = ()
            return None
        if self.lens != lens or not self.position:
            self.position = tuple(xy)
        elif stamp < self.stamp:
            return None
        elif stamp > self.stamp:
            self.position = tuple((3 * a + b) / 4 for a, b in zip(self.position, xy))
        self.lens, self.stamp = lens, stamp
        radius = max(map(abs, self.position))
        return self.position, "green" if radius < 0.5 else "yellow" if radius < 0.8 else "red"


class Recognition:
    def __init__(self, stock, available, selected, interval):
        self.stock = self.current = stock
        self.choices = [k for k in ("human", "animal", "bird") if k in available and k in selected]
        if not self.choices or interval <= 0:
            raise ValueError("empty or invalid recognition cycle")
        self.interval, self.last = interval, None

    def tick(self, now, *, photo, trigger, locked):
        if not photo or not trigger:
            self.current, self.last = self.stock, None
        elif not locked and (self.last is None or now - self.last >= self.interval):
            idx = self.choices.index(self.current) + 1 if self.current in self.choices else 0
            self.current, self.last = self.choices[idx % len(self.choices)], now
        return self.current


@dataclass(frozen=True)
class ShareRequest:
    uid: int
    receiver: str


class Share:
    """One-shot local intent. No discovery, credential storage or sending."""

    pending = None
    active = None

    def select(self, uid, receiver):
        self.cancel()
        if uid > 0 and receiver.strip():
            self.pending = ShareRequest(uid, receiver)
        return self.pending

    def confirm(self, request, uid, *, online, sdb, ftp, editing):
        if request is None or request is not self.pending:
            return False
        self.pending = None
        if not online or sdb or ftp or editing or uid != request.uid:
            return False
        self.active = request
        return True

    def observe(self, uid, online):
        cur = self.active or self.pending
        if cur and (not online or uid != cur.uid):
            self.cancel()

    def cancel(self):
        self.pending = self.active = None


def wb_result(stock, result, *, size, expected, elapsed, deadline, bounds):
    """Validate a completed backend job; absent/late/failed results keep AWB."""
    if not result or len(result) != 2 or size != expected or not expected or not 0 <= elapsed <= deadline:
        return stock
    if not all(isfinite(v) and bounds[0] <= v <= bounds[1] for v in result):
        return stock
    return tuple(result)


def benchmark(fs, slot, confirmation, limit=4 << 20):
    """Injected filesystem protocol; no OS/device implementation. Never replace an existing file."""
    if (
        slot not in (1, 2)
        or confirmation != f"BENCH {slot}"
        or not 0 < limit <= 16 << 20
        or not fs.ready(slot, limit)
    ):
        return None
    handle = fs.create_exclusive(slot)
    if handle is None:
        return None
    try:
        block = bytes(65536)
        written = 0
        start = fs.clock()
        while written < limit:
            size = min(limit - written, len(block))
            if not fs.ready(slot, size) or fs.write(handle, block[:size]) != size:
                return None
            written += size
        if not fs.ready(slot, 0) or not fs.sync(handle):
            return None
        elapsed = fs.clock() - start
        return written / elapsed if elapsed > 0 else None
    finally:
        fs.remove_owned(handle)
