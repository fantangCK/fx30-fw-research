# FX30 6.01 tested-content index

This index separates results that are already documented and tested from experiments that must not be presented as completed support.

## 2026-12-29 — RAMFX 4K OG HS50 4:2:2 (opt-in diagnostics, host only)

[HS50 Lab](../ramfx/docs/og4-hs422.md): PAL XAVC HS 4K 50p, Proxy Off, native 200M / 100M 4:2:2 10-bit. Host route, guard, layout, Reset, rate gates, AArch64 build and simulated transfer passed. Pilot success is user-reported; no RAMFX QEMU cold boot, camera recording, playback or power-cycle acceptance. Default builds still restrict HS OG to 4:2:0.

## 2026-12-29 — RAMFX Still Fan (diagnostics, host only)

[Still Fan test note](../ramfx/docs/still-fan.md): FX30 6.01 Still standby + Auto only. Host controller/OSAL fixtures, menu smoke test, AArch64 build and simulated transfer passed. No RAMFX QEMU cold boot or camera acceptance. The December 28 physical startup observation belongs to Pilot only.

## 2026-12-29 — Installer integrity (host only)

[FX30 6.01 installation checks](15-install-integrity.md): upstream AP/CP identities, FX30 AP writer and DSO builds, stock AP plan and CP backup classification, RAMFX package and simulated transfer. No device write, cold boot or camera-side acceptance of the new DSO.

## Batch 1 — QEMU/runtime verified

- RAMFX native menu navigation and session lifecycle.
- RAW menu v2: three-slot menu visibility and QEMU selection of Uncompressed/Lossless/Compressed.
- Burst/single policy path and QEMU getter/setter read-back.
- Fan policy getter/setter read-back for Auto, Minimum, Off in Rec and Always Off; QEMU does not prove RPM or physical cooling.
- 4K Open Gate playback bridge and reset/restore workflow as recorded in the existing RAMFX reports.
- QEMU idle black-screen diagnosis: power-save setting, not RAMFB/GPE failure.
- QEMU slab crash root cause and initrd relocation fix, as recorded in `AGENTS.md` and `docs/5-qemu.md`.

## Batch 2 — static/reverse-engineering evidence

- External-flash menu/CP/hotshoe paths exist in the firmware, while the FX30 product mapping marks the devices unsupported. See `docs/11-flash.md`.
- ADC14 runtime mode selection is formally successful on the real camera: V9.4 Force selector A000 reads back as `ID 0000A000 / Index 25`, with visibly reduced readout stripes. This proves mode selection/entry, not final 14-bit ARW output. The authoritative record is `docs/7-adc14-mode-trace.md`.
- Burst patch retains pre-image checks and rollback guards; the standalone baked RAW-menu patcher was retired on 2026-12-28 (no ADC14 linkage) — RAW file type and bit depth are covered by RAMFX/Pilot instead.

## Not completed / do not claim as verified

- A/A000 paired ARW evidence with independently valid 14-bit samples remains pending.
- RAMFX still-mode physical fan startup or an Always-On fan policy.
- Real-camera external-flash trigger, TTL, HSS, or full-frame synchronization.
- Persistent reboot behavior for RAMFX fan/OG/OS session settings.
- CL/Look image-engine output unless a report explicitly says otherwise.

## Upload policy

Experimental source, generated headers, prebuilt binaries, and local captures stay out of the verified-results batch unless a matching test note and reproducible command are included. The ADC14 RAMFX menu is currently only a request bridge; it is not a completed CP-side writer and must not be advertised as producing 14-bit ARW.



## 4K OG encoder order lab — FX30 6.01 / 69def6e + working tree

- Host only: `ramfx/tests/og4-order.c` and `pilot/modules/tests/test_og4_order.c` passed independently. Both default and lab modules built AArch64 / GLIBC_2.17. Pilot build includes pre-existing local edits. No device, QEMU or recording acceptance.
- Independent opt-ins: `RAMFX_OG4_ORDER_LAB=1` (build-camera.sh) or `PILOT_OG4_ORDER_LAB=1` (opengate/build.sh). Issue #29 candidate at av-cam +0x3926e8: 486/474/477/47a → 477/486/474/47a (hex). Shared by all 4K OG modes, not just HS PAL 50p. No 5.7K changes or relaxation of quality guards.
- Before changing builds, Reset with the originating build and verify stock. Stop on mixed state; do not force a different layout over it. No background replay. Suspend/resume, WBI and battery cold boot each need independent sensor/encoder readback. Preserve restart logs before power cycling. PAL HS 50p 420 recording/playback and other 4K regressions remain untested; 422 is not qualified.

### 2026-12-29 · Pilot 非视频本地实现

[核对表](../pilot/docs/nonvideo-matrix.md)：Canvas/Monitor 主机回归、Grid 构图和 SigmaUI 页面实验构建，LCDCal 与 JPEG 合成仅离线。历史验证基线 `827b900`，当前安装锁见 [完整性说明](15-install-integrity.md)，非真机支持清单。
