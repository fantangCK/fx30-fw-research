# FX30 (ILME-FX30, firmware 6.01) video-mode implementation handoff

**Audience: the implementing agent.** This is the constraint matrix, evidence map, and
trap list for Open Gate / oversampling video modes on the FX30. Everything is
evidence-graded; never upgrade a claim beyond its evidence. Read before writing code:

1. `reference/fx30-open-gate-test/PORT_NOTES.md` — the camera-proven design notes
2. `ramfx/evidence/dev-plan-cl-og.md` — external historical CP reconnaissance reference (not pilot-owned work)
3. `reference/fx30-open-gate-test/AGENTS.md` — loader rules (inviolable)

---

## 1. Feature tiers by evidence

### Tier 1 — camera-proven, implement with confidence

#### 4K Open Gate (3840×2560, 3:2)

- **Proof:** recorded full 3840×2560 on multiple real FX30s, NTSC + PAL, firmware 6.01
  (kit v2, repo issues 2026-11-26/27). Right colours; sensor and stored records AGREE;
  default variant A (`ogsq_fx30_v2`).
- **Frame rates — read this exactly, the evidence has three layers:**
  - **Camera-verified recording: 23.98p (NTSC 24p setting) / 25p (PAL) ONLY.**
    Kit-author guidance verbatim: *"Record in XAVC S 4K at 24p (23.98p), or 25p on a
    PAL camera."*
  - **29.97p/30p and PAL-exact-24.00p: DO NOT RECORD.** The sensor side reads the tall
    window in those modes, but **their encoder is not set up** (kit warning, PORT_NOTES
    line 224 / fx30_apply.py). Offering them = corrupt output. The UI must block them
    until encoder-side evidence exists.
  - Physical ceiling for any future expansion: readout is 2014 line periods, fits 24p
    (4410) and 30p (3528) frames — necessary but NOT sufficient, the encoder is the
    blocker. **50p/60p impossible — never offer.** 120p is a different (HD binning)
    pipeline — out of scope.
- **Codec support:**
  - XAVC S 4K: VERIFIED.
  - XAVC HS 4K: **4:2:2 10-bit settings RESTART the camera at record start** (patch
    gone after restart). **4:2:0 recorded for some testers** — partial, uncharacterized.
    Also seen under v1: restart when File Format was changed to XAVC HS with the patch
    applied. Root cause unknown (encoder descriptor differences in the HS path). Until
    fixed, the UI must steer users to XAVC S; HS is a test-only path.
  - XAVC S-I 4K / DCI: UNTESTED, no data. Do not claim.
- **Patch data source (camera-verified bytes):**
  `reference/fx30-open-gate-test/windows/tools/modding/designs/ogsq_fx30_v2.json`
  (9 CP sites: 2 picture records ~3000 B each, geometry/crop/stream-0/stream-1/LC/readout
  tables, register matrix) + stored drive-parameter records layer (runtime RAM, pointer
  chain: sensor object `0x13bd0d8` → control → `+0x690` → drive-parameter object,
  records base `0x20d93a4` + index × 0x160, NTSC/PAL variants) + AP-side encoder patches
  (`ogfile2560_hs_s_fx30_v2`, 107 sites across libmpr.so and av-cam.bin kernel memory).
- **Reference patch engine** (verify-write-verify-rollback, QEMU-validated):
  `pilot/tools/og-engine.py`.
- **Apply preconditions (from `docs/2-open-gate.md`, enforce in UX):** start in STILL mode;
  XAVC S 4K 24p/25p on PAL; S&Q off; Proxy Recording off; cold boot if OG was previously
  applied; sufficient battery; do not power off or pull battery during the sequence.
- **Gotcha: the power switch is NOT a clean reset.** It removes the image processor's
  part and keeps the encoder's — a half-patched state. Battery pull (~10 s) is the only
  clean reset. First entry to MOVIE can show a 16:9 layout until MENU is opened/closed.
- Long-take/overheat behaviour uncharacterized at any frame rate.

#### 1080p oversampling (HD 50p / 59.94p)

- **Proof:** camera-measured by upstream contributor Gustavo — centre sharpness +32%,
  fine detail +59%, temporal noise −30~38%, zero PTS anomalies (six clips, NTSC).
- **Implementation:** ONLY 4 Thumb-2 instruction patches in CP RAM redirecting the
  HD 59.94p/50p paths from drive mode `0x0B20` (3×3 skipping) to `0x0820` (6K 1:1 readout).
  No sensor/scaler/encoder tables touched. Sites: `0xa7c2b8`, `0xa7c2bc`, `0x46bd9c`,
  `0x46bda0` — two pages, pairs of `MOV.W` immediates `0x4ff43266/0x4ff43261` →
  `0x4ff40266/0x4ff40261`.
