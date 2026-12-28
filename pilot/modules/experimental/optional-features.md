# Pilot optional features (FX30)

SDB and pre-capture are deliberately **not enabled** in the standard FX30 build manifest.
An experimental FX30 SDB port now exists in `../sdb-fx30/` and may be manually enabled
for controlled debugging; pre-capture is host-only (preview frames, not sensor stills).

- SDB reference: `upstream/modules/sdb/`
- Pre-capture reference: A6700 community implementation; no FX30 runtime port is
  claimed here.

Do not add either feature to `modules.json` until FX30-specific evidence exists.
FX30 6.01 offline diagnostics (WSL): `python3 pilot/tools/fx30_preflight.py ROOTFS`.
Checks the WLAN library, tools and Fsys exports without starting the bridge.
A passing static report does not authorize network startup. See `../docs/p0-validation.md`.

`System Diagnostics` is a separate read-only module. It checks the LCD command
registry on disk and SDB file/API availability. It does not start SDB or change the LCD.
For an offline tone preview use `python pilot/tools/lcd_calibration.py measurements.csv NEW_DIR --preview source.png`.
CSV: `code,R,G,B`, at least five increasing 8-bit codes including 0 and 255;
R/G/B are luminance measurements (cd/m²) from separate primary ramps at fixed
brightness. The output simulates corrected drive codes, not the measured panel appearance.
It does not correct gamut or white point. Never load the JSON as a camera profile.

Temperature (Highest Zone) reads zones 0–63 on demand. Each valid sample is also sent to the Pilot log as `THERMAL_V1 zone=7 mc=42125` (42.125 °C); log failure does not suppress the menu reading. Z7 means Linux thermal zone 7, not a specific sensor. No fan changes or background polling. Missing nodes show Unavailable.
Open `pilot/tools/dual-frame.html` in a browser with QEMU running for a preview only. The guides assume a centered 3:2 image in a 4:3 screen.

System Diagnostics → SDB Diagnostics → Log report appends one SDB_DIAG_V1 line to the Pilot log. Export it using the existing SD log export. included=0 refers to the absence of a bridge in this package, not a network service probe. wlan0 is link state, not proof of connectivity. No credentials or addresses are collected.

[实验模块与验收条件](README.md)（仅 Host，不随设备包发布）。
