#!/bin/bash
set -euo pipefail
base_dir="$(cd "$(dirname "$0")" && pwd)"
exec sudo /usr/bin/python3 "$base_dir/测试.py" "$@"
