#!/usr/bin/env bash
# Only an offline Unicorn test image. No target firmware or camera access.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
clang --target=armv7a-none-eabi -mthumb -mfloat-abi=soft -Oz -ffreestanding \
    -Wall -Wextra -Werror -c lcdcal_thumb.c -o "$tmp/entry.o"
cat > "$tmp/layout.ld" <<'LD'
SECTIONS {
    . = 0x2100000;
    .text : { *(.text.entry) *(.text*) *(.rodata*) }
    /DISCARD/ : { *(.ARM.exidx*) }
}
ASSERT(replay_filter == 0x2100001, "unexpected test entry")
LD
ld.lld --oformat=binary -T "$tmp/layout.ld" -o "$tmp/replay.bin" "$tmp/entry.o"
cat "$tmp/replay.bin"
