"""Build and verify offline FX30 6.01 tone table transitions from local evidence."""
import argparse
from pathlib import Path
import struct

from cl_composite import tone_tables, spec_bytes
from fx30_lmat import inspect_cp, CP_BASE

MODE = 0xd29318
DESC = 0x1043a6c
SPACE = 0x10b000
CHROMA = 0x1328618
CMAP = 0x13285c8
LMAP = 0x1329a5e
LGRID = 0x1329aa8
SPARSE = (0, 1, 6, 21, 22, 27, 41, 42, 43, 44, 45, 46, 47, 48)
STOCK = bytes.fromhex("000206010307080e0a0c090f0b0d")
PACKS = ("fl2fl3", "fuji", "leica")


def require(ok, msg):
    if not ok:
        raise ValueError(msg)


def gamma_desc(base, movie):
    return struct.pack("<7I", *([0 if movie else base] * 6),
                       base if movie else base + 576)


def snapshot(cp, capture):
    require(inspect_cp(cp)["image"] == "stock", "Use original FX30 CP")
    page, = capture.glob("cp_*_01328000.bin")
    chroma = page.read_bytes()
    require(len(chroma) == 4096, "Incomplete Chroma page")
    header = (Path(__file__).resolve().parents[1] / "modules/features/cl-data.h").read_text()
    def read(address, length):
        return cp[address-CP_BASE:address-CP_BASE+length]
    stock = {MODE: read(MODE, 19*8), DESC: read(DESC, 45*28),
             SPACE: read(SPACE, 17280), CMAP: chroma[0x5c8:0x618],
             CHROMA: chroma[0x618:0x618+40*64],
             LMAP: spec_bytes(header, "stock_indices", 52), LGRID+22*768: bytes(7*768)}
    require(not any(stock[SPACE]), "Gamma candidate occupied")
    for key in (LMAP, CMAP):
        require(bytes(stock[key][i] for i in SPARSE) == STOCK, "Unknown sparse map")
    for index in (22, 23, 24, 25, 26, 27, 30):
        require(index not in stock[CMAP] and
                not any(stock[CHROMA][index*64:(index+1)*64]), "Chroma slot in use")
    for index, expected in ((0, 0), (1, 8), (13, 4), (15, 37), (16, 38), (17, 39), (18, 40)):
        delta = 10 if index < 15 else 4
        require(struct.unpack_from("<II", stock[MODE], index*8) ==
                (expected, expected+delta), "Unexpected mode pair")
    for idx in (2, 3, 9, 12, 13, 19):
        require(not any(stock[DESC][idx*28:idx*28+28]), "Aux descriptor occupied")
    for idx, addr in ((1, 0xd298e8), (4, 0xd29d68), (11, 0xd2a8a8), (14, 0xd2aae8),
                      (37, 0xd2e7a8), (38, 0xd2ec28), (39, 0xd2f0a8), (40, 0xd2f528),
                      (41, 0xd2f9a8), (42, 0xd2fbe8), (43, 0xd2fe28), (44, 0xd30068)):
        require(stock[DESC][idx*28:idx*28+28] == gamma_desc(addr, idx in (11,14) or idx >= 41),
                f"Wrong descriptor {idx}")
        require(read(addr+516, 8) == bytes.fromhex("0000010203040504"), "Curve trailer")
    return stock, header


def build(stock, header, name):
    """Keep each stage reversible, publish maps last."""
    state = {k: bytearray(v) for k, v in stock.items()}
    edits = []
    def put(key, offset, payload):
        buf = state[key]
        end = offset + len(payload)
        require(0 <= offset < end <= len(buf), "Edit outside table")
        edits.append((key, offset, bytes(buf[offset:end]), payload))
        buf[offset:end] = payload
    gamma, colors = tone_tables(name)
    fl = name == "fl2fl3"
    n = 4 if fl else 7
    start = 0 if fl else 3456
    put(SPACE, start, gamma)
    matrices = spec_bytes(header, name, n*576)
    for i in range(n):
        # FX30 28 and 29 are populated. Only U01 moves 28 to free candidate 30.
        put(CHROMA, (22+i if i != 6 else 30)*64, colors[i*64:i*64+64])
        put(LGRID+22*768, i*768, matrices[i*576:i*576+576])

    def pair(still, movie, curve, video):
        put(DESC, 28*still, gamma_desc(SPACE+start+576*curve, False))
        put(DESC, 28*movie, gamma_desc(SPACE+start+576*video, True))
    if fl:
        pair(39, 43, 0, 4)
        pair(40, 44, 2, 5)
        mapping = bytes.fromhex("000206010307080e1618090f1719")
    else:
        pair(2, 12, 0, 2)
        pair(9, 19, 6, 8)
        for dst, src in ((3, 4), (13, 14)):
            put(DESC, dst*28, stock[DESC][src*28:src*28+28])
        for mode, idx in ((13, 3), (0, 2), (1, 9)):
            put(MODE, mode*8, struct.pack("<II", idx, idx+10))
        for i, (still, movie) in enumerate(((1,11),(38,42),(37,41),(39,43),(40,44),(4,14))):
            curve = (3, 9, 12, 15, 18, 21)[i]
            pair(still, movie, curve, curve+2)
        mapping = bytes.fromhex("1618171618171a191b1c1a191b1c")
    for key in (CMAP, LMAP):
        for pos, slot in zip(SPARSE, mapping, strict=True):
            put(key, pos, bytes([30 if key == CMAP and slot == 28 else slot]))
    require(state[CHROMA][28*64:30*64] == stock[CHROMA][28*64:30*64], "Reserved slots")
    return edits


