"""FX30 lab: test TIFF tag interpretation on a NEW copy, never change ADC or samples."""
import argparse
from io import BytesIO
import struct
from pathlib import Path
import numpy as np
import rawpy
from arw_check import TiffParse, choose_raw_ifd, tile_chunks, strip_chunks, parse_lossless_jpeg


def inspect(data):
    if data[:4] != b'II*\0':
        raise ValueError('Expected little-endian TIFF')
    t = TiffParse(data)
    r = choose_raw_ifd(t)
    if t.ifds[0].get(272) != 'ILME-FX30' or r.get(262) != 32803 or r.get(277) != 1:
        raise ValueError('Expected FX30 CFA image')
    fmt = {7: 'Lossless', 1: 'Uncompressed'}.get(r.get(259))
    if not fmt:
        raise ValueError('Compressed or unknown RAW: leave tag unchanged')
    count = struct.unpack_from('<H', data, r.offset)[0]
    entries = [r.offset+2+12*i for i in range(count)]
    tag, = [p for p in entries if struct.unpack_from('<H', data, p)[0] == 258]
    if struct.unpack_from('<HI', data, tag+2) != (3, 1):
        raise ValueError('Expected one inline SHORT')
    if fmt == 'Uncompressed':
        width, height = r.get(256), r.get(257)
        if (width, height) != (6272, 4168) or tile_chunks(r):
            raise ValueError('Unexpected uncompressed layout')
        (off, size), = strip_chunks(r)
        if off <= tag+11 or size != width*height*2 or off+size > len(data):
            raise ValueError('Expected one complete 16-bit storage strip')
        return tag+8, r.get(258), fmt
    tiles = tile_chunks(r)
    if len(tiles) != 117:
        raise ValueError('Unexpected tile count')
    for off, size in tiles:
        if off <= tag+11 or off+size > len(data):
            raise ValueError('Invalid tile range')
        sof, _, scan = parse_lossless_jpeg(data[off:off+size])
        if not sof['lossless'] or sof['precision'] != 14 or scan['point_transform'] != 0:
            raise ValueError('Expected SOF3 precision 14, Pt 0')
    return tag+8, r.get(258), fmt


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('source', type=Path)
    ap.add_argument('output', type=Path, help='New file ending in .tag14-test.ARW')
    args = ap.parse_args()
    if not args.output.name.endswith('.tag14-test.ARW'):
        ap.error('Use .tag14-test.ARW suffix')
    data = args.source.read_bytes()
    pos, bits, fmt = inspect(data)
    if bits != 12 or data[pos:pos+2] != b'\x0c\0':
        raise ValueError('Source is not labelled 12')
    edited = data[:pos]+b'\x0e'+data[pos+1:]
    if inspect(edited) != (pos,14,fmt):
        raise ValueError('Tag readback failed')
    # Decode both buffers before creating any output file.
    with rawpy.imread(BytesIO(data)) as a, rawpy.imread(BytesIO(edited)) as b:
        if (a.sizes != b.sizes or a.black_level_per_channel != b.black_level_per_channel
                or a.white_level != b.white_level or not np.array_equal(a.raw_image, b.raw_image)):
            raise ValueError('Decode changed; refusing to publish')
        print(fmt, a.raw_image.shape, 'all decoded samples and black/white levels unchanged')
    with args.output.open('xb') as f:
        f.write(edited)
    if args.output.read_bytes() != edited:
        raise IOError('Copy verification failed')
    print(f'RAW IFD tag 258 at {pos:#x}: 12 -> 14, metadata only; ADC not verified')


if __name__ == '__main__':
    main()
