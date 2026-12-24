# Proxy-HD OG experiment

`og-proxy-cp.c` is now wired as an **explicit opt-in** path. It remains disabled
by default because the two size-table entries are shared with HD main recording,
and no runtime evidence currently proves that Proxy consumes them.

To rebuild the standalone candidate in the camera build environment:

```bash
RAMFX_OG_PROXY_EXPERIMENT=1 bash ramfx/build-camera.sh /path/to/camera /tmp/ramfx-build
```

This links the guarded transaction into the opt-in `ramfx-menu.so` and enforces
the same GLIBC <= 2.17 check as the production module. The normal build remains
unchanged when the variable is unset. The transaction is committed for both 4K
OG and 5.7K OG only after the Movie pipeline is established (OG mode 4K/5.7K),
i.e. when the 4K OG+PB or 5.7K row is clicked again inside Movie; the selection
step itself only defers, and every later click retries. It is restored before
leaving OG. An unreadable native Proxy state counts as OFF, so no Proxy
toggle is needed to reach the OG menu.

Before any deployment, capture the runtime Proxy path and identify a
Proxy-specific geometry site:

- CP `0x1a46e8` size_x/size_y message;
- `0x46c7d6` branch selection;
- `av-cam` `GetProxyProfile` arguments;
- `libmpr` `SetProxyReadyParam` arguments.

Only after those values identify a Proxy-only site should the candidate be
replaced by a guarded patch and validated in QEMU and on-camera.
