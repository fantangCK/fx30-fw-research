# Sony FX30 firmware research and testing

[简体中文](README.md) · [Documentation index](docs/0-overview.md) · [Version checklist](docs/14-version-validation.md)

This project is licensed under [GPL-3.0](LICENSE).

This project explores how the Sony ILME-FX30 stores camera settings and decides which options to show in its menus. Most work covers firmware 6.00 and 6.01. The RAMFX menu uses addresses specific to **6.01**.

## Choose a starting point

- **Check a real camera.** The [PDT guide](docs/3-pdt.md) covers settings and backups. Lossless compressed RAW has been verified with real camera files. Use the [ARW tools](tools/arw/README.md) to check your own samples. Uncompressed RAW still needs verification.
- **Explore the menus without a camera.** Follow the [QEMU setup guide](docs/5-qemu.md) to boot the official firmware under WSL2. You supply the firmware. The repository excludes firmware images and camera-specific backups.
- **Work on runtime features.** [RAMFX](ramfx/README.md) covers native menus and Creative Look experiments. [Pilot](pilot/FX30.md) adapts the Pilot runtime-patch framework to FX30 and ships FX30 modules for Open Gate, oversampling, RAW/ADC14 and more. The two lines build independently and share no source dependencies.

## Verified so far

| Feature | Status | Restore |
|---|---|---|
| Lossless compressed RAW | Verified on a real camera (PDT write path retired; now covered by RAMFX/Pilot) | Restore the original snapshot; RAW settings via RAMFX/Pilot |
| Hidden burst | `burst` and `single` tested on real camera; other presets experimental | `single` or snapshot restore |
| Uncompressed RAW | Still needs real-sample verification (experimental) | Restore the original snapshot |
| ~~RAW menu~~ | 15-byte patch verified in QEMU only; retired — no ADC14 linkage | — |
| Open Gate | Public kit supports 4K mode on 6.01 | Remove battery for 10 s |
| RAMFX | RAW, burst and fan-policy read-back verified in QEMU | Restore values before exit; menu disappears with the process |
| Pilot RAW↔ADC14 | raw module confirmed on real camera | Switch back to Stock in the module or unload it |

Per-feature evidence levels are tracked in the [tested-content index](docs/13-tested-content-index.md).

## Repository layout

```text
tools/        Host tools: USB transport, PDT snapshots, offline patching, ARW checks
qemu/         Enhanced QEMU full-system emulation kit (kit/, start.sh, fx30-start.bat)
ramfx/        RAMFX native menu + Creative Look line (QEMU + real-device chunked deploy)
pilot/        Pilot framework adaptation: upstream submodule, firmware injector, FX30 modules
docs/         Research docs in numbered order; 0-overview.md is the index
reference/    Read-only reference submodules (see Acknowledgments)
dumps/        Local firmware dumps and snapshots (not committed)
```

## Pilot line

Pilot is a modular runtime patching framework for Sony cameras (AP/CP memory access plus SD-card modules). This repo's pilot line completes the FX30 6.01 adaptation on top of upstream:

