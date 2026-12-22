# Sony FX30 firmware research and testing

[简体中文](README.md) · [Documentation index](docs/README.md) · [Version checklist](docs/version-validation.md)

This project explores how the Sony ILME-FX30 stores camera settings and decides which options to show in its menus. Most work covers firmware 6.00 and 6.01. The RAMFX menu uses addresses specific to **6.01**.

## Choose a starting point

- **Check a real camera.** The [PDT guide](docs/pdt.md) covers settings and backups. Lossless compressed RAW has been verified with real camera files. Use the [ARW tools](tools/arw/README.md) to check your own samples. Uncompressed RAW still needs verification.
- **Explore the menus without a camera.** Follow the [QEMU setup guide](docs/qemu.md) to boot the official firmware under WSL2. You supply the firmware. The repository excludes firmware images and camera-specific backups.
- **Work on runtime features.** [RAMFX](ramfx/README.md) covers native menus and Creative Look experiments. [Pilot](pilot/) has its own build and modules for Open Gate and oversampling.

## Run the host tools

```bash
git clone --recurse-submodules https://github.com/fantangCK/fx30-fw-research.git
cd fx30-fw-research
python fx30.py --lang en
```

Use option 5 for Windows USB drivers and option 7 to switch languages.

- Main menu option 6 opens PDT changes, snapshot restoration, offline firmware patching, and Pilot tools. Option 8 opens the experimental RAMFX R8 chunked loader.
- Run `python fx30.py export-ramfx <output-directory>` to verify and export the complete R8 chunked package to a new directory. Camera validation is pending.

PDT changes survive a power cycle. Save a full backup from your own camera, run a read-only probe, and review the dry run before writing. Change one setting at a time. If the value you read back differs from what you requested, stop and check the backup.

## Try Fan Control in QEMU

After setup, run `bash ramfx/start.sh --native-menu --web` from the repository root. This builds the current menu from source. Older snapshots and prebuilt packages retain their original menus.

Open the [local console](http://127.0.0.1:8765/) and go to **Setup → Operation Customize → RAMFX → System → Fan Control**. The asterisk shows the policy read back from the firmware. QEMU tests covered Auto, Minimum, Off in Rec and Always Off, including cancellation at the confirmation screen.

**Disabling the fan can cause overheating.** The emulator cannot measure fan speed or cooling performance. Return to Auto after testing. See the [test notes](ramfx/evidence/fan-601.md) for the results and limitations.
