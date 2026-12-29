#!/usr/bin/env python3
"""Chunked RAMFX service transport: pinned parts, read-back, trigger, cleanup."""
import argparse
import contextlib
import hashlib
import platform
import re
import struct
import sys
import time
from dataclasses import dataclass
from pathlib import Path

import fx30_display as dsp
import fx30_parts
import fx30_ramfx_menu as menu

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
CAPTURES = ROOT / "captures"  # session/log output root: never inside reference/
KIT_CT6 = menu.KIT_CT6
HEADER = b"\x00\xff\x00"
DELETE_BODY = b"\x00\xff"
TRIGGER_RESULT_PATH = b"../../tmp_wbshd/ramfx-trigger-result.txt"
MAX_UPLOAD = 65520
FIRMWARE = "6.01"
MODEL = "ILME-FX30"
WHICH = "ramfx_chunked"
FORMAL_PACKAGE = ROOT / "ramfx" / "release" / "fx30-6.01-ramfx-formal"
FORMAL_HASHES = (
    "2824bea550a8dc330114ced43b51e6c762046c1118bef3bd79bef86fcdd27320",
    "a6c3611f9cc2f5391e9b135b16e699f66130acbe76c2a6cca6fd868addf3e546",
)


@dataclass
class Part:
    name: str
    path: bytes
    data: bytes
    sha256: str


@dataclass
class Package:
    folder: Path
    module: bytes
    module_sha256: str
    parts: list
    trigger: bytes
    trigger_sha256: str


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def kit():
    sys.path.insert(0, str(KIT_CT6))
    sys.path.insert(0, str(KIT_CT6.parent / "CT1_usb_first_contact"))
    sys.path.insert(0, str(KIT_CT6 / "helper"))
    sys.path.insert(0, str(KIT_CT6 / "helper_fx30"))
    import ct1_common as c
    c.PRIVATE_ROOT = CAPTURES  # session dirs and last_saved_sha scan must stay out of reference/
    import ct6_level1_run as R
    import fx30_run as F
    c.EXPECTED_FIRMWARE = FIRMWARE
    return c, R, F


def read_limited(path, limit, label):
    if path.is_symlink() or not path.is_file():
        raise SystemExit(f"invalid {label}: {path}")
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    if len(data) > limit:
        raise SystemExit(f"{label} is too large: {len(data)} bytes")
    return data


def load_package(folder):
    folder = folder.expanduser().resolve()
    module_path = folder / "ramfx-menu.so"
    module_sum = folder / "ramfx-menu.so.sha256"
    trigger_path = folder / "ramfx-trigger.so"
    trigger_sum = folder / "ramfx-trigger.so.sha256"
    module = read_limited(module_path, fx30_parts.LIMIT * fx30_parts.MAX_PARTS, "RAMFX module")
    module_sha = sha256(module)
    if module_sum.read_text(encoding="ascii").strip() != f"{module_sha}  ramfx-menu.so":
        raise SystemExit("ramfx-menu.so SHA-256 does not match its .sha256 file")
    parts_root = folder / "ramfx-parts"
    fx30_parts.read_back(parts_root, module)
    trigger = read_limited(trigger_path, MAX_UPLOAD, "chunk trigger")
    trigger_sha = sha256(trigger)
    if trigger_sum.read_text(encoding="ascii").strip() != f"{trigger_sha}  ramfx-trigger.so":
        raise SystemExit("ramfx-trigger.so SHA-256 does not match its .sha256 file")
    if folder == FORMAL_PACKAGE.resolve() and (module_sha, trigger_sha) != FORMAL_HASHES:
        raise SystemExit("RAMFX formal package differs from the pinned release")
    if bytes.fromhex(module_sha) not in trigger:
        raise SystemExit("the trigger does not contain this module's whole SHA-256")
    parts = []
    for item in fx30_parts.plan(module)["parts"]:
        if not re.fullmatch(r"ramfx-\d\d\.part", item["name"]):
            raise SystemExit("invalid part name in RAMFX manifest")
        data = read_limited(parts_root / item["name"], fx30_parts.LIMIT, item["name"])
        if sha256(data) != item["sha256"] or len(data) != item["bytes"]:
            raise SystemExit("RAMFX part mismatch: " + item["name"])
        parts.append(Part(item["name"], b"/tmp/jiritsu/" + item["name"].encode("ascii"), data, item["sha256"]))
    return Package(folder, module, module_sha, parts, trigger, trigger_sha)


