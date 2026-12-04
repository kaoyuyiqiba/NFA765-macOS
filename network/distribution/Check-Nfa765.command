#!/bin/bash
set -euo pipefail
package_dir="$(cd "$(dirname "$0")/.." && pwd)"
/usr/bin/kmutil showloaded | /usr/bin/awk '/org.nfa765.Nfa765/ {print}'
/usr/sbin/ioreg -r -c QwzAirport -l -d 1
/usr/sbin/system_profiler SPAirPortDataType
"$package_dir/Tools/nfactl" phy || true
echo 'Native mode: nfactl phy is read-only; use the Wi-Fi menu or wdutil for system information.'

"$package_dir/Tools/nfactl" flow || true
"$package_dir/Tools/nfactl" queue || true
"$package_dir/Tools/nfactl" native || true

"$package_dir/Tools/nfactl" sixghz || true