- **Frame rates: HD 50p (PAL) / 59.94p (NTSC) paths ONLY.** Other HD frame rates
  unchanged/unproven.
- **Data source:** `reference/fx30-open-gate-test/contrib/fx30-6.01-1080p-oversample/`
  (`expected_sites_1080pos_fx30_v1.h` site table + README with apply/rollback protocol).
- **CRITICAL interaction:** stock sensor window only. If the OG sensor step has widened
  mode `0x0820` to 3968 lines, this helper would select that taller window. **Never
  combine 1080p oversampling with any OG sensor patch — they are mutually exclusive
  states, enforce in the state machine.**

### Tier 2 — designed, NEVER run on any camera: test-before-you-ship

#### 5.7K Open Gate (5760×3840, ~300 Mbps, no B frames)

- Status: complete design in kit (steps K5/K16/K19; designs `og57n_fx30_v1`,
  `og57cp_fx30_v1`, `ogfile57r300m1_fx30_v4`), explicitly **NOT RUN ON ANY FX30** as of
  2026-12. First tester eats the risk.
- Sensor side is byte-identical to the proven 4K OG (same 5952×3968 window/registers).
  Risk concentrates in scaler/encoder path: both encoder cores, I/P frames only (B frames
  repeat frames — A7 IV lesson), the dormant 30.8 MB output buffer (id `0x43f`), Level 6.1.
- Frame rates: unknown; readout math suggests 24/25p ceiling.
- **Hard requirement: do NOT expose in user-facing menus until camera-verified.**
  If a dev-menu entry exists it must be compile-time gated and labelled experimental.

### Tier 3 — do not promise

- **6192×4128 full-resolution recording:** nobody has proven continuous full readout.
  No design exists. Any claim is fabrication.
- **XAVC HS in OG:** broken (Tier 1). Fixing is a research task, not a feature.
- **In-camera OG playback repair** (`avdec8k_fx30_v1`): built from files, never read or
  written on any FX30. Requires av-cam.bin kernel-memory patching with per-core
  instruction-cache synchronisation. Do not promise; treat as research.

---

## 2. Cross-cutting implementation requirements

### 2.1 Frame-rate enforcement is a UX requirement (owner-confirmed)

Unsupported frame-rate/format combos must NOT silently fall back to stock. Acceptable:
- grey out / hide unsupported frame rates while a mode is active, or
- toast + refuse the selection.

Reference pattern: a6700 wildcard `video_mode_menu.h` — dynamic native Movie File Format
label overrides (the file-format menu entry itself displays the active mode, e.g.
"4K OpenGate (24/25p)"). The user must always be able to see which mode is active and
what frame rates it allows. Same enforcement for codec: XAVC HS must be refused while OG
is active until the restart bug is fixed.

### 2.1a UX enforcement - implementation status (2026-12-11)

**Done (framework-portable, no FX30 reversing needed):**
- Toast notifications on every mode transition, incl. the fps/codec restriction
  reminder ("XAVC S 4K 23.98p/25p only") - uses `pilot_canvas_text_set_v1` /
  `pilot_ui_text_show_v1` dlsym fallback chain, silent if absent.
- Mode enum labels in the Pilot menu carry the allowed rates
  ("4K Open Gate (24/25p)", "HD oversample 50/60p").

**NOT done - each is an independent FX30 reversing track (a6700 offsets do NOT transfer):**
1. **RID label overrides** (native File Format menu shows the active mode).
   Framework API exists (`pilot_ui_set_rid_override_v1` in menu_ui). Missing:
   FX30 RID numbers for the five XAVC format entries. FX30 uxc files
   (`/usr/share/app/string_english*.uxc`) are plaintext but contain only an
   incrementing u16 index + text, no RID keys; the RID binding lives in appFw
   or menu-structure binaries. Track: find how appFw references the uxc index
   for the File Format rows, derive RIDs.
2. **Settings read/write** (`read_movie_setting`-equivalent getter/setter
   offsets in FX30 appFw.so). Needed for: apply-time preflight refusal
   (S&Q active, Proxy on, wrong format/fps), forcing format+rate at switch,
   and revert-to-stock on S&Q entry. Track: xref the movie menu enum handlers
   in appFw.so.
3. **Menu item hiding / greying** (upstream patches per-item callback slots at
   fixed appFw offsets). Track: find FX30 movie-menu item table.
