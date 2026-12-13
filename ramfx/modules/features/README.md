# RAMFX feature ownership

- `raw.c`: RAW guards, getters, setters and read-back.
- `burst.c`: drive / burst setters, read-back and rollback.
- `og.c`: OG UI-facing mode policy; `../puremem/puremem.c` owns the existing AP engine and recording quality.
- `os.c`: HD OS mode policy and restart latch; `../menu/hd-os.c` owns the camera-only CP transaction.
- `cl.c`: Creative Look selection and QEMU label preview. The camera engine hook is still a stub.
- `../menu/native-menu.c`: menu rows, reference labels, navigation and dispatch only.

FX30 50p OG, XAVC S-I, playback and de-squeeze remain reference entries; they do not call a write backend.
