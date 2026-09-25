#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$(readlink -f -- "$0")")"
if [[ -f ../cyclops.sh ]]; then export WOW_ROOT="$(dirname "$PWD")"; fi
exec /usr/bin/python3 desktop.py "$@"
