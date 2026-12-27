# FX30 SDB port (experimental)

FX30 6.01 port of upstream `pilot_sdb` 0.2.1.  The module provides an authenticated
Sony Debug Bridge on TCP 5555: shell, SD file transfer, AP/CP memory access,
one-shot debug probes, and hot-loadable debug modules.

## Current evidence

Offline FX30 evidence is strong:

- `usr/lib/libWlanResource.so` size 56,464, sha256
  `76fe66f7c763a452c2986514b3485a62791e7750d52ffa89b31b820e4cb9eb91`
- `wlanResource_res` / `sus` / `startWlan` entry words match the upstream hook
  fingerprints, including the `b.ne site+0x94` resume branch shape
- FX30 rootfs contains `/usr/bin/wpa_supplicant`, `/usr/sbin/dhcpcd`,
  `/usr/sbin/iw`, and `/usr/lib/libInfraFsys.so`
- host startup-gate tests: 12/12 passed
- Wi-Fi adapter host checks: passed
- AArch64 build: `pilot_sdb.so`, 77,112 bytes, GLIBC max 2.17

Not yet proven on the camera: actual Wi-Fi driver bring-up, DHCP, suspend/resume,
Fsys runtime visibility, CP/AP memory commands, and debug-module execution.
qemu-user trampoline test files are present but were not run because
`qemu-aarch64` is not installed in the current WSL image.

## Security boundary

SDB traffic is **not encrypted**.  Use only a dedicated phone hotspot or private
test network.  `wifi.conf` contains a random token and must not be committed or
shared.  The deployment defaults are deliberately limited:

- `allow_shell=1`
- `allow_exec=1`
- `allow_reboot=0`
- `fs_scope=pilot`
- `wifi_mode=1` (force the dedicated hotspot configuration)

## Build

```sh
PILOT_FX30_SYSROOT=/path/to/fx30-rootfs bash pilot/modules/sdb-fx30/build.sh
bash pilot/modules/sdb-fx30/tests/run_host_tests.sh
python pilot/modules/sdb-fx30/verify_libwlanresource.py qemu/output/dbg15/lib/libWlanResource.so
```

The build uses a temporary `features.h` shim because Ubuntu 24.04 cross headers
redirect `strtol`/`sscanf` to glibc 2.38+ `__isoc23_*` symbols under `_GNU_SOURCE`;
the FX30 rootfs does not ship development headers and camera glibc is older.

## Why this matters for RAW / OpenGate / Creative Look

SDB does not bypass or repair the CP memory implementation by itself: its
`CPMEM` commands intentionally use the same `PilotCpMemApi`.  Its value is fast,
controlled iteration without repeated card swaps:

1. read CP selectors/tables before and after a menu action;
2. test one exact write and immediate readback;
3. upload one-shot RAMFX-style DMA probe modules with `RUNSO`;
4. pull logs immediately after a hard reboot cycle;
5. hot-load revised AP-side modules while keeping the rest of the card frozen.

Therefore SDB is the control plane for solving the shared CP-write problem, not
proof that the problem is already fixed.
