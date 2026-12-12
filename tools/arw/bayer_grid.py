"""Read-only local quantization diagnostics for Bayer ARWs (rawpy, numpy)."""

import argparse
from pathlib import Path

import numpy as np
import rawpy


def inspect(path, low, high):
    with rawpy.imread(str(path)) as raw:
        pixels = raw.raw_image_visible
        if raw.raw_pattern is None or raw.raw_pattern.shape != (2, 2):
            raise ValueError(f"{path}: expected a 2x2 Bayer mosaic")
        height, width = pixels.shape
        rows, cols = height // 64, width // 64
        if not rows or not cols:
            raise ValueError(f"{path}: need at least one 64x64 block")
        print(f"{path.name} {width}x{height} blocks={rows * cols} band=[{low},{high})")
        for y, x in np.ndindex(2, 2):
            plane = pixels[y::2, x::2]
            hist = np.bincount(plane.ravel(), minlength=65536)
            values = np.flatnonzero(hist)
            band = hist[low:high]
            # Keep the two greens separate. Drop incomplete edge blocks only here.
            blocks = plane[:rows * 32, :cols * 32].reshape(rows, 32, cols, 32)
            residues = blocks % 4
            fractions = np.stack([(residues == i).mean((1, 3)) for i in range(4)])
            dominant = np.percentile(fractions.max(axis=0), [10, 50, 90])
            print(
                f"  ({y},{x}) codes={len(values)} gcd={np.gcd.reduce(np.diff(values))}"
                f" mod4={hist.reshape(-1, 4).sum(0).tolist()}"
                f" local_p10_p50_p90={dominant.round(4).tolist()}"
                f" band_codes={np.count_nonzero(band)} band_pixels={band.sum()}"
            )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("paths", nargs="+", type=Path)
    parser.add_argument("--band", nargs=2, type=int, default=(2200, 4000))
    args = parser.parse_args()
    low, high = args.band
    if not 0 <= low < high <= 65536:
        parser.error("expected 0 <= low < high <= 65536")
    for path in args.paths:
        if path.is_dir():
            files = sorted(p for p in path.iterdir() if p.is_file() and p.suffix.lower() == ".arw")
            if not files:
                parser.error(f"no ARW files in {path}")
            for file in files:
                inspect(file, low, high)
        else:
            inspect(path, low, high)


if __name__ == "__main__":
    main()
