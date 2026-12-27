#!/usr/bin/env bash
# Execute the FX30 SDB suspend/resume stubs under qemu-user.
set -euo pipefail
MODULE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UPSTREAM="$(cd "$MODULE_DIR/../../upstream" && pwd)"
CC="${AARCH64_CC:-aarch64-linux-gnu-gcc}"
QEMU="${QEMU_AARCH64:-qemu-aarch64}"
QEMU_LIB="${QEMU_LIB:-/usr/aarch64-linux-gnu}"
TMP="$(mktemp -d /tmp/pilot-sdb-fx30-qemu.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT
command -v "$CC" >/dev/null 2>&1 || { echo "need $CC" >&2; exit 1; }
command -v "$QEMU" >/dev/null 2>&1 || { echo "need $QEMU" >&2; exit 1; }
[ -e "$QEMU_LIB/lib/libc.so.6" ] || { echo "need AArch64 user-mode libc at $QEMU_LIB/lib" >&2; exit 1; }

"$CC" -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30     -I"$MODULE_DIR" -I"$UPSTREAM/sdk" -I"$UPSTREAM/patch"     "$MODULE_DIR/tests/test_wifi_trampoline_aarch64.c"     -o "$TMP/test_wifi_trampoline_aarch64"
"$QEMU" -L "$QEMU_LIB" "$TMP/test_wifi_trampoline_aarch64"

"$CC" -shared -nostdlib -fPIC -Wl,-soname,libWlanResource.so     -Wl,--build-id=none -Wl,--no-undefined     "$MODULE_DIR/tests/mock_libwlanresource.S"     -o "$TMP/libWlanResource.so"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -DPILOT_MODEL_FX30     -I"$MODULE_DIR" -I"$UPSTREAM/sdk" -I"$UPSTREAM/patch"     "$MODULE_DIR/tests/test_wifi_hook_install_aarch64.c"     -ldl -o "$TMP/test_wifi_hook_install_aarch64"
"$QEMU" -L "$QEMU_LIB" "$TMP/test_wifi_hook_install_aarch64" "$TMP/libWlanResource.so"
