# FX30 RAMFX Android — USB installer

Build with `gradlew.bat --offline assembleDebug testDebugUnitTest` and Android SDK 34.
The `formalAssets` task imports the Windows release from `../../ramfx/release/fx30-6.01-ramfx-formal`
into generated assets. The legacy `src/main/assets` directory is not packaged.

## Load (chunked, RAM-only)

1. Offline check of the manifest, every `ramfx-NN.part`, the reassembled `ramfx-menu.so`, the
   trigger and the trigger's embedded module SHA-256. This step does not use USB.
2. USB-OTG: MSC `054C:0E76` -> Sony Service Mode `054C:0336`, PMCA-RE authentication.
3. Read-only known-answer check: the camera's `DeviceInfo.xml` must be the ILME-FX30 6.01 file.
4. Nothing is written if a foreign leftover, `/tmp/jbusy` or a previous RAMFX result is present.
5. Each part is written and read back byte-for-byte; the trigger is written last.
6. Parts and trigger are deleted in the same session, then the camera's trigger/module results
   are read. The load only counts as done with `install TRIGGER_OK` and `install PUBLISHED`.

## Unload / restore and clean

- **Unload / restore** deletes only parts and trigger whose contents still match this release.
  RAMFX itself lives in camera RAM; power the camera OFF to unload the menu. No firmware, PDT or
  setting is modified.
- **Clean scratch** removes matching parts, the trigger, the legacy `stage.so`/`rampatch.result`
  and recognised RAMFX result files (size and SHA-256 are logged first). Foreign files are kept.

## Offline self-test

Tap **离线自检 / Offline self-test** without a camera. It reports missing, reordered, resized or
corrupted parts, wrong model/firmware, checksum mismatches and non-AArch64 ELF headers. This is an
integrity check only: it does not execute the module and cannot prove camera compatibility.

## Boundaries

- 61440-byte part chunk limit (Windows splitter) and 65520-byte single upload bound are separate limits.
- USB bulk transfers are chunked by the transport, not by the file layout.
- Passing offline checks and USB transfer is still not a capture test on the camera.