4. **XAVC HS hard refusal while OG active** - depends on track 2.

Until tracks 2-4 land, enforcement is advisory-only: toasts + labels + docs.
The user can still select 30p or HS after OG is applied and get corrupt
output or a reboot. This gap must be stated in any release notes.

### 2.2 Mutual exclusion state machine

Modes are mutually exclusive: Stock ↔ 4K OG ↔ 1080p OS ↔ (5.7K experimental).
Reference implementation: pilot upstream `modules/video_modes/pilot_video_modes.c`
(~line 2030, "Mutually-Exclusive State Machine", including UIPC preflight checks and
busy-dialog transitions). Watch for CP table idx3/idx10 and 3:2 VDF collisions.
Every transition goes through Stock first unless a direct transition is proven.
A failed apply must roll back to the exact prior state, not to a guessed stock.

### 2.3 RAM-only discipline

Memory writes only; battery pull restores stock. **No flash writes, no ld.so.preload,
no mounts, no boot persistence, no startup loader.** Loader rules in
`reference/fx30-open-gate-test/AGENTS.md` apply to anything persistent — read them before
even thinking about persistence. Nothing from the SD card is ever executed as code
beyond the pinned, hash-verified module model already established by the Pilot framework
itself.

### 2.4 QEMU validation boundaries

- **QEMU does NOT execute the CP coprocessor.** Video effects (sensor window, scaling,
  encoding, real recording) can only be verified on a real camera.
- QEMU validates: menu logic, option state machine, patch-machinery guards
  (verify-before-write, rollback paths), module loading.
- **QEMU has no CMOS — it cannot record anything.** "Menu shows the mode" is not
  "the mode records". Never present QEMU evidence as recording evidence.
- mm/slab crashes: FIXED 2026-12-11 (initrd/memrsv layout collision, `INITRD_ADDR
  0x500100000` + 8 GiB DDR). If `Exception>` reappears, first check you run the fixed
  `fx30_qemu.py` — do not auto-blame your patch. See `docs/5-qemu.md`.

### 2.5 Coordinate systems — the classic trap

- Kit addresses (`ogsq/outsize` JSONs, all `libJit` payloads) are **true CP physical
  addresses** as used on the real camera.
- The QEMU workspace copy of `cpapp-b.bin` is repacked with a constant **−0x108000
  shift** (the CP image is loaded at base `0x108000` differently). File offsets in the
  QEMU workspace copy ≠ true CP VAs.
- **Never mix the two.** The table generator (`pilot/modules/opengate/gen_fx30_vm_tables.py`)
  already accepts matches at the shifted offset for the QEMU copy — copy that pattern,
  and always verify actual bytes rather than trusting coordinates.

---

## 3. Traps already hit in this project — do not step on them again

1. **Patch timing / runtime copies.** The firmware copies static tables into runtime
   structures at boot and derives state (inhibition flags, reference counts) from them.
   Patching `.rodata` after boot changes nothing visible; patching runtime copies without
   re-running the firmware's own derivation logic leaves stale state. The burst module
   lesson: undo old contribution → patch source AND runtime copies → re-run the original
   derivation. Never zero out inhibition bytes directly — they are reference-counted
   mutual-exclusion state, not booleans.
2. **GLIBC ceiling.** Camera glibc is 2.25; anything referencing GLIBC_2.34+ symbols
   (pthread_create, dlopen, dlsym in modern glibc) fails to load silently. Verified cap:
   **≤ GLIBC_2.17**. Use `.symver` pinning for dlopen/dlclose/dlsym, link with
   `-Wl,-z,max-page-size=0x1000`, no TEXTREL, `-mno-outline-atomics`. Check with
   `objdump -T x.so | grep -o 'GLIBC_2\.[0-9]*' | sort -Vu | tail -1`.
3. **The kit's `libJit` payloads are NOT normal libraries.** They are freestanding
   constructor payloads (`.init_array`, no exports, entry point 0) built for the USB
   service process environment. They need `libsencore.so` symbols (`dmm_alloc`/`dmm_free`/
   `sen_dma_transfer`) which exist in the service process, NOT in `im.elf`. Do not dlopen
   them from a Pilot module. Reusing them in-process requires reimplementing their exact
   execution context — treat them as reference documentation, not as linkable code.