def make_rules(package, c, R):
    paths = {R.KNOWN_PATH, R.LIB_PATH, R.RESULT_PATH, R.BUSY_PATH, TRIGGER_RESULT_PATH}
    paths.update(part.path for part in package.parts)
    writes = {HEADER + part.data for part in package.parts}
    writes.add(HEADER + package.trigger)
    return {
        (c.PFUNC_ADJUST, 0x1001, R.SET_FILE_PATH): ("SET_FILE_PATH", lambda p: p[:1] == b"\x00" and p[1:] in paths),
        (c.PFUNC_ADJUST, 0x1001, R.GET_FILE2): ("GET_FILE2", lambda p: p == HEADER),
        (c.PFUNC_ADJUST, 0x1001, R.SET_FILE2): ("SET_FILE2", lambda p: p in writes),
        (c.PFUNC_ADJUST, 0x1001, R.FILE_DELETE2): ("FILE_DELETE2", lambda p: p == DELETE_BODY),
    }


class TriggerReader:
    """Allow time for the camera to load the module before replying."""

    def __init__(self, driver):
        self.driver = driver

    def read(self, length):
        return self.driver.read(length, timeout=30000)


class ChunkGuard:
    def __init__(self, package, c, R):
        self.package = package
        self.c = c
        self.R = R
        self.expected = {part.path: part.data for part in package.parts}
        self.expected[R.LIB_PATH] = package.trigger
        self.big_sizes = {len(data) + 7 for data in self.expected.values()}
        self.writes = set()

    def cls(self, device, session, rules):
        outer = self
        c = self.c

        class Guard(c.ServiceGuard):
            def _send(self, pFunc, data, _oData):
                if len(data) > 0x1000:
                    if len(data) not in outer.big_sizes:
                        raise c.GuardRefusal(f"a {len(data)}-byte service packet that is not a pinned chunk or trigger")
                    device = self._device
                    header = struct.pack(c.SENSER_HEADER, len(data), pFunc, device._sequence, 0, 0, 0, 0)
                    reader = device.driver
                    if self._path_set == outer.R.LIB_PATH:
                        reader = TriggerReader(reader)
                    try:
                        device.driver.write(header + bytes(data))
                        response, out = c.read_service_answer(reader, device._sequence, self.session.log)
                    except BaseException:
                        self.session.results[WHICH]["transfer_interrupted"] = True
                        raise
                    device._sequence += 1
                    return response, out
                return super()._send(pFunc, data, _oData)

            def send(self, pFunc, data, oData=None):
                name = c.classify_service_packet(pFunc, data, self.rules)
                if name == "SET_FILE2":
                    path = self._path_set
                    if path not in outer.expected or path in outer.writes or data[4:] != HEADER + outer.expected[path]:
                        raise c.GuardRefusal("SET_FILE2 does not match the selected pinned path exactly once")
                    outer.writes.add(path)
                elif name == "FILE_DELETE2":
                    allowed = set(outer.expected) | {outer.R.RESULT_PATH, TRIGGER_RESULT_PATH}
                    if self._path_set not in allowed:
                        raise c.GuardRefusal("FILE_DELETE2 for a path outside the pinned transfer set")
                return super().send(pFunc, data, oData)

        return Guard(device, session, rules)


def service_session(session, inner, body, package):
    c, R, _F = kit()
    c.use_pmca()
    from pmca.usb.sony import SonySenserAuthDevice, SonySenserCamera, SonySenserDevice
    driver = c.GuardedDriver(inner, session, "senser")
    vendor, product = driver.getId()
    session.results["service_usb_id"] = f"{vendor:04x}:{product:04x}"
    auth = SonySenserAuthDevice(driver)
    auth.start()
    try:
        auth.authenticate()
        device = SonySenserDevice(driver)
        ChunkGuard(package, c, R).cls(device, session, make_rules(package, c, R))
        body(SonySenserCamera(device))
    finally:
        auth.stop()
        session.say("Stop request sent")


