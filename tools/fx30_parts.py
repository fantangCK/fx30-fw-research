"""Bounded, offline RAMFX package splitting and read-back."""
import hashlib
import json
import tempfile
from pathlib import Path

LIMIT = 60 * 1024
MAX_PARTS = 16


def identify(data):
    return {"bytes": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def plan(data):
    if not 0 < len(data) <= LIMIT * MAX_PARTS:
        raise ValueError("RAMFX package size outside 1..983040 bytes")
    items = [
        {"name": f"ramfx-{i:02}.part", **identify(data[start:start + LIMIT])}
        for i, start in enumerate(range(0, len(data), LIMIT))
    ]
    return {"model": "ILME-FX30", "firmware": "6.01", "lab_only": True,
            **identify(data), "parts": items}


def _unique_fields(pairs):
    fields = dict(pairs)
    if len(fields) != len(pairs):
        raise ValueError("Duplicate RAMFX manifest field")
    return fields


def read_back(folder, source):
    expected = plan(source)
    names = {part["name"] for part in expected["parts"]} | {"manifest.json"}
    if folder.is_symlink() or {path.name for path in folder.iterdir()} != names:
        raise ValueError("Missing or unexpected RAMFX package files")

    def read(name, limit):
        path = folder / name
        if path.is_symlink() or not path.is_file():
            raise ValueError(f"Invalid file: {name}")
        with path.open("rb") as stream:
            return stream.read(limit + 1)

    raw = read("manifest.json", 8192)
    if len(raw) > 8192:
        raise ValueError("RAMFX manifest too large")
    manifest = json.loads(raw, object_pairs_hook=_unique_fields)
    # Python equality alone accepts true == 1 and 1.0 == 1.
    if json.dumps(manifest, sort_keys=True) != json.dumps(expected, sort_keys=True):
        raise ValueError("RAMFX manifest mismatch")
    assembled = bytearray()
    for part in expected["parts"]:
        name = part["name"]
        block = read(name, LIMIT)
        if {"name": name, **identify(block)} != part:
            raise ValueError(f"RAMFX part mismatch: {name}")
        assembled.extend(block)
    if assembled != source or identify(assembled) != identify(source):
        raise ValueError("RAMFX reassembly mismatch")
    return bytes(assembled)


def export_parts(parent, source):
    manifest = plan(source)
    folder = parent / "ramfx-parts"
    if not folder.exists():
        with tempfile.TemporaryDirectory(dir=parent) as temp:
            stage = Path(temp) / folder.name
            stage.mkdir()
            for i, part in enumerate(manifest["parts"]):
                (stage / part["name"]).write_bytes(source[i * LIMIT:(i + 1) * LIMIT])
            (stage / "manifest.json").write_bytes(json.dumps(manifest, indent=2).encode())
            read_back(stage, source)
            stage.rename(folder)
    read_back(folder, source)
    return folder


def dry_run(source):
    with tempfile.TemporaryDirectory() as temp:
        folder = export_parts(Path(temp), source)
        return read_back(folder, source)


def simulate_ct6(source):
    """Run only the in-memory CT6 driver. No USB transport or execution."""
    import struct
    import sys

    from fx30_ramfx_menu import KIT_CT6

    saved = sys.path[:]
    try:
        sys.path.insert(0, str(KIT_CT6))
        import fx30_run as kit
        sim = kit.make_sim(b"")
    finally:
        sys.path[:] = saved

    protocol = kit.R
    group = kit.c.PFUNC_ADJUST
    before = dict(sim.fs)
    expected = plan(source)
    entries = expected["parts"]
    paths = [("/tmp/jiritsu/" + part["name"]).encode() for part in entries]
    sim.rules = dict(sim.rules)
    sim.rules[group, 0x1001, protocol.SET_FILE_PATH] = (
        "SET_FILE_PATH", lambda payload: payload in [b"\0" + name for name in paths])
    header = bytes((0, 255, 0))
    pending = list(paths)
    blocks = {name: source[i * LIMIT:(i + 1) * LIMIT] for i, name in enumerate(paths)}

    def allowed(payload):
        return bool(pending) and sim._path.encode() == pending[0] and payload == header + blocks[pending[0]]

    sim.rules[group, 0x1001, protocol.SET_FILE2] = ("SET_FILE2", allowed)

    def request(opcode, body, status=protocol.ST_OK):
        rc, answer = sim._handle(group, struct.pack("<HH", 0x1001, opcode) + body)
        if rc or answer[:4] != struct.pack("<I", status):
            raise ValueError(f"CT6 simulation failed: {opcode}, {answer[:4].hex()}")
        return answer[4:]

    def select(name):
        request(protocol.SET_FILE_PATH, b"\0" + name)

    def check(name):
        select(name)
        result = request(protocol.GET_FILE2, header)
        if result != blocks[name]:
            raise ValueError("CT6 part read-back mismatch")
        return result

    for name in paths:
        select(name)
        request(protocol.GET_FILE2, header, protocol.ST_NO_FILE)
    for name in paths:
        select(name)
        request(protocol.SET_FILE2, header + blocks[name])
        pending.pop(0)
        check(name)
    assembled = b"".join(check(name) for name in paths)
    for name in reversed(paths):
        check(name)
        select(name)
        request(protocol.FILE_DELETE2, header[:2])
        select(name)
        request(protocol.GET_FILE2, header, protocol.ST_NO_FILE)
    if assembled != source or sim.loads or sim.fs != before or pending:
        raise ValueError("CT6 simulator integrity error")
    return assembled
