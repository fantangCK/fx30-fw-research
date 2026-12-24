#!/usr/bin/env bash
# sync-wsl.sh — fast ramfx source sync between the Windows git repo and the
# WSL build copy (/root/ramfx-src).
#
#   tools/sync-wsl.sh              Windows repo  ->  WSL /root/ramfx-src (exact mirror)
#   tools/sync-wsl.sh --reverse    WSL -> Windows repo (additive, no deletes)
#   tools/sync-wsl.sh -n           dry-run either direction
#
# Run it from git-bash on Windows or inside WSL; on Windows it re-enters
# Ubuntu automatically.  Mirror engine: sync-wsl-mirror.py (python3 only,
# no rsync needed).  Text is LF-normalized, every write verified.
set -euo pipefail

WIN_SRC="/mnt/e/ProgramProject/Builder/fx30-fw-search/ramfx"
WSL_SRC="/root/ramfx-src"

case "$(uname -s 2>/dev/null)" in
  MINGW*|MSYS*|CYGWIN*)
    MSYS2_ARG_CONV_EXCL='*' wsl -d Ubuntu -e bash "$WIN_SRC/tools/sync-wsl.sh" "$@"
    exit $?
    ;;
esac

reverse=0; dry=0
for a in "$@"; do
  case "$a" in
    --reverse) reverse=1 ;;
    -n|--dry-run) dry=1 ;;
    *) echo "unknown arg: $a" >&2; exit 2 ;;
  esac
done

if [ "$reverse" = 1 ]; then src="$WSL_SRC"; dst="$WIN_SRC"; else src="$WIN_SRC"; dst="$WSL_SRC"; fi
[ -d "$src" ] || { echo "missing source: $src" >&2; exit 1; }
mkdir -p "$dst"

SRC="$src" DST="$dst" DRY="$dry" DELETE="$((1-reverse))" \
  python3 "$(dirname "$0")/sync-wsl-mirror.py"