def delete_exact(session, camera, path, expected, label):
    _c, R, _F = kit()
    try:
        exists, data = R.read(camera, path)
        if not exists:
            return None
        if data != expected:
            return f"{label}: foreign contents retained"
        R.select(camera, path)
        status, _ = R.command(camera, R.FILE_DELETE2, DELETE_BODY)
        if status != R.ST_OK or R.read(camera, path)[0]:
            return f"{label}: delete unconfirmed ({R.text(status)})"
        session.say("Removal confirmed " + label)
        return None
    except Exception as exc:  # noqa: BLE001 - cleanup must report any transport or filesystem fault
        return f"{label}: cleanup error {type(exc).__name__}: {exc}"


def clear_result_file(session, camera, path, clear_hashes, label):
    c, R, _F = kit()
    exists, data = R.read(camera, path)
    if not exists:
        return
    digest = sha256(data)
    if digest not in clear_hashes:
        name = "preexisting-" + path.decode("ascii", "replace").rsplit("/", 1)[-1]
        session.save_bytes(name, data)
        raise c.StopTest(f"{label} already exists on the RAM disk; saved here as {name}. "
                         f"Review it, then pass --clear-result {digest} to delete it")
    session.say(f"Deleting previously saved {label} ({len(data)} bytes)")
    R.select(camera, path)
    status, _ = R.command(camera, R.FILE_DELETE2, DELETE_BODY)
    if status != R.ST_OK or R.read(camera, path)[0]:
        raise c.StopTest(f"could not delete previously saved {label}")


def transfer_body(session, camera, package, clear_hashes=(), ui=None):
    c, R, F = kit()
    out = session.results[WHICH] = {
        "module_sha256": package.module_sha256,
        "trigger_sha256": package.trigger_sha256,
        "module_bytes": len(package.module),
        "parts": [{"name": p.name, "bytes": len(p.data), "sha256": p.sha256} for p in package.parts],
        "trigger_sent": False,
    }
    if ui is not None:
        ui.step(3, 5, "核验身份并传输分块（逐片写入 + 读回校验）",
                "checking identity and transferring the parts (write + read-back)")
    F.known_answer(session, camera)
    clear_hashes = set(clear_hashes or ())
    clear_result_file(session, camera, R.RESULT_PATH, clear_hashes, "menu result")
    clear_result_file(session, camera, TRIGGER_RESULT_PATH, clear_hashes, "trigger result")
    if R.read(camera, R.BUSY_PATH)[0]:
        raise c.StopTest("/tmp/jbusy exists; the camera would refuse the trigger")

    exists, data = R.read(camera, R.LIB_PATH)
    if exists:
        if data != package.trigger:
            raise c.StopTest("a foreign libJit.so is already on the service partition; it is left alone")
        error = delete_exact(session, camera, R.LIB_PATH, package.trigger, "leftover trigger")
        if error:
            raise c.StopTest(error)

    managed = set()
    for part in package.parts:
        exists, data = R.read(camera, part.path)
        if exists:
            if data != part.data:
                raise c.StopTest(f"foreign contents at {part.path.decode()}; nothing was overwritten")
            managed.add(part.path)
            session.say("Reusing verified leftover " + part.name)

    primary = None
    try:
        for part in package.parts:
            if part.path not in managed:
                R.select(camera, part.path)
                session.say(f"Sending {part.name} ({len(part.data)} bytes)")
                status, _ = R.command(camera, R.SET_FILE2, HEADER + part.data)
                if status != R.ST_OK:
                    raise c.StopTest(f"part write refused: {part.name}: {R.text(status)}")
                managed.add(part.path)
            exists, data = R.read(camera, part.path)
            if not exists or data != part.data:
                raise c.StopTest(f"part read-back mismatch: {part.name}")
            session.say(f"Verified {part.name} {len(part.data)} {part.sha256}")
        session.say("All parts verified on the camera")
        if ui is not None:
            ui.step(4, 5, "写入触发库并清理临时文件", "writing the trigger and cleaning the scratch files")
        R.select(camera, R.LIB_PATH)
        out["trigger_sent"] = True
        session.say(f"Sending trigger ({len(package.trigger)} bytes)")
        write_status, _ = R.command(camera, R.SET_FILE2, HEADER + package.trigger)
        out["write_status"] = write_status
        session.say("Trigger write and load: " + R.text(write_status))
        if write_status != R.ST_OK:
            raise c.StopTest("trigger write/load status " + R.text(write_status))
    except BaseException as exc:
        if out.get("transfer_interrupted"):
            out["cleanup_errors"] = ["USB response incomplete. Reconnect and run remove with the same package."]
            session.say(out["cleanup_errors"][0])
            raise
        primary = exc

    errors = []
    for part in reversed(package.parts):
        if part.path in managed:
            error = delete_exact(session, camera, part.path, part.data, part.name)
            if error:
                errors.append(error)
    error = delete_exact(session, camera, R.LIB_PATH, package.trigger, "trigger")
    if error:
        errors.append(error)
    out["cleanup_errors"] = errors
    if primary is not None:
        raise primary
    if errors:
        raise c.StopTest("cleanup needs attention: " + "; ".join(errors))

    if ui is not None:
        ui.step(5, 5, "读取相机侧结果", "reading the camera-side results")
    there, trigger_result = R.read(camera, TRIGGER_RESULT_PATH)
    out["trigger_result_found"] = there
    if there:
        if session.dir is not None:
            session.save_bytes("ramfx-trigger-result.txt", trigger_result)
        out["trigger_result"] = parse_trigger_result(trigger_result)
    there, module_result = R.read(camera, R.RESULT_PATH)
    out["module_result_found"] = there
    if there:
        if session.dir is not None:
            session.save_bytes("readcheck_result.txt", module_result)
        out["module_result"] = menu.check_result(module_result)


