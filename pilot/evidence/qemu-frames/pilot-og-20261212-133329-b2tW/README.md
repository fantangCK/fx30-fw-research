# pilot-og-20261212-133329-b2tW puremem QEMU validation

Date: 2026-12-12
Module: `pilot_opengate_qemu.so` sha256 `1869ce4031524aa074732e386d73c11f038b462ecc10d6b5d8533bb1a940922d`

This run was started after a full WSL shutdown. No bootseq file was installed; the first-run wizard was completed through queued interactive keys only. The camera reached the movie shooting screen before `/tmp/pilot-og-apply` was created.

## Evidence highlights

- Apply succeeded: `qemu control apply rc=0`.
- Post-apply state: `mode=1 fmt=7 fps=3 rec25=22 rec24=22 proxy=1 region=1 expo=1`.
- Setter slots were module hooks while enforcement was active (`sh-out-55.txt`).
- Hidden rows used the in-appFw `mov w0,#0; ret` visibility stub; retained rows kept original appFw visibility functions (`sh-out-56.txt`).
- fps violation injection changed fps to 2 (30p); monitor logged `monitor corrected frame rate`; fps cell read back as `03 00 00 00` (`sh-out-58.txt`).
- rec25 violation injection changed rec25 to 16 (100M 4:2:2, invalid for the active 25p bank); monitor logged `monitor corrected 25p quality`; rec25 cell read back as `12 00 00 00` = 18 (`sh-out-60.txt`).
- Stock rollback returned `mode=0`; row visibility and setter slots were restored to appFw addresses (`sh-out-62.txt`).

## Boundary

This validates only the AP-side pure-memory enforcement state machine in QEMU. The QEMU test build deliberately skipped CP/sensor/encoder patch layers. It is not evidence of CP execution, encoder behavior, real recording, or camera-produced files.
