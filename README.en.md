# fx30-fw-search

[简体中文](README.md)

Utilities for investigating Sony ILME-FX30 firmware, checking camera settings over USB, and verifying menu changes in QEMU. Firmware images, camera-specific snapshots, and flash-ready modified firmware are excluded from the repository.

## Start here

Run `python fx30.py` at the repository root. Use main menu option 7 to switch between Chinese and English, or start in English with `python fx30.py --lang en`.

- Feature Unlock and Developer Tools provide Open Gate operations and Creative Look capture.
- Main menu option 6 opens PDT changes, snapshot restoration, offline firmware patching, Pilot tools, and RAMFX builds.
- To build the RAMFX camera menu from the command line, run `python fx30.py build-camera <camera-root> <output-directory>`.
- Third-party tools can emit their own diagnostic messages.

## Camera and emulator workflows

- Run a read-only check before changing PDT settings. Keep the original snapshot and run the dry-run command before approving a write. Follow the cold-boot steps shown by the tool. [PDT workflow](docs/pdt.md)
- Use QEMU to check menu visibility and setter readback. Use real camera samples to verify RAW output. [QEMU setup](docs/qemu.md) · [RAW patch evidence](docs/raw-menu-patch.md)
- Use the developer menu to view the Creative Look capture plan and analyze captures. The capture workflow requires FX30 firmware 6.01 and a working USB service connection. [RAMFX notes](ramfx/README.md)
- The RAMFX entry builds `ramfx-menu.so` from an extracted camera root and a cross-compiler. Camera loading and output verification are separate steps.
