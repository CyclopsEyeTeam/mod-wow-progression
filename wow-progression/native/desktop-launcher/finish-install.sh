#!/bin/bash
set -euo pipefail
here="$(cd -- "$(dirname -- "$0")" && pwd)"
bash "$1" --install-dir "$2"
python3 "$here/install.py" "$2"
sudo python3 "$here/setup-system.py" "$2"
