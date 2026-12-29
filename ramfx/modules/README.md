# RAMFX feature sets

[RAMFX guide](../README.md) · [Build and recovery rules](../../docs/12-ramfx-maintenance.md)

- [menu/](menu/): native menu layout, actions, rendering and service lifecycle. Use [build-camera.sh](../build-camera.sh) for the active source list.
- `adc14/`: ADC14 selector, parameter and sensor diagnostics.
- `raw/`: RAW target and read-back policy.
- `capture/`: burst, quality, record setup and shared still ABI.
- `camera/`: fan, OG and HD-OS policy helpers.
- `creative-look/`: Creative Look data, engine and UI glue.
- `features.h`: shared declarations; keep this file at the feature root.
