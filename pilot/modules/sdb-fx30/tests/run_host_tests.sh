#!/usr/bin/env bash
# Host-side startup-gate and Wi-Fi adapter checks for the FX30 SDB port.
set -euo pipefail
MODULE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
UPSTREAM="$(cd "$MODULE_DIR/../../upstream" && pwd)"
CC="${HOST_CC:-gcc}"
TMP="$(mktemp -d /tmp/pilot-sdb-fx30-tests.XXXXXX)"
trap 'rm -rf "$TMP"' EXIT

echo "host compiler: $($CC --version | head -1)"
"$CC" -std=c11 -O2 -g -Wall -Wextra -Werror \
    -DPILOT_MODEL_FX30 \
    -I"$MODULE_DIR" -I"$UPSTREAM/sdk" -I"$UPSTREAM/patch" \
    -I"$UPSTREAM/modules/menu_ui" -I"$UPSTREAM/tools/runtime" \
    "$MODULE_DIR/tests/test_sdb_startup_gate.c" \
    "$UPSTREAM/tools/runtime/pilot_sha256.c" \
    -Wl,--wrap=pthread_create -Wl,--wrap=socket \
    -pthread -ldl -o "$TMP/test_sdb_startup_gate"

SCENARIOS=(
    valid no-byte-reader missing-file missing-token empty-token spaces
    control duplicate missing-psk embedded-nul long-token oversized-file
)
for scenario in "${SCENARIOS[@]}"; do
    "$TMP/test_sdb_startup_gate" "$scenario"
done

echo "SDB FX30 host startup gate: ${#SCENARIOS[@]}/${#SCENARIOS[@]} passed"

"$CC" -std=c11 -O2 -g -Wall -Wextra -Werror \
    -DPILOT_MODEL_FX30 \
    -I"$MODULE_DIR" -I"$UPSTREAM/sdk" -I"$UPSTREAM/patch" -I"$UPSTREAM/tools/runtime" \
    "$MODULE_DIR/tests/test_wifi_adapter.c" \
    -pthread -ldl -o "$TMP/test_wifi_adapter"
"$TMP/test_wifi_adapter"