def verify(stock, edits):
    for stop in range(len(edits)+1):
        state = {k: bytearray(v) for k, v in stock.items()}
        for k, pos, old, new in edits[:stop]:
            require(state[k][pos:pos+len(old)] == old, "Wrong preimage")
            state[k][pos:pos+len(old)] = new
        for k, pos, old, new in reversed(edits[:stop]):
            require(state[k][pos:pos+len(new)] == new, "Wrong rollback preimage")
            state[k][pos:pos+len(new)] = old
        require(state == stock, "Rollback mismatch")


def emit_engine(stock, header, output):
    """Generate disjoint logical edits. Aligned transport padding stays live."""
    grid = LGRID + 22*768
    states = [stock]
    for pack in PACKS:
        state = {key: bytearray(value) for key, value in stock.items()}
        for key, off, old, new in build(stock, header, pack):
            state[key][off:off+len(new)] = new
        states.append(state)
    # Installing in this order parks SE before changing BW. Reversing it
    # disconnects all live references before clearing any payload.
    spans = [(SPACE, i, min(1024, 17280-i)) for i in range(0, 17280, 1024)]
    spans += [(CHROMA, 22*64, 6*64), (CHROMA, 30*64, 64)]
    spans += [(grid, i*768, 576) for i in range(7)]
    spans += [(DESC, i*28, 28) for i in (2,12,9,19,3,13)]
    spans += [(MODE, i*8, 8) for i in (13,0,1)]
    spans += [(DESC, i*28, 28) for i in (1,11,38,42,37,41,39,43,40,44,4,14)]
    spans += [(CMAP, 0, 52), (LMAP, 0, 52)]
    # Check all unmodified reference bytes too, except matrix stride padding.
    for key, raw in stock.items():
        used = bytearray(len(raw))
        for k, off, n in spans:
            if k == key:
                require(off+n <= len(raw) and not any(used[off:off+n]), "Overlapping spans")
                used[off:off+n] = bytes([1])*n
        for i, taken in enumerate(used):
            if not taken:
                require(all(s[key][i] == raw[i] for s in states), "Missing edit")
        if key == grid:
            continue
        i = 0
        while i < len(raw):
            if used[i]:
                i += 1
                continue
            j = i
            while j < len(raw) and not used[j] and j-i < 960:
                j += 1
            spans.append((key, i, j-i))
            i = j
    blob = bytearray(1024)
    rows = []
    def intern(data):
        pos = blob.find(data)
        if pos == -1:
            pos = len(blob)
            blob.extend(data)
        return pos
    def row(address, values, matrix):
        size = len(values[0])
        require(size + address % 64 <= 1024, "Window too large")
        offsets = ",".join(str(intern(v)) for v in values)
        rows.append(f"{{0x{address:x},{size},{int(matrix)},{{{offsets}}}}},")
    for key, off, n in spans:
        row(key+off, [s[key][off:off+n] for s in states], key in (grid, LMAP))
    factory = spec_bytes(header, "stock_matrices", 5*576)
    for i in range(5):
        row(LGRID + 2*i*768, [factory[i*576:i*576+576]]*4, True)
    require(len(blob) < 65536, "Offset overflow")
    with output.open("w", encoding="ascii") as f:
        f.write("static const unsigned char tone_bytes[] = {\n")
        for i in range(0, len(blob), 32):
            f.write(",".join(map(str, blob[i:i+32])) + ",\n")
        f.write("};\nstatic const struct tone_span tone_spans[] = {\n")
        f.write("\n".join(rows) + "\n};\n")


def emit_checks(stock, output):
    """Only expected stock data is included. No writes or pack data in this probe."""
    with output.open("w", encoding="ascii") as f:
        for name, key in (("modes", MODE), ("descs", DESC), ("colors", CHROMA), ("cmap", CMAP)):
            f.write(f"static const unsigned char check_{name}[] = {{\n")
            for i in range(0, len(stock[key]), 32):
                f.write(",".join(map(str, stock[key][i:i+32])) + ",\n")
            f.write("};\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("cp", type=Path)
    parser.add_argument("capture", type=Path)
    parser.add_argument("--checks", type=Path)
    parser.add_argument("--engine", type=Path)
    args = parser.parse_args()
    stock, header = snapshot(args.cp.read_bytes(), args.capture)
    for pack in PACKS:
        edits = build(stock, header, pack)
        verify(stock, edits)
        print(pack, len(edits), "offline edits and all rollback prefixes verified")
    if args.checks:
        emit_checks(stock, args.checks)
    if args.engine:
        emit_engine(stock, header, args.engine)