- **Framework**: `pilot` is the [fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets) (based on [Himpq/Pilot](https://github.com/Himpq/Pilot)) submodule (GPL-3.0). The FX30 AP four-window patch map and CP UIPC v4 patch map are merged upstream under `targets/fx30/`.
- **AP, CP and framework DSO**: the pinned fantangCK/Pilot fx30-targets submodule is the source of truth. `python pilot/pilot_flash.py dso-build` runs the upstream build scripts for the FX30 AP writer and DSO under WSL. The CP writer is shipped by that same revision. Verify with `python pilot/pilot_flash.py doctor`. Older fork binaries are not installation inputs.
- **Flash injection/restore**: `python pilot/pilot_flash.py` (or the Pilot wizard under main-menu item 6 in `python fx30.py`). The AP side patches four appFw.so windows with a DT_INIT hook, stages `/usr/lib/pilot_fx30.so` and clears WBI2; the CP side optionally patches `cpapp-b.bin` with the UIPC v4 hook. The wrapper adds FX30 identity checks, RAMFX/foreign-byte detection, a CP write-sequence evidence chain and automatic backups on top of the upstream flasher.
- **SD-card modules**: the FX30 module set under `pilot/modules/` — raw (RAW↔ADC14), burst, cardspeed, videomodel (Open Gate + oversampling, incl. the 5.7K codec experiment), playback (OG playback fix), looks (Creative Look engine), fan, checks, fwverify, menu_ui; plus opt-in LAB modules monitor (OPD scopes), precapture (photo pre-capture ring) and usb_storage / usbssd (read-only USB-C diagnostics), all off by default. Build and deployment: [pilot/FX30.md](pilot/FX30.md) and [sd.md](pilot/sd.md).

Full handoff state, evidence grading and red lines: [pilot/HANDOFF.md](pilot/HANDOFF.md).

## Run the host tools

```bash
git clone --recurse-submodules https://github.com/fantangCK/fx30-fw-research.git
cd fx30-fw-research
python fx30.py --lang en
```

Use option 5 for Windows USB drivers, option 6 for PDT/memory experiments and Pilot tools (SD-card modules plus the firmware injection wizard), option 7 to switch languages, and option 8 to import the RAMFX real-device menu package.

- Main menu option 8 uses the [RAMFX formal chunked package](ramfx/README.md). Sub-options provide offline verification, real-device import and cleanup of matching leftovers.
- Run `python fx30.py export-ramfx <output-directory>` to verify and export the complete chunked package.

PDT changes survive a power cycle. Save a full backup from your own camera, run a read-only probe, and review the dry run before writing. Change one setting at a time. If the value you read back differs from what you requested, stop and check the backup.

Firmware flashing and restore must go through `pilot/pilot_flash.py`; do not call the upstream flash partition commands by hand.

## Try Fan Control in QEMU

After setup, run `bash ramfx/start.sh --native-menu --web` from the repository root. This builds the current menu from source. Older snapshots and prebuilt packages retain their original menus.

Open the [local console](http://127.0.0.1:8765/) and go to **Setup → Operation Customize → RAMFX → System → Fan Control**. The asterisk shows the policy read back from the firmware. QEMU tests covered Auto, Minimum, Off in Rec and Always Off, including cancellation at the confirmation screen.

**Disabling the fan can cause overheating.** The emulator cannot measure fan speed or cooling performance. Return to Auto after testing. The acceptance boundaries are tracked in the [tested-content index](docs/13-tested-content-index.md).

## License

Original work in this repository is licensed under [GPL-3.0](LICENSE). The following components derive from GPL-licensed upstreams and keep their attribution:

- `qemu/kit/astra_web_ui.html` is ported from [ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public) (GPL-3.0); license text in `qemu/kit/ASTRA-COPYING`.
- `qemu/cpemu/` and the Open Gate implementation are based on Arcane Lantern's [fx30-open-gate-test](https://github.com/ArcaneLantern/fx30-open-gate-test) (GPL-3.0-only with additional NOTICE terms); see `qemu/cpemu/README.md`.
- `pilot/` is the [fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets) (based on [Himpq/Pilot](https://github.com/Himpq/Pilot)) submodule (GPL-3.0).

## Acknowledgments

The submodules under `reference/` are read-only references and are not modified. This project's QEMU, Pilot, Open Gate and device tooling builds on the following work:

| Project | Contribution | License |
|---|---|---|
| [chocotan/fx30-qemu](https://github.com/chocotan/fx30-qemu) | Upstream base for QEMU full-system emulation | MIT |
| [ArcaneLantern/fx30-open-gate-test](https://github.com/ArcaneLantern/fx30-open-gate-test) | Open Gate RAM patch kit; this project's OG implementation and `qemu/cpemu` are based on this work | GPL-3.0-only (additional terms in its NOTICE) |
| [fantangCK/Pilot:fx30-targets](https://github.com/fantangCK/Pilot/tree/fx30-targets) (based on [Himpq/Pilot](https://github.com/Himpq/Pilot)) | Upstream Pilot framework, FX30 AP/CP maps, writers and DSO source | GPL-3.0 |
| [ma1co/Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE) | Senser authentication, USB/Jiritsu protocol and backup structures | MIT |
| [t2r05/fx30-senser-map](https://github.com/t2r05/fx30-senser-map) | FX30 service-channel, PDT, burst and Open Gate field notes | Docs CC BY-NC-SA 4.0, tools MIT |
| [OlliV/fx30_fw](https://github.com/OlliV/fx30_fw) | FX30 6.01 firmware unpacking and static census (reference only) | CC BY-NC-SA 4.0 |
| [Mehanna98/Project-Wildcard-a6700](https://github.com/Mehanna98/Project-Wildcard-a6700) | a6700 RAM menu and feature-toggle reference | GPL-3.0 |
| [nolan2628/ZVE10-Astra-Public](https://github.com/nolan2628/ZVE10-Astra-Public) | Source of the ported QEMU web console UI | GPL-3.0 |
| [nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) | ZV-E10 rear-LCD live color-calibration reference | GPL-3.0 |
| [Erlla/sony-a7m4-custom-firmware](https://github.com/Erlla/sony-a7m4-custom-firmware) | A7M4 custom-firmware research reference | GPL-3.0 |

Sony firmware and related binary assets remain the property of Sony Group Corporation. This repository contains and distributes no Sony firmware images.
