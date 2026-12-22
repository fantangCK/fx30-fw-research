"""Compare photographed V6/V7 deltas with stock calculator write coverage, offline."""
from pathlib import Path
from runpy import run_path
from unittest.mock import patch
from unicorn import Uc, UC_HOOK_MEM_WRITE

TOKENS = '''0091000 00B8820 0170080 0AE0002 0C50001 0D50009 0DB8000 0E60090
0FA8000 0FB8010 1110004 1131000 1290001 1390009 13F8000 14A0090'''


V7 = """0095214 00A8D44 00BC9E0 01684C1 01780E2 0214442 0228085 0239890 0A9AC95
0AE11CF 0AF8804 0C533B5 0D50019 0DB031B 0E65290 0E7C008 0FA4708 0FB28D1
1119066 1120D0A 1135080 12933B5 1390019 13F031B 14A5290 14BC008 15E205D 15F6111"""


def main(tokens, count, mirrors):
    module = run_path(str(Path(__file__).with_name('stock-adc-params.py')))
    extra = {int(t[:3], 16): bytes.fromhex(t[3:]) for t in tokens.split()}
    assert len(extra) == count and all(x != y for x, y in extra.values())
    base = 0x20d93a4 + 25 * 352
    touched = set()

    def observe(cpu, access, addr, size, value, user):
        touched.update(range(addr-base, addr-base+size))

    def watched(*args):
        cpu = Uc(*args)
        cpu.hook_add(UC_HOOK_MEM_WRITE, observe, begin=base, end=base+703)
        return cpu

    with patch.object(module['emu_drvparam'], 'Uc', watched):
        records = module['calculate']()
    a, b = (records[k][1] for k in (0xa000, 0xa100))
    diff = {i for i in range(352) if a[i] != b[i]}
    assert len(diff) == 60 and not diff.intersection(extra)
    for start in (0, 352):
        writes = {i for i in range(352) if start+i in touched}
        assert {0x12, 0x24, 0x28} <= writes
        assert writes.intersection(extra) == mirrors
        assert all(extra[i]==extra[i-0x64] for i in writes.intersection(extra))
        print(f'Index {25+start//352}: {len(writes)}/352 written; {len(mirrors)}/{count} extra positions written; all mirror earlier pairs')
    # Seed only untouched positions. Do not supply the repeated pairs.
    def seeded(*args):
        cpu = Uc(*args)
        write = cpu.mem_write
        def fill(addr, data):
            if addr in (base, base+352) and data == bytes(352):
                buf = bytearray(data)
                for i, pair in extra.items():
                    if addr-base+i not in touched:
                        buf[i] = pair[(addr-base)//352]
                data = bytes(buf)
            return write(addr, data)
        cpu.mem_write = fill
        return cpu

    with patch.object(module['emu_drvparam'], 'Uc', seeded):
        result = module['calculate']()
    x, y = (result[k][1] for k in (0xa000, 0xa100))
    assert {i for i in range(352) if x[i]!=y[i]} == diff.union(extra)
    assert all(bytes([x[i], y[i]]) == pair for i, pair in extra.items())
    print(f'{count-len(mirrors)} seeded pairs reproduce all {count} photographed pairs')
    print(f'{len(diff.union(extra))} differences in offline calculator')


if __name__ == '__main__':
    repeated = {0x129,0x139,0x13f,0x14a}
    main(TOKENS, 16, repeated)
    main(V7, 28, repeated | {0x14b})


