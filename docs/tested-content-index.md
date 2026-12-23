# FX30 6.01 tested-content index

This index separates results that are already documented and tested from experiments that must not be presented as completed support.

## Batch 1 — QEMU/runtime verified

- RAMFX native menu navigation and session lifecycle.
- RAW menu v2: three-slot menu visibility and QEMU selection of Uncompressed/Lossless/Compressed.
- Burst/single policy path and QEMU getter/setter read-back.
- Fan policy getter/setter read-back for Auto, Minimum, Off in Rec and Always Off; QEMU does not prove RPM or physical cooling.
- 4K Open Gate playback bridge and reset/restore workflow as recorded in the existing RAMFX reports.
- QEMU idle black-screen diagnosis: power-save setting, not RAMFB/GPE failure.
- QEMU slab crash root cause and initrd relocation fix, as recorded in `AGENTS.md` and `docs/qemu.md`.

## Batch 2 — static/reverse-engineering evidence

- External-flash menu/CP/hotshoe paths exist in the firmware, while the FX30 product mapping marks the devices unsupported. See `docs/flash.md`.
- ADC14 is a candidate CP sensor-mode path only. The `0xa000`/`0xa100` distinction and timing evidence are documented, but effective 14-bit ARW output is not proven. See `docs/adc14-real-camera-guide.md` and `docs/fx30-cp-raw14-static.md`.
- RAW format and burst patches retain pre-image checks and rollback guards.

## Not completed / do not claim as verified

- Real-camera ADC14 output containing independently valid 14-bit samples.
- Still-mode physical fan startup or an Always-On fan policy.
- Real-camera external-flash trigger, TTL, HSS, or full-frame synchronization.
- Persistent reboot behavior for RAMFX fan/OG/OS session settings.
- CL/Look image-engine output unless a report explicitly says otherwise.

## Upload policy

Experimental source, generated headers, prebuilt binaries, and local captures stay out of the verified-results batch unless a matching test note and reproducible command are included. The ADC14 RAMFX menu is currently only a request bridge; it is not a completed CP-side writer and must not be advertised as producing 14-bit ARW.
