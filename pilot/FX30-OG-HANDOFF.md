# FX30 (ILME-FX30, firmware 6.01) video-mode implementation handoff

For the implementing agent: this is the constraint matrix and data-source map for
Open Gate / oversampling video modes on the FX30. Everything here is evidence-graded;
do not upgrade any claim beyond its evidence. Read `reference/fx30-open-gate-test/PORT_NOTES.md`
and `ramfx/evidence/dev-plan-cl-og.md` in the same repo before writing code.

## Feature tiers by evidence

### Tier 1 — camera-proven, implement with confidence

**4K Open Gate (3840x2560 3:2)**
- Proof: recorded full 3840x2560 on multiple real FX30s, NTSC+PAL, firmware 6.01 (kit v2, repo issues 2026-11-26/27).
- Frame rates: **23.98p / 24p / 25p / 29.97p ONLY**. Physical ceiling: sensor readout is
  2014 line periods, fits 24p (4410) and 30p (3528) frames. **50p/60p impossible — do not offer.**
  120p is a different (HD binning) pipeline entirely — out of scope.
- Codec support:
  - XAVC S 4K: VERIFIED working.
  - XAVC HS 4K (4:2:2 10-bit): **CAMERA RESTARTS at record start** — currently broken.
    a6700 evidence suggests no fundamental hardware barrier; treat as a fixable bug,
    root cause unknown (encoder descriptor differences in the HS path).
  - XAVC S-I 4K / DCI: UNTESTED, no data.
- Patch data source (camera-verified bytes): `reference/fx30-open-gate-test/windows/tools/modding/designs/ogsq_fx30_v2.json`
  (9 sites: 2 picture records 3000B each, geometry/crop/stream-0/stream-1/LC/readout tables, register matrix).
  Plus stored-records layer and AP-side encoder patches documented in PORT_NOTES.
- Reference patch engine (verify-write-verify-rollback, QEMU-validated): `ramfx/tools/og-engine.py`.
- Gotcha: power switch leaves encoder half-patch resident — battery pull is the only clean reset.
  29.97p verified on NTSC units; long-take/overheat behavior uncharacterized.

**1080p oversampling (HD 50p/59.94p)**
- Proof: camera-measured by upstream contributor Gustavo — center sharpness +32%, fine detail +59%,
  temporal noise -30~38%, zero PTS anomalies (six clips, NTSC).
- Implementation: ONLY 4 Thumb-2 instruction patches redirecting the HD 59.94p/50p paths from
  drive mode 0x0B20 (3x3 skipping) to 0x0820 (6K 1:1 readout). No sensor/scaler/encoder tables touched.
- Frame rates: **HD 50p (PAL) / 59.94p (NTSC) paths only** — other HD frame rates unchanged/unproven.
- Data source: `reference/fx30-open-gate-test/contrib/fx30-6.01-1080p-oversample/`
  (libJit helpers + `expected_sites_1080pos_fx30_v1.h` site table + full README with apply/rollback protocol).

### Tier 2 — designed, NEVER run on any camera: test-before-you-ship

**5.7K Open Gate (5760x3840, ~300Mbps, no B frames)**
- Status: complete design in kit (`open_gate_apply_57`, steps K5/K16/K19; designs og57n/og57cp/ogfile57r300m1),
  explicitly **NOT RUN ON ANY FX30** as of 2026-12. First tester eats the risk.
- Sensor side is byte-identical to the proven 4K OG (same 5952x3968 window/registers).
  Risk concentrates in scaler/encoder path: both encoder cores, I/P frames only (B frames repeat frames — A7 IV lesson),
  uses the camera's dormant 30.8MB buffer, Level 6.1.
- Frame rates: unknown, readout math suggests 24/25p ceiling.
- Do NOT expose in user-facing menus until camera-verified. Mark as experimental.

### Tier 3 — do not promise

- 6192x4128 full-resolution recording: nobody has proven continuous full readout. Impossible to claim.
- XAVC HS in OG: broken, see Tier 1. Fixing it is a research task, not a feature.

## Cross-cutting implementation requirements

1. **Frame-rate enforcement is a UX requirement** (owner-confirmed): unsupported frame-rate/format
   combos must not silently fall back to stock. Options: grey-out/hide unsupported frame rates while
   a mode is active, or toast + refuse. Follow wildcard/a6700's `video_mode_menu.h` pattern
   (dynamic native Movie File Format label overrides — the file-format menu entry itself displays
   the active mode, e.g. "4K OpenGate (24/25/30p)").
2. **Mutual exclusion**: modes are mutually exclusive state machine (reference: pilot upstream
   `modules/video_modes/pilot_video_modes.c` line ~2030; CP table idx3/idx10 and 3:2 VDF collisions).
3. **RAM-only discipline**: memory writes only, battery pull restores stock. No flash writes.
   Loader rules in `reference/fx30-open-gate-test/AGENTS.md` apply to anything persistent.
4. **Validation reality**: QEMU does NOT execute the CP — video effects can only be verified on
   a real camera. QEMU validates menu logic + patch machinery only (already done for og-engine).
5. Coordinate system: kit addresses are TRUE CP physical addresses. The QEMU workspace copy of
   cpapp-b.bin is repacked with a constant -0x108000 shift — never mix the two.

## FX30 sensor mode map quick facts (PORT_NOTES)

- Patched drive modes: 0x820/0x880 (29.97p/25p), 0x8c0 (23.976p/24p), 0x890/0x8d0 (same rates, line length 360, high base ISO).
- All five stock-read the 5952x3348 window from row 406; OG moves the window to 5952x3968 from row 94.
- Record selector 0x73ccde → picture record pair 0xc79440/0xc79ff8 (frame 5976x3356).
- Register matrix at CP VA 0x1038d1c (154 rows x 20 bytes); column map 0x1039938; column 1 = the OG modes.
