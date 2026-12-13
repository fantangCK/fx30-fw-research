"""Run the FX30 6.01 RAW mode selector in local emulated CP RAM."""

import argparse
from hashlib import sha256
from pathlib import Path
import sys


CP_TOOLS = Path(__file__).resolve().parents[1] / "reference" / "fx30-qemu" / "tools"
PILOT_SHA256 = "fc4cda0ea998e3f8a11563198415e8a20884edebf12ad052b408be8d2ea48226"
MARKERS = {0x0001, 0x00D7, 0x00D8, 0x0515, 0x0A83}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("0xA000", "0xA100"))
    parser.add_argument("image", type=Path, help="local FX30 6.01 cpapp-b.bin")
    args = parser.parse_args()

    if not (CP_TOOLS / "fx30_cp_cpu.py").is_file():
        parser.error("Initialize reference/fx30-qemu before running the CP experiment.")
    sys.path.insert(0, str(CP_TOOLS))
    from fx30_cp_cpu import CP_SIZE, CpCpu, MODE_COLUMNS, SOURCE_SHA256

    try:
        image = args.image.expanduser()
        if not image.is_file() or image.stat().st_size != CP_SIZE:
            raise ValueError("Expected a regular FX30 6.01 CP image of 17,220,776 bytes.")
        data = image.read_bytes()
        digest = sha256(data).hexdigest()
        if digest not in (SOURCE_SHA256, PILOT_SHA256):
            raise ValueError(f"Unknown CP image SHA-256: {digest}")
        cpu = CpCpu(data, expected_sha256=digest)
        result = cpu.stage_mode(int(args.mode, 0))
    except (OSError, ValueError, RuntimeError) as exc:
        parser.exit(1, f"CP offline experiment failed: {exc}\n")

    index = result["index"]
    column = cpu.u32(MODE_COLUMNS + 4 * index)
    image_kind = "stock" if digest == SOURCE_SHA256 else "Pilot"
    print(f"Emulated CP RAM | image={image_kind} | SHA-256={digest}")
    print(
        f"Mode=0x{result['controller_mode']:04X} index={index} column={column} "
        f"descriptor_writes={result['descriptor_write_count']}"
    )
    for item in result["descriptors"]:
        if item["command"] in MARKERS:
            print(f"  {item['list']:<4} 0x{item['command']:04X} = {item['data']:02X}")
    print(f"Stopped at 0x{result['stop_va']:08X} before submit. ADC depth and capture are unverified.")


if __name__ == "__main__":
    main()
