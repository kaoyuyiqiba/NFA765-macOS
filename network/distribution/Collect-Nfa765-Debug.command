#!/bin/bash
set -euo pipefail
package_dir="$(cd "$(dirname "$0")/.." && pwd)"
exec python3 "$package_dir/Tools/StabilityTest/诊断.py" --seconds 300 --interval 1
