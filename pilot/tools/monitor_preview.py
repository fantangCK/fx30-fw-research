"""Offline Pilot monitor prototypes. Input must be a full-range RGB preview."""
import argparse
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw


def render(image):
    image = image.convert('RGB')
    w, h = image.size
    rgb = np.asarray(image, dtype=np.float32)
    y = np.rint(rgb @ np.array([.2126, .7152, .0722], dtype=np.float32)).clip(0, 255).astype(np.uint8)
    # Full-range display codes, not a sensor clipping or S-Log IRE estimate.
    colors = np.array([(72, 0, 140), (0, 90, 255), (95, 95, 95), (0, 212, 96),
                       (170, 170, 170), (255, 152, 0), (255, 32, 32)], dtype=np.uint8)
    false = colors[np.searchsorted([8, 25, 105, 120, 230, 248], y, side='right')]
    bins = np.zeros((256, w), dtype=np.uint32)
    np.add.at(bins, (255-y, np.arange(w)), 1)
    wave = np.minimum(255, 120*np.log1p(bins)).astype(np.uint8)
    guides = image.copy()
    draw = ImageDraw.Draw(guides)
    for aspect, color in [(16/9, 'white'), (9/16, 'cyan')]:
        width, height = round(min(w, h*aspect)), round(min(h, w/aspect))
        x, top = (w-width)//2, (h-height)//2
        draw.rectangle((x, top, x+width-1, top+height-1), outline=color, width=max(1,w//960))
    return guides, Image.fromarray(wave), Image.fromarray(false)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('frame', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    with Image.open(args.frame) as frame:
        for name, view in zip(('guides', 'waveform', 'false-color'), render(frame)):
            view.save(args.output / (name+'.png'))
