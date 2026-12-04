#!/bin/bash
# Install the userspace SAE service only; no kext load or restart.
set -euo pipefail
package_dir="$(cd "$(dirname "$0")/.." && pwd)"
[[ -f "$package_dir/MANIFEST.json" && -f "$package_dir/Tools/nfa-authd" ]] || exit 2
if [[ ${EUID} -ne 0 ]]; then exec sudo /bin/bash "$0" "$@"; fi
python3 - "$package_dir" <<'PY'
import sys,json,hashlib
from pathlib import Path
p=Path(sys.argv[1]);m=json.loads((p/'MANIFEST.json').read_text())
assert m['version']=='0.7.6'
assert hashlib.sha256((p/'Tools/nfa-authd').read_bytes()).hexdigest()==m['service_binary_sha256']
PY
helper=/Library/PrivilegedHelperTools/org.nfa765.nfa-authd
plist=/Library/LaunchDaemons/org.nfa765.sae-auth.plist
if [[ -e "$helper" || -e "$plist" ]]; then
  echo 'Service files already exist. Review/back up the installed service before replacing it.' >&2
  exit 3
fi
/usr/bin/install -d -o root -g wheel -m 755 /Library/PrivilegedHelperTools
/usr/bin/install -d -o root -g wheel -m 700 /Library/Logs/NFA765
/usr/bin/install -o root -g wheel -m 755 "$package_dir/Tools/nfa-authd" "$helper"
/usr/bin/install -o root -g wheel -m 644 "$package_dir/Service/org.nfa765.sae-auth.plist" "$plist"
"$helper" --check-memory
/bin/launchctl bootstrap system "$plist"
echo 'SAE service installed. It waits for a compatible driver; no restart was scheduled.'
