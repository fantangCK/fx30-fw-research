# FX30 6.01 Pilot: can pre-capture use USB SSD Photo?

**No, not as a pre-capture writer.** Keep this route unbound. The documented
photo API copies an immutable original **after the normal card save**. The
pre-capture writer receives a buffered frame **to be saved**. There is no
supported per-file card completion and identity handoff between them. Even a
verified SSD and a decodable full-size JPEG do not close that gap.

Reviewed 2026-12-29: working tree based on `9760f5a56baa`, Pilot upstream
`827b900`. The audited `usbssd` manifest was 0.4.0. This includes the modified
README and module entry point and the **untracked** `usbssd_writer.h`,
`usbssd_writer.inc` and `usbssd_photo.inc`, not just the committed sources.

## What the interfaces prove

- [precapture.h](precapture.h) and [pilot_precapture.c](pilot_precapture.c)
  (`Photo`, `freeze_locked`, `drain_locked`): `FX_PRE_QUEUED` freezes the ring.
  The worker calls `FxPhotoWriter(data, bytes, captured_us)` and increments
  `saved` only after the writer returns 1. Neither the timestamp, press ticket,
  `FX_PRE_STORAGE_OK` nor that counter identifies a completed original. Waiting
  for this writer's own success before returning would be circular.
- [USB SSD Photo contract](../usbssd/usbssd_writer.h) and
  [photo provider instructions](../usbssd/README.md): one call per completed
  card file, not per shutter. [photo_valid](../usbssd/usbssd_photo.inc) checks
  names and signatures, not provenance. The provider must prove the source.
  [FX30 storage status](../../docs/usb-ssd-fx30.md) also reports no integrated
  original-completion source or verified stable SSD destination.
- `pilot_precapture_bind_dir_v1` installs an **alternative** private directory
  sink, not a normal card-save notification or an SSD verifier. Do not pass
  the SSD fd to it to bypass consent. The old generic stream writer was
  removed in 0.5.0. The module-scoped file API in
  [pilot.h](../../upstream/patch/pilot.h) supplies neither a camera completion
  event nor an exclusive, verified photo publication operation.

## Integration boundary

**Today:** do not bind `pilot_usbssd_photo_save_v1` behind `FxPhotoWriter`,
attach on speculation, set a storage-ready bit based on a probe, or enable a
menu option programmatically. Leave the current sink, camera storage selection
and user settings unchanged. Do not infer a directory from DCIM, scan for the
newest file, or substitute a preview, buffered JPEG or unrelated post-trigger
photo. Direct SSD-first saving would need a separately documented primary sink.

**If a supported card-completion provider becomes available**, integrate the
following as a secondary copy, separate from pre-capture's commit result:

1. Require an authoritative mapping from a pre-trigger frame to each completed
   original, with a unique file identity, immutable bytes valid through the
   call, and a verified format. Reject missing, stale, duplicate or ambiguous
   matches. Test cancellation, failed card saves and out-of-order completions
   with **zero** copy calls for unconfirmed files.
2. Obtain an explicitly selected, exclusively controlled private directory fd
   (`O_RDONLY|O_DIRECTORY`), keep it open, and call
   `pilot_usbssd_target_v1(fd, &candidate)`. Require success and independent
   confirmation of the entire target, directory, source and safe camera state.
   A probe is not consent. On any unknown or mismatch, stop; never refresh the
   identity silently or select a fallback. On the I/O worker call
   `pilot_usbssd_photo_attach_v1(fd, &confirmed)`; require a nonzero session.
   It starts off. Only the user may enable **USB SSD Photo**.
3. On a serialized I/O worker submit each confirmed original exactly once via
   `pilot_usbssd_photo_save_v1(session, leaf, data, bytes)` (at most 256 MiB).
   Use a unique, case-insensitive-safe leaf per file, e.g. `PRE_<batch>_<file>`
   with unique uppercase ASCII identifiers and the matching `.JPG`, `.ARW` or
   `.HIF` suffix; at most 64 characters total. Never rely on a boot-relative
   timestamp alone. Keep a per-session duplicate guard. The [writer](../usbssd/usbssd_writer.inc)
   creates `<leaf>.part` exclusively and publishes with `RENAME_NOREPLACE`.
   These are the final collision checks, not an existence check before writing.
4. Count only `USBSSD_WRITTEN` as an SSD copy. On any other result report the
   status and stop the batch. Never retry, auto-suffix, overwrite or clean up
   a collision. A `.part` may remain; `USBSSD_UNCERTAIN` may mean the final
   name exists. Require manual inspection. A copy failure does not undo a
   successful card save. Multiple formats are not an atomic group.
5. Before disconnect, mode change, suspend or unload, stop submissions and
   drain the worker. On the worker require `pilot_usbssd_photo_detach_v1`
   to return 1 before releasing ownership. Reverify and require fresh user
   enablement after reconnect, resume, warm boot or cold start. No replay.

## Host results (2026-12-29)

Ubuntu GCC 13.3, C11, `-O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30`, includes
and link flags from [tests/run.sh](../tests/run.sh). Ran only the selected
host cases in a private mount namespace with disposable RAM-backed `/tmp`.
No camera, physical media, firmware image or device deployment was used.

| Fixture | Observed result |
| --- | --- |
| [test_usbssd.c](../tests/test_usbssd.c), default build | PASS. Simulated topology; wrong identity, disabled/stale sessions, bad names and target loss rejected. Synthetic JPG/ARW/HIF copied; 16 MiB + 23 bytes read back in full. Duplicate final name returned `USBSSD_IO` with original intact. Post-publication sync fault returned `USBSSD_UNCERTAIN`. |
| Extra in-memory assertions in the USB fixture, not a repository test | PASS. Wrong directory rejected. Existing `.part` contents and temporary/final symlinks preserved; no redirected write. All three collisions returned `USBSSD_IO`, then `USBSSD_DISABLED`. Final symlink collision left the staged file. |
| [test_precapture.c](../tests/test_precapture.c) and [test_photo.c](../tests/test_photo.c) | PASS. Host ring, worker failure, cancellation, stale sessions, private-directory readback and simulated photo interlocks. No stock ELF supplied. |
| `test_photo` JPEG mode, using the [interop fixture](../tests/test_photo_interop.py) pattern with host Pillow 12.3 | PASS. Three 1920×1280 baseline JPEGs at timestamps 32–34, 48,768 bytes each, identical bytes and decoded pixels. No cancelled or late extras; repeated name rejected. This exercised the private directory, not USB. |

These are independent sink tests. They do not demonstrate a card completion
provider, a pre-capture-to-SSD transfer, or real-media durability.