def remove_body(session, camera, package, ui=None):
    c, R, F = kit()
    if ui is not None:
        ui.step(3, 3, "删除残留文件并逐一确认", "deleting the leftover files one by one")
    F.known_answer(session, camera)
    errors = []
    for part in package.parts:
        error = delete_exact(session, camera, part.path, part.data, part.name)
        if error:
            errors.append(error)
    error = delete_exact(session, camera, R.LIB_PATH, package.trigger, "trigger")
    if error:
        errors.append(error)
    session.results[WHICH] = {"cleanup_errors": errors, "remove_only": True}
    if errors:
        raise c.StopTest("cleanup needs attention: " + "; ".join(errors))


def parse_trigger_result(data):
    lines = data.decode("utf8", "replace").splitlines()
    fields = {}
    for line in lines:
        key, sep, value = line.partition(" ")
        if sep:
            fields[key] = value
    return {
        "bytes": len(data),
        "sha256": sha256(data),
        "header_ok": bool(lines) and lines[0] == "ramfxchunk 1 for ILME-FX30 6.01",
        "complete": bool(lines) and lines[-1] == "== done",
        "install": fields.get("install", "UNKNOWN"),
        "reason": fields.get("reason", "missing"),
        "module_result": fields.get("module_result", "missing"),
        "parts": fields.get("parts"),
        "module_sha256": fields.get("sha256"),
        "module_bytes": fields.get("bytes"),
    }


def canned_trigger_result(package):
    return (
        "ramfxchunk 1 for ILME-FX30 6.01\n"
        "euid 0\npid 534\nprocess im.elf\n"
        "assembled /tmp_wbshd/ramfx-assembled.so\n"
        f"bytes {len(package.module)}\nsha256 {package.module_sha256}\nparts {len(package.parts)}\n"
        "install TRIGGER_OK\nreason none\nmodule_result present\n== done\n"
    ).encode()


def make_sim(package, files=None, fault=None):
    c, R, F = kit()
    R.run_helper = menu.run_helper
    sim = F.make_sim(package.trigger, files=files, fault=fault)
    sim.rules = make_rules(package, c, R)
    original = sim._handle

    def handle(pfunc, body):
        rc, answer = original(pfunc, body)
        if (len(body) >= 4 and struct.unpack_from("<HH", body)[1] == R.SET_FILE2 and body[7:] == package.trigger
                and len(answer) >= 4 and struct.unpack_from("<I", answer)[0] == R.ST_OK):
            sim.fs["/tmp_wbshd/ramfx-trigger-result.txt"] = canned_trigger_result(package)
        return rc, answer

    sim._handle = handle
    return sim


