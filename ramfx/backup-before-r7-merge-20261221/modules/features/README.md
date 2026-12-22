# RAMFX feature ownership

- `raw.c`: RAW guards, getters, setters and read-back.
- `burst.c`: drive / burst setters, read-back and rollback.
- `og.c`: OG UI-facing mode policy; `../puremem/puremem.c` owns the existing AP engine and recording quality.
- `os.c`: HD OS mode policy and restart latch; `../menu/hd-os.c` owns the camera-only CP transaction.
- `cl.c`: Creative Look selection and QEMU label preview. The camera engine hook is still a stub.
- `../menu/native-menu.c`: menu rows, reference labels, navigation and dispatch only.

The Recording Setup menu exposes the stock frame-rate choices, including PAL 50p/100p and NTSC 59.94p/119.88p where the stock format table allows them. It calls Sony's native setter and reads the result back. The conservative OG menu still hides unfinished 50p / S-I Open Gate and 3:2 playback work; selecting a stock frame rate does not apply the sensor, output-size, encoder, or screen patches required for OG 50p. HS 23.98p remains AP-only and QEMU-only. Use Sony's native De-Squeeze Display for 1.3x.