4. **av-cam.bin encoder patches are outside Pilot's cp_mem.** The AP-side encoder layer
   (L19/L20, P29/P30) lives in kernel memory at physical `0x401000000`, accessed via
   `/dev/mem` with cache maintenance. Pilot's `cp_mem` API covers CP RAM only.
   **Bytes-read-back ≠ instructions executing** — code patches need per-core icache
   invalidation. There is currently NO correct in-Pilot write path for these; do not fake
   one. This is why the full 4K OG cannot yet be a pure Pilot module: the encoder side
   (107 sites) has no sanctioned path.
5. **cardspeed is frozen by owner decision** (needs real camera to test; skip). Do not
   resurrect it, do not build/deploy it. Note the upstream design disagrees with our
   RE'd single-site patch (upstream patches two sites incl. `0x103dc8` store-NOP) —
   unresolved, and it stays unresolved until the owner reopens it.
6. **Power switch ≠ reset** (see Tier 1 gotcha). Any state machine must treat
   power-switch off/on as a possibly-half-patched state. Detection beats assumption:
   verify actual bytes at the decision points instead of trusting a remembered mode.
7. **QEMU FAT is 8.3.** Real-card long filenames don't exist in QEMU images
   (`modules.jsn` not `modules.json`; `MENUUI.SO`, `OG.SO`, `HDOS.SO`). The menu_ui /
   loader manifest mismatch cost a full debug cycle: loader reads array-form
   `modules.jsn`, menu_ui writes object-map `modules.json` — the QEMU adaptation
   retargets only menu_ui's read path. Keep it that way.
8. **Don't inject serial/SHX diagnostics while the user explores.** A `pidof` probe once
   crashed busybox into the exception monitor. `pgrep -f qemu-system-aarch64` for
   liveness — plain `pgrep` truncates the long name.
9. **Half-length/short writes.** The verified patch engines write full aligned units
   (64-byte lines for CP, aligned 32-bit words for av-cam) and re-verify whole pages.
   Byte-range writes across page boundaries or without guard checks are how cameras
   brick. Follow the kit's verify-write-verify-rollback exactly: any mismatch → undo
   everything already written, report, stop.
10. **In-camera OG playback can freeze even when recording works.** Inspect MP4 headers
    on a computer; the XML sidecar may still claim 3840×2160. MP4 header dimensions are
    primary evidence, not the menu and not the XML.

---

## 4. Data-source map

| What | Where |
|---|---|
| 4K OG sensor design (proven) | `reference/fx30-open-gate-test/windows/tools/modding/designs/ogsq_fx30_v2.json` (+v2b variant) |
| 4K OG output size | `designs/outsz2560_fx30_v1.json` |
| 4K OG encoder/file side | `designs/ogfile2560_hs_s_fx30_v2.json` (107 sites, av-cam + libmpr) |
| Screen 3:2 layout | `designs/lcd32dsq_fx30_v1.json` (30 words) |
| 5.7K designs (unproven) | `designs/og57n_fx30_v1.json`, `og57cp_fx30_v1.json`, `ogfile57r300m1_fx30_v4.json` |
| 1080p oversample | `reference/fx30-open-gate-test/contrib/fx30-6.01-1080p-oversample/` |
| Playback repair (research) | `designs/avdec8k_fx30_v1.json` + `pilot/modules/opengate/check_playback.py` (offline checker/patcher, not a runtime patch) |
| FX30 CP table generator | `pilot/modules/opengate/gen_fx30_vm_tables.py` → `fx30_vm_tables.h` |
| Patch engine (QEMU-validated) | `pilot/tools/og-engine.py` |
| Mutex state machine reference | `pilot/upstream/modules/video_modes/pilot_video_modes.c` ~line 2030 |
| Menu label/UX reference | a6700 wildcard `video_mode_menu.h` |
| Owner loader rules | `reference/fx30-open-gate-test/AGENTS.md` |
| Apply preconditions | `docs/2-open-gate.md` |

## 5. Definition of done per tier

- **Tier 1 feature ships when:** verify-before-write passes on a stock cold-booted
  camera; apply records in XAVC S 4K at 23.98p (NTSC) / 25p (PAL) with correct MP4
  headers; frame-rate UI demonstrably blocks 29.97p/30p/24.00p-PAL/50p/60p and codec UI
  steers away from HS; put-back restores byte-exact stock; battery pull leaves stock.
  QEMU evidence is required but not sufficient.
- **Tier 2 feature ships when:** all of Tier 1 plus at least one full real-camera
  recording inspected on a computer (resolution, colour, frame integrity).
  Until then it does not appear in any user-visible menu.
- **Tier 3:** no shipping commitment. Research notes only.

*Last updated from evidence available 2026-12-11. If the kit publishes newer camera-run
results (especially XAVC HS or 5.7K), re-grade before implementing.*