def simulate(package, files=None, fault=None, remove_only=False):
    import contextlib
    import io
    c, _R, _F = kit()
    c.use_pmca()
    session = c.Session("simulated", write=False, test="CT6")
    sim = make_sim(package, files, fault)
    stopped = None
    body = remove_body if remove_only else transfer_body
    with contextlib.redirect_stdout(io.StringIO()):
        try:
            service_session(session, sim, lambda cam: body(session, cam, package), package)
        except c.StopTest as exc:
            stopped = str(exc)
    return session, sim, stopped


def sent(session):
    return [e["name"] for e in session.events if e["kind"] == "service_out"]


def selftest(package, verbose=False):
    _c, R, _F = kit()
    done = []

    def check(cond, what):
        if not cond:
            raise AssertionError("self-test failed: " + what)
        done.append(what)

    s, sim, stopped = simulate(package)
    names = sent(s)
    result = s.results.get(WHICH, {})
    check(not stopped and not sim.unexpected, "normal run: completes with no unexpected packet")
    check(names.count("SET_FILE2") == len(package.parts) + 1 and names.count("FILE_DELETE2") == len(package.parts) + 1,
          "normal run: every part and trigger written once and deleted once")
    check(sim.loads == 1 and R.LIB_PATH.decode() not in sim.fs and not any(p.path.decode() in sim.fs for p in package.parts),
          "normal run: trigger loaded once and all service files are gone")
    check(verified_outcome(result), "normal run: complete trigger and menu reports match this package")
    check(result.get("module_result", {}).get("s3", {}).get("ok"), "normal run: module result is PUBLISHED")

    foreign = {package.parts[0].path.decode(): b"foreign"}
    s, sim, stopped = simulate(package, files=foreign)
    check(stopped and "SET_FILE2" not in sent(s) and sim.fs[package.parts[0].path.decode()] == b"foreign",
          "foreign part residue: zero writes and the file is retained")
    exact = {p.path.decode(): p.data for p in package.parts}
    s, sim, stopped = simulate(package, files=exact)
    check(not stopped and sent(s).count("SET_FILE2") == 1 and not any(p.path.decode() in sim.fs for p in package.parts),
          "exact leftover parts: read back, trigger written once, then all cleaned")
    s, sim, stopped = simulate(package, files={"/tmp/jbusy": b""})
    check(stopped and "SET_FILE2" not in sent(s), "busy marker: zero writes")
    s, sim, stopped = simulate(package, files={"/tmp_wbshd/readcheck_result.txt": b"old"})
    check(stopped and "SET_FILE2" not in sent(s), "old module result: zero writes")
    s, sim, stopped = simulate(package, fault="load")
    check(stopped and sim.loads == 0 and R.LIB_PATH.decode() not in sim.fs and not any(p.path.decode() in sim.fs for p in package.parts),
          "trigger load failure: every service file is still cleaned")
    s, sim, stopped = simulate(package, fault="sticky")
    check(stopped and sim.loads == 1 and R.LIB_PATH.decode() in sim.fs,
          "delete failure: run stops loudly instead of claiming cleanup")
    if verbose:
        for line in done:
            print("PASS  " + line)
    return done


