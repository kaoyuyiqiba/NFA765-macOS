#!/bin/bash
# Distribution template: copy to the delivery package's Scripts directory.
set -euo pipefail
script_dir="$(cd "$(dirname "$0")" && pwd)"
package_dir="$(cd "$script_dir/.." && pwd)"
[[ -d "$package_dir/Drivers" ]] || { echo 'Run from the complete delivery package.' >&2; exit 2; }
if [[ ${EUID} -ne 0 ]]; then exec sudo /bin/bash "$script_dir/$(basename "$0")" "$@"; fi
[[ $# -eq 0 || ( $# -eq 2 && $1 == --stage ) ]] || { echo 'Usage: Load-Nfa765-Native-DEBUG.command [--stage /private/var/tmp/nfa765-native.XXXXXX]' >&2; exit 2; }
python3 "$package_dir/Source/network/scripts/check_native_environment.py"
loaded=$(/usr/bin/kmutil showloaded 2>&1)
if [[ "$loaded" == *org.nfa765.Nfa765Wifi* || "$loaded" == *org.nfa765.Nfa765Airport* ]]; then
  echo 'NFA765 is already loaded. Keep the current connection; this script never unloads or replaces an active driver.' >&2
  echo 'For a separate trial boot, follow Docs/测试与回退.md. An OC-loaded driver cannot be replaced merely by approving another copy.' >&2
  exit 3
fi
if [[ $# -eq 2 ]]; then
  stage="$2"
  [[ "$stage" == /private/var/tmp/nfa765-native.* && -d "$stage" ]] || exit 2
else
  stage=$(/usr/bin/mktemp -d /private/var/tmp/nfa765-native.XXXXXX)
  for bundle in Nfa765Wifi Nfa765Airport; do
    /usr/bin/ditto "$package_dir/Drivers/$bundle.kext" "$stage/$bundle.kext"
  done
  /usr/sbin/chown -R root:wheel "$stage"
  /bin/chmod -R go-w "$stage"
fi
for bundle in Nfa765Wifi Nfa765Airport; do
  /usr/bin/codesign --verify --strict "$stage/$bundle.kext"
  [[ $(/usr/libexec/PlistBuddy -c 'Print :CFBundleVersion' "$stage/$bundle.kext/Contents/Info.plist") == 0.7.6 ]] || exit 2
done
echo "Staged: $stage"
echo "If macOS requires approval/restart, reuse this exact path: --stage '$stage'"
set +e
/usr/bin/kmutil load -p "$stage/Nfa765Airport.kext" -p "$stage/Nfa765Wifi.kext"
result=$?
set -e
if [[ $result -eq 27 ]]; then
  echo 'Approve in System Settings > Privacy & Security. Administrator password cannot grant this approval.' >&2
elif [[ $result -eq 28 ]]; then
  echo 'macOS requires a restart. No restart has been scheduled.' >&2
fi
exit "$result"
