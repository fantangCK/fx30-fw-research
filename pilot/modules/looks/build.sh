#!/usr/bin/env bash
set -eu
cd_root="$(cd "$(dirname "$0")/.." && pwd)"
exec bash "$cd_root/build-option.sh" looks "$@"
