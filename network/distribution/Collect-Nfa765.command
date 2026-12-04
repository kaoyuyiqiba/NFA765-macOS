#!/bin/bash
set -euo pipefail
package_dir="$(cd "$(dirname "$0")/.." && pwd)"
out="$package_dir/Nfa765-logs-$(date +%Y%m%d-%H%M%S)"
mkdir "$out"
/usr/bin/sw_vers > "$out/system.txt"
/usr/sbin/sysctl kern.osversion kern.version >> "$out/system.txt"
/usr/bin/kmutil showloaded > "$out/loaded-kexts.txt" 2>&1 || true
python3 "$package_dir/Source/network/scripts/check_native_environment.py" > "$out/native-environment.json" 2>&1 || true
/usr/sbin/ioreg -r -c Nfa765Wifi -l -w 0 > "$out/controller.txt"
/usr/sbin/ioreg -r -c QwzAirport -l -w 0 > "$out/native-controller.txt"
/sbin/ifconfig -a > "$out/interfaces.txt"
/usr/sbin/system_profiler SPAirPortDataType > "$out/native-wifi.txt"
"$package_dir/Tools/nfactl" info > "$out/driver-info.txt" 2>&1 || true
"$package_dir/Tools/nfactl" phy > "$out/phy.json" 2>&1 || true
"$package_dir/Tools/nfactl" status > "$out/station.txt" 2>&1 || true
/usr/bin/log show --last 15m --style compact --predicate 'eventMessage CONTAINS[c] "Nfa765" OR eventMessage CONTAINS[c] "qwx0" OR eventMessage CONTAINS[c] "QwzAirport"' > "$out/system-log.txt" 2>&1 || true
"$package_dir/Tools/nfactl" sixghz > "$out/sixghz.json" 2>&1 || true
python3 - "$out" <<'PY' || true
import pathlib, plistlib, subprocess, sys
out = pathlib.Path(sys.argv[1])
nodes = plistlib.loads(subprocess.check_output(['/usr/sbin/ioreg','-a','-r','-c','IOPCIDevice','-l']))
def visit(items):
    for node in items:
        log = node.get('QwzLog')
        if isinstance(log, str):
            (out/'pci-qwzlog.txt').write_text(log)
        visit(node.get('IORegistryEntryChildren', []))
visit(nodes)
PY
echo "Saved: $out (contains SSIDs, MACs and local IP addresses; no password collection)"
