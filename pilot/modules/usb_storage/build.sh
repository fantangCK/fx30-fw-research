#!/usr/bin/env bash
set -euo pipefail
exec bash "$(dirname "$0")/../common/build.sh" usb_storage "$@"
