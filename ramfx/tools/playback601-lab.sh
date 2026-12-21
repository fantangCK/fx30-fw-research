#!/bin/bash
set -eu
cd "$(dirname "$0")"
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
aarch64-linux-gnu-as playback601-lab.S -o "$d/code.o"
aarch64-linux-gnu-ld -Ttext=0xd00000 -e compare_og \
  --defsym cmp_resume=0x17febc --defsym validator_uhd=0x22233c \
  --defsym validator_resume=0x222360 --defsym format_uhd=0x115dc0 \
  --defsym format_resume=0x115d6c --defsym aspect_uhd=0x23e180 \
  --defsym aspect_resume=0x23e0f4 "$d/code.o" -o "$d/code"
aarch64-linux-gnu-objcopy -O binary -j .text "$d/code" "$d/code.bin"
cat "$d/code.bin"
