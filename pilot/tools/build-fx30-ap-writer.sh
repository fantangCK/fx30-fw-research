#!/usr/bin/env bash
# Compatibility entry point for AP-only builds.
set -euo pipefail
exec bash "$(dirname "$0")/build-fx30-framework.sh" --ap-only
