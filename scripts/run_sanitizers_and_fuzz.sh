#!/usr/bin/env bash
set -euo pipefail

# Thin wrapper forwarding to scripts/run_sanitizers_and_fuzz.py for backwards compatibility.
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "${SCRIPT_DIR}/run_sanitizers_and_fuzz.py" "$@"