def refusals(package):
    c, R, _F = kit()
    rules = make_rules(package, c, R)
    changed = bytearray(package.trigger)
    changed[len(changed) // 2] ^= 1
    out = []
    cases = [
        ("trigger with one bit changed", c.PFUNC_ADJUST, 0x1001, R.SET_FILE2, HEADER + bytes(changed)),
        ("trigger-sized garbage", c.PFUNC_ADJUST, 0x1001, R.SET_FILE2, HEADER + b"x" * len(package.trigger)),
        ("path off the list", c.PFUNC_ADJUST, 0x1001, R.SET_FILE_PATH, b"\x00../../etc/passwd"),
        ("format service partition", c.PFUNC_ADJUST, 0x1001, 0x4003, b"\x00"),
        ("coprocessor flash write", c.PFUNC_ADJUST, 0x060B, 2, b"\x00" * 8),
        ("firmware update", 0x20, 0, 0, b""),
    ]
    for name, pfunc, cat, code, payload in cases:
        try:
            c.classify_service_packet(pfunc, struct.pack("<HH", cat, code) + payload, rules)
        except c.GuardRefusal:
            out.append(name)
            continue
        raise AssertionError("the guard would allow: " + name)
    return out


def verified_outcome(result):
    trigger = result.get("trigger_result") or {}
    module = result.get("module_result") or {}
    menu_state = module.get("s3") or {}
    return (not result.get("cleanup_errors") and trigger.get("header_ok") and trigger.get("complete")
            and trigger.get("install") == "TRIGGER_OK" and trigger.get("module_result") == "present"
            and trigger.get("module_sha256") == result["module_sha256"]
            and trigger.get("module_bytes") == str(result["module_bytes"])
            and trigger.get("parts") == str(len(result["parts"]))
            and module.get("header_ok") and module.get("complete") and not module.get("problems")
            and menu_state.get("ok") and menu_state.get("puremem_ok"))


def print_outcome(session, ui=None):
    result = session.results.get(WHICH, {})
    trig = result.get("trigger_result")
    mod = (result.get("module_result") or {}).get("s3", {})
    if ui is None:
        ui = dsp.Display()
    ui.emit()
    ui.emit(dsp.pick("  —— 相机侧结果 ————————————————————————",
                     "  —— camera-side results ——————————————————"))
    if trig:
        ui.emit(f"  trigger   {trig.get('install'):<13} reason={trig.get('reason')}  module={trig.get('module_result')}")
    else:
        ui.emit(dsp.pick("  trigger   结果缺失", "  trigger   result missing"))
    if mod:
        ui.emit(f"  ramfx     {mod.get('outcome'):<13} reason={mod.get('reason')}  pin={mod.get('pin')}  puremem={mod.get('puremem')}")
    else:
        ui.emit(dsp.pick("  ramfx     模块结果缺失", "  ramfx     module result missing"))
    if result.get("cleanup_errors"):
        ui.warn("清理异常：" + "; ".join(result["cleanup_errors"]),
                "cleanup errors: " + "; ".join(result["cleanup_errors"]))
    ui.emit()
    if verified_outcome(result):
        ui.emit(dsp.pick("[OK] RAMFX 分块导入完成：菜单已在相机内存中运行，未改写 AP/CP 固件。",
                         "[OK] chunked RAMFX load completed: the menu now runs in camera RAM; AP/CP firmware was not modified."))
        ui.emit(dsp.pick("     请到相机 Setup → Operation Customize 验收入口；拔电池 10 秒冷启动后入口应消失。",
                         "     check Setup → Operation Customize for the entry; after a 10-second battery-out cold boot it must be gone."))
        return 0
    ui.emit(dsp.pick("[失败] RAMFX 导入或结果核对失败。请保留日志，勿重复导入。",
                     "[FAIL] RAMFX load or read-back verification failed. Keep the logs; do not reload."))
    return 3


def run_live(args, remove_only=False):
    if not args.go or args.firmware_shown != FIRMWARE:
        raise SystemExit(f"a live run needs --go and --firmware-shown {FIRMWARE}. Nothing was sent.")
    package = load_package(args.package)
    # This exact diagnostic build repeatedly froze an FX30 during trigger loading.
    if not remove_only and package.module_sha256 == "cdecb7d425702335e25a003796824e76ddaa8330929b07d35b392af382787c95":
        raise SystemExit("R7 R/B test withdrawn after camera freezes. Load blocked before USB connection.")
    ui = dsp.Display()
    total = 3 if remove_only else 5
    ui.step(1, total, "离线自检（模拟传输与守卫拒绝项）", "offline self-test (simulated transfer and guard refusals)")
    selftest(package)
    ui.ok("模拟自检通过", "simulation self-test passed")
    c, _R, _F = kit()
    import ct1_stage2_service as service
    rc = 1
    session = c.Session(WHICH, test="CT6", root=CAPTURES)
    rawlog = (session.dir / "console-raw.log").open("w", encoding="utf-8")
    try:
        with session:
            session.results.update(firmware_shown_on_camera=args.firmware_shown, model=MODEL, which=WHICH,
                                   module_sha256=package.module_sha256, trigger_sha256=package.trigger_sha256,
                                   pc={"platform": platform.platform(), "python": sys.version.split()[0]})
            dsp.quiet_finish(session, rawlog)
            session.say = dsp.make_session_say(session, ui, rawlog)
            try:
                ui.step(2, total, "连接相机（MSC → 服务模式）", "connecting to the camera (MSC to service mode)")
                if sys.platform == "win32":
                    import fx30_driver
                    inner = fx30_driver.connect(service.connect, session, c.StopTest, capture=rawlog)
                else:
                    with contextlib.redirect_stdout(rawlog):
                        inner = service.connect(session)
                with contextlib.redirect_stdout(rawlog):
                    if remove_only:
                        service_session(session, inner, lambda cam: remove_body(session, cam, package, ui), package)
                    else:
                        service_session(session, inner,
                                        lambda cam: transfer_body(session, cam, package, args.clear_result or (), ui), package)
                if remove_only:
                    rc = 0
                    ui.emit()
                    ui.ok("残留清理流程完成。", "leftover cleanup completed.")
                else:
                    rc = print_outcome(session, ui)
            except c.StopTest as exc:
                stop = dsp.render_stop(str(exc))
                if stop is not None:
                    ui.fail(stop[0], stop[1])
                else:
                    ui.fail("已安全停止：" + str(exc), "stopped safely: " + str(exc))
                raise
            except Exception as exc:
                ui.fail(f"意外错误 {type(exc).__name__}: {exc}", f"unexpected error {type(exc).__name__}: {exc}")
                raise
            finally:
                time.sleep(3)
                with contextlib.redirect_stdout(rawlog):
                    c.print_pnp(session, "after the stop request")
    finally:
        rawlog.close()
    ui.emit(dsp.pick(f"会话目录: {session.dir}", f"session folder: {session.dir}"))
    ui.emit(dsp.pick("         （原始英文日志见目录内 console-raw.log，结构化事件见 transcript.jsonl）",
                     "         (raw English output: console-raw.log; structured events: transcript.jsonl)"))
    return rc


def command_plan(args):
    package = load_package(args.package)
    print("RAMFX chunked service loader")
    print(f"  module:  {len(package.module)} bytes sha256 {package.module_sha256}")
    print(f"  trigger: {len(package.trigger)} bytes sha256 {package.trigger_sha256}")
    print("  parts:   " + " + ".join(str(len(p.data)) for p in package.parts))
    print("Flow: verify DeviceInfo and residue, write/read back each part, write trigger last, delete parts then trigger, read both results.")


def command_selftest(args):
    package = load_package(args.package)
    selftest(package, verbose=True)
    refused = refusals(package)
    print("guard refusals: " + ", ".join(refused))
    print("all checks passed; nothing was sent to any device")


def command_dry_run(args):
    package = load_package(args.package)
    selftest(package)
    print(f"module sha256={package.module_sha256}  trigger sha256={package.trigger_sha256}")
    session, sim, stopped = simulate(package)
    if stopped or sim.unexpected:
        raise SystemExit("simulated run did not go through")
    for event in session.events:
        if event["kind"] == "service_out":
            print(f"{event['name']:<13} {event['bytes']} bytes")
    remaining = sum(1 for p in sim.fs if p.startswith("/tmp/jiritsu"))
    print(f"simulated loads: {sim.loads}; service files remaining: {remaining}")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__)
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("plan", "selftest", "dry-run", "load", "remove"):
        p = sub.add_parser(name)
        p.add_argument("package", type=Path)
        if name in ("load", "remove"):
            p.add_argument("--go", action="store_true")
            p.add_argument("--firmware-shown")
            p.add_argument("--clear-result", action="append", default=[])
    args = ap.parse_args(argv)
    if args.cmd == "plan":
        return command_plan(args)
    if args.cmd == "selftest":
        return command_selftest(args)
    if args.cmd == "dry-run":
        return command_dry_run(args)
    if args.cmd == "load":
        return run_live(args)
    if args.cmd == "remove":
        return run_live(args, remove_only=True)
    raise AssertionError(args.cmd)


if __name__ == "__main__":
    raise SystemExit(main())
