"""Local JPEG stacker and read-only Himpq/Pilot filter inspector. No camera I/O."""

import argparse
import json
import os
from dataclasses import dataclass
from pathlib import Path
import shutil

import numpy as np
from PIL import Image, ImageOps

SIZES = {"unit01": 8192, "unit0d": 28672, "gamma": 2304}
MODES = (
    "average",
    "max",
    "min",
    "multiply",
    "screen",
    "nd",
    "handheld",
    "trails",
    "ghost",
    "fusion",
    "live-comp",
)


def _read(root, name, cap):
    if not isinstance(name, str) or not name or len(name.encode()) >= 96 or any(c in name for c in ":\\\0"):
        raise ValueError("invalid filename")
    parts = name.split("/")
    if any(s in ("", ".", "..") or s.rstrip(" .") != s for s in parts):
        raise ValueError("invalid component")
    path = root.joinpath(*parts).resolve(strict=True)
    if not path.is_relative_to(root) or not path.is_file():
        raise ValueError("outside filter directory")
    with path.open("rb") as f:
        data = f.read(cap + 1)
    if len(data) > cap:
        raise ValueError("oversized file")
    return data


def _unique(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate JSON key")
    return result


class Filters:
    """Validate every blob before swapping the catalogue or either slot."""

    def __init__(self):
        self.names = {"Off": {}, "FL2": {}, "FL3": {}}
        self.slots = ("Off", "Off")

    def reload(self, directory, custom5=None, custom6=None):
        root = Path(directory).resolve(strict=True)
        doc = json.loads(_read(root, "filters.json", 4095).decode("utf-8-sig"), object_pairs_hook=_unique)
        if not isinstance(doc, dict):
            raise ValueError("expected object")
        rows = doc.get("filters", [])
        if not isinstance(rows, list):
            raise ValueError("expected filters[]")
        if not rows:
            rows = []
            for i in (5, 6):
                item = doc.get(f"custom{i}")
                if item is None:
                    continue
                if not isinstance(item, dict):
                    raise ValueError("invalid slot")
                rows.append({"name": f"Custom{i}", **item})
        if not 1 <= len(rows) <= 13:
            raise ValueError("1..13 custom presets plus Off/FL2/FL3")
        candidate = Filters().names
        for row in rows:
            if not isinstance(row, dict) or set(row) - {"name", *SIZES}:
                raise ValueError("unknown field")
            name = row.get("name")
            if (
                not isinstance(name, str)
                or not name.strip()
                or not name.isprintable()
                or len(name.encode()) >= 32
                or name in candidate
            ):
                raise ValueError("invalid or duplicate filter name")
            blobs = {k: _read(root, row[k], size) for k, size in SIZES.items() if k in row}
            if not blobs or any(len(v) != SIZES[k] for k, v in blobs.items()):
                raise ValueError("invalid LUT size")
            candidate[name] = blobs
        slots = tuple(old if new is None else new for old, new in zip(self.slots, (custom5, custom6)))
        if not all(name in candidate for name in slots):
            raise ValueError("unknown C5/C6 selection")
        self.names, self.slots = candidate, slots


@dataclass
class Counts:
    received: int = 0
    kept: int = 0
    dropped: int = 0
    written: int = 0

    def ready(self, expected):
        return (
            2 <= expected <= 128
            and self.received == self.kept == expected
            and not self.dropped
            and not self.written
        )


def registration(ref, img):
    """Integer translation only. Refuse textureless, ambiguous or large shifts."""

    def small(image):
        tmp = image.convert("L")
        tmp.thumbnail((768, 768))
        return np.asarray(tmp, dtype=np.float32)

    a, b = small(ref), small(img)
    if min(a.std(), b.std()) < 2:
        raise ValueError("insufficient texture for alignment")
    prod = np.fft.fft2(a - a.mean()) * np.conj(np.fft.fft2(b - b.mean()))
    corr = np.fft.ifft2(prod / np.maximum(abs(prod), 1e-8)).real
    y, x = np.unravel_index(corr.argmax(), a.shape)
    h, w = a.shape
    y = int(y if y <= h // 2 else y - h)
    x = int(x if x <= w // 2 else x - w)
    if (
        abs(x) > w // 8
        or abs(y) > h // 8
        or corr.max() < 0.10
        or corr.max() < 1.25 * np.partition(corr.ravel(), -2)[-2]
    ):
        raise ValueError("uncertain shift")
    return round(x * img.width / w), round(y * img.height / h)


def exposure_weight(rgb):
    return 1 + np.minimum(rgb, 255 - rgb).mean(axis=2, keepdims=True)


def merge(total, frame, mode, n, weight=None):
    """In-place RGB fusion, linear in frame count; no uint8 overflow."""
    if mode in ("max", "trails", "live-comp"):
        np.maximum(total, frame, out=total)
    elif mode == "min":
        np.minimum(total, frame, out=total)
    elif mode == "multiply":
        total *= frame / 255
    elif mode == "screen":
        total[:] = 255 - (255 - total) * (1 - frame / 255)
    elif mode == "fusion":
        # Midtone-weighted JPEG exposure fusion, not radiometric RAW HDR.
        w = exposure_weight(frame)
        weight += w
        total += (frame - total) * (w / weight)
    else:
        total += (frame - total) * (0.5 if mode == "ghost" else 1 / n)


def stack(files, output, mode="average", *, cancel=lambda: False, memory=1280 << 20, counts=None):
    """Use the ordered main JPEGs, not EXIF previews. Reject missing/failed frames."""
    files = [Path(p).resolve(strict=True) for p in files]
    out = Path(output)
    if mode not in MODES or not 2 <= len(files) <= 128 or len(set(files)) != len(files):
        raise ValueError("invalid stack")
    if mode in ("nd", "handheld") and len(files) not in (4, 8, 16, 32):
        raise ValueError("ND expects 4/8/16/32 frames")
    if out.suffix.lower() != ".png" or out.exists():
        raise ValueError("select a new .png")
    stats = counts if counts is not None else Counts()
    if stats != Counts():
        raise ValueError("counts belong to an earlier session")
    ref = None
    for path in files:
        if cancel():
            raise InterruptedError("stack cancelled")
        stats.received += 1
        try:
            with Image.open(path, formats=["JPEG"]) as src:
                if (
                    min(src.size) < 2
                    or src.width * src.height > 32_000_000
                    or src.width * src.height * (40 if mode == "fusion" else 36) + (64 << 20) > memory
                ):
                    raise ValueError("image exceeds memory budget")
                img = ImageOps.exif_transpose(src).convert("RGB")
            if ref is None:
                ref = img
                w, h = img.size
                total = np.asarray(img, dtype=np.float32)
                weight = None
                if mode == "fusion":
                    weight = np.empty((h, w, 1), dtype=np.float32)
                    for y in range(0, h, 64):
                        rgb = total[y : y + 64]
                        weight[y : y + 64] = exposure_weight(rgb)
            else:
                if img.size != ref.size:
                    raise ValueError("frame size changed")
                dx, dy = registration(ref, img) if mode == "handheld" else (0, 0)
                # Only blend overlap. The first exposure supplies any uncovered borders.
                left, right = max(0, dx), min(w, w + dx)
                for top in range(max(0, dy), min(h, h + dy), 64):
                    if cancel():
                        raise InterruptedError("stack cancelled")
                    bottom = min(top + 64, h, h + dy)
                    field = np.s_[top:bottom, left:right]
                    tile = img.crop((left - dx, top - dy, right - dx, bottom - dy))
                    merge(
                        total[field],
                        np.asarray(tile, dtype=np.float32),
                        mode,
                        stats.kept + 1,
                        None if weight is None else weight[field],
                    )
        except (ValueError, OSError):
            stats.dropped += 1
            raise
        stats.kept += 1
        del img
    if not stats.ready(len(files)) or cancel():
        raise InterruptedError("incomplete stack")
    if shutil.disk_usage(out.parent).free < w * h * 4 + (1 << 20):
        raise OSError("low space")
    np.clip(total, 0, 255, out=total)
    np.rint(total, out=total)
    result = Image.fromarray(total.astype("uint8"))
    with out.open("xb") as f:
        identity = os.fstat(f.fileno())
        try:
            result.save(f, format="PNG")
            f.flush()
            os.fsync(f.fileno())
            if cancel():
                raise InterruptedError("stack cancelled")
        except BaseException:
            f.close()
            if out.exists() and os.path.samestat(out.stat(), identity):
                out.unlink()
            raise
    stats.written = 1
    return stats


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    st = sub.add_parser("stack")
    st.add_argument("mode", choices=MODES)
    st.add_argument("files", nargs="+")
    st.add_argument("-o", "--output", required=True)
    ft = sub.add_parser("filters")
    ft.add_argument("directory")
    ft.add_argument("--custom5")
    ft.add_argument("--custom6")
    args = parser.parse_args()
    if args.command == "stack":
        print(stack(args.files, args.output, args.mode))
    else:
        filters = Filters()
        filters.reload(args.directory, args.custom5, args.custom6)
        print(list(filters.names), "C5/C6:", filters.slots)
