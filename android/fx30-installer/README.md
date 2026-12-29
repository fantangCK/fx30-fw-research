# FX30 RAMFX Android — USB installer

Build with `gradlew.bat --offline assembleDebug testDebugUnitTest` and Android SDK 34.
The `formalAssets` task imports the Windows release from `../../ramfx/release/fx30-6.01-ramfx-formal`
into generated assets. The legacy `src/main/assets` directory is not packaged.

## Local 1.0.8 test APK (not a release)

The default build still packages the 1.0.7 formal assets. To test Still Fan and
PAL HS50 4:2:2 on FX30 6.01, build the camera package on WSL ext4:

```bash
RAMFX_OG4_HS422_LAB=1 bash ramfx/build-package.sh --diagnostics "$CAMERA_ROOT" "$OUT/payload"
```

Copy that entire `payload` directory to `dist/fx30-ramfx-1.0.8/payload` in the
repository. From `android/fx30-installer`, run:

```bat
gradlew.bat --offline -PramfxLab108=true :app:testDebugUnitTest :app:assembleDebug
```

This selects versionCode 15 and separate pinned test digests. The APK keeps the
existing application ID and uses the local debug signing key. Do not load over
Pilot or another active RAMFX session. Check [HS50](../../ramfx/docs/og4-hs422.md)
and [Still Fan](../../ramfx/docs/still-fan.md) for limits and recovery.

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

## GitHub update check

**获取更新 / Check updates** uses the hub4j GitHub SDK against `fantangCK/fx30-fw-research`.
It reads the latest GitHub Release through the SDK, dynamically discovers `.apk` assets instead of
requiring one exact file name, asks the user to choose when several APKs are present, downloads the
selected asset with OkHttp, requires a matching SHA-256 checksum asset/entry, then hands the verified
APK to the Android system installer through `FileProvider`.

Release publishing therefore must include one installable `.apk` asset and a SHA-256 checksum asset.
`SHA256SUMS.txt` remains the preferred name, but the checker also recognises renamed files containing
`sha256`/`checksum` and single-hash `.sha256` files. If several APK variants exist, their purposes must
be clear from the asset names because the app cannot infer variants automatically.
