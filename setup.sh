#!/usr/bin/env bash
# Linux: ./setup.sh [ROM.sfc] [options]      ./setup.sh --help
root=$(cd "$(dirname "$(readlink -f "${BASH_SOURCE[0]}")")" && pwd)
for p in python3 python3.14 python3.13 python3.12 python3.11 python3.10; do
    if command -v "$p" >/dev/null && "$p" -c 'import sys; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
        exec "$p" "$root/tools/setup.py" "$@"
    fi
done
echo "Python 3.10 or newer is missing.  Mint / Ubuntu / Debian:  sudo apt install python3 python3-venv" >&2
exit 1
