# RAMFX feature ownership

- `raw.c`: RAW guards, getters, setters and read-back.
- `burst.c`: drive / burst setters, read-back and rollback.
- `fan.c`: FX30 6.01 native fan policy, read-back and session restore. Menu IDs 0x9fd through 0xa00 map to model values 0 through 3. The getter reads policy only, without RPM feedback.
- `og.c`: OG UI-facing mode policy; `../puremem/puremem.c` owns the existing AP engine and recording quality.
- `os.c`: HD OS mode policy and restart latch; `../menu/hd-os.c` owns the camera-only CP transaction.
- `cl.c`: Creative Look selection and QEMU label preview. The camera engine hook is still a stub.
- `../menu/native-menu.c`: menu rows, reference labels, navigation and dispatch only.

The menu supports XAVC S 4K PAL Open Gate at 25p/50p and XAVC HS 4K PAL Open Gate at 50p (4:2:0 10-bit only); it hides unfinished S-I Open Gate work. While OG is active, `og4-native-guard.c` hooks the native format, 4K frame-rate and HS50 quality setters: frame rates other than 25p/50p (including 100p/120p), format changes and HEVC 4:2:2 HS50 quality values are rejected. Set File Format and Rec Frame Rate in Sony's menu. RAMFX checks the native tuple before enabling a profile; it does not select a codec or a frame rate. HS 23.98p remains AP-only and QEMU-only. Use Sony's native De-Squeeze Display for 1.3x.
