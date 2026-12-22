"""Recalculate FX30 stock records offline, plus an in-memory counterfactual; no device access."""
from hashlib import sha256
from pathlib import Path
from struct import unpack_from
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'reference/fx30-open-gate-test/windows/tools/modding/fx30'))
import emu_drvparam


def calculate():
    image = (ROOT / 'qemu/workspace/archive-2026-12/cpapp-b-stock.bin').read_bytes()
    if sha256(image).hexdigest() != '2877ba56332e9157bfea7610b2ac8561e6edfbea9c26ff8bafa0531f8fe3a247':
        raise ValueError('Expected stock FX30 6.01 CP')
    emu_drvparam.image = lambda build: image
    records, logs = emu_drvparam.records('fx30_601')
    if logs or len(records) != 31 or any(err for _, _, err in records.values()):
        raise RuntimeError('Incomplete stock calculation')
    for mid, (index, record, _) in records.items():
        if record[0x12] != image[0xd11050 - 0x108000 + 28 * index + 10]:
            raise AssertionError(f'Unexpected parameter source for {mid:04X}')
    return records


def main():
    records = calculate()
    for mode, idx, val in ((0xa000, 25, 14), (0xa100, 26, 12)):
        index, data, _ = records[mode]
        mid, field = unpack_from('<II', data, 0x24)
        if (len(data), index, mid, data[0x12]) != (352, idx, mode, val):
            raise ValueError('Stock record mismatch')
        print(f'{mid:04X} [{index}] +12h = {data[0x12]} +28h = {field:08X}')
    import re
    header = (ROOT / 'ramfx/modules/menu/sensor-delta.inc').read_text().split('stock_delta[] = {')[1].split('};')[0]
    baseline = [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', header)]
    if baseline != [i for i,(a,b) in enumerate(zip(records[0xa000][1],records[0xa100][1])) if a!=b]:
        raise AssertionError('V6 delta baseline mismatch')
    print('Differing bytes:', sum(a != b for a, b in zip(records[0xa000][1], records[0xa100][1])))
    # Negative control: swap only the single source byte in the emulator.
    # No file is changed and nothing is exported to the camera.
    swapped, logs = emu_drvparam.records('fx30_601', [(0xd11316, bytes([12])), (0xd11332, bytes([14]))])
    if logs or swapped.keys() != records.keys():
        raise RuntimeError('Incomplete control calculation')
    for mode, (index, data, _) in records.items():
        expected = bytearray(data)
        if mode in (0xa000, 0xa100):
            expected[0x12] = records[mode ^ 0x100][1][0x12]
        if swapped[mode] != (index, bytes(expected), None):
            raise AssertionError(f'Unexpected control result for {mode:04X}')
    print('31 sources matched; control changed only +12h in the two selected records')
    print('Calculated records only; not a live ADC measurement.')


if __name__ == '__main__':
    main()
