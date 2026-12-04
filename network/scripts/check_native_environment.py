#!/usr/bin/env python3
"""Check the stock kernel ABI and the matching native user-space Wi-Fi stack."""
import json, pathlib, plistlib, re, struct, subprocess, sys, uuid
EXPECTED = {
    'com.apple.iokit.IOSkywalkFamily': '70DFAA8E-E369-3417-B6FD-B19FB6D5D49B',
    'com.apple.iokit.IO80211Family': '13D3592A-A6BE-35E7-984C-0ACD90A76356',
    'com.apple.iokit.IONetworkingFamily': '5D3F11B8-802B-3860-8A36-E9334980A117',
}

def inspect_userspace():
    framework = pathlib.Path('/System/Library/PrivateFrameworks/IO80211.framework/Versions/A')
    shim = framework / 'IO80211'
    old = framework / 'IO80211Old.dylib'
    manifest = pathlib.Path('/System/Library/CoreServices/OpenCore-Legacy-Patcher.plist')
    patches = []
    if manifest.exists():
        info = plistlib.loads(manifest.read_bytes())
        patches = [k for k, v in info.items() if isinstance(v, dict)]
    # OCLP's Modern Wireless Common shim reexports the Ventura implementation.
    # Checking only loaded kext UUIDs misses this independently installed patch.
    reexports_old = shim.is_file() and b'IO80211Old.dylib' in shim.read_bytes()
    legacy = old.exists() or reexports_old
    return {'legacy_io80211_dylib_present': old.exists(),
            'io80211_shim_reexports_legacy': reexports_old,
            'oclp_system_patchsets': patches,
            'native_userspace_compatible': not legacy}

def collection_uuids(path):
    data = pathlib.Path(path).read_bytes()
    def commands(at):
        count = struct.unpack_from('<I', data, at + 16)[0]
        p = at + 32
        for _ in range(count):
            cmd, size = struct.unpack_from('<II', data, p)
            if size < 8: raise ValueError('Invalid Mach-O command')
            yield cmd, p
            p += size
    found = {}
    for cmd, p in commands(0):
        if cmd != 0x80000035: continue
        _, offset, string_offset = struct.unpack_from('<QQI', data, p + 8)
        end = data.index(b'\0', p + string_offset)
        bundle = data[p + string_offset:end].decode()
        if bundle not in EXPECTED: continue
        for child_cmd, child_p in commands(offset):
            if child_cmd == 0x1b:
                found[bundle] = str(uuid.UUID(bytes=data[child_p + 8:child_p + 24])).upper()
    return found

def inspect():
    build = subprocess.check_output(['/usr/sbin/sysctl', '-n', 'kern.osversion'], text=True).strip()
    result = subprocess.run(['/usr/bin/kmutil', 'showloaded'], capture_output=True, text=True, check=True)
    loaded = {}
    for line in result.stdout.splitlines():
        m = re.search(r'\s(\S+)\s+\([^)]*\)\s+([A-Fa-f0-9-]{36})\s', line)
        if m: loaded[m[1]] = m[2].upper()
    disk = collection_uuids('/System/Library/KernelCollections/BootKernelExtensions.kc')
    errors = []
    userspace = inspect_userspace()
    if not userspace['native_userspace_compatible']:
        errors.append('OCLP legacy user-space IO80211 framework is active on disk; native WCL scans/joins require the stock Sequoia framework')
    if build != '24H32': errors.append('macOS build is not allowlisted: ' + build)
    for bundle, expected in EXPECTED.items():
        if disk.get(bundle) != expected:
            errors.append('On-disk ABI source changed: ' + bundle)
        if bundle in loaded and loaded[bundle] != expected:
            errors.append('Loaded framework differs from checked stock ABI: ' + bundle)
    if 'com.apple.iokit.IO80211FamilyLegacy' in loaded:
        errors.append('IO80211FamilyLegacy is loaded; disable the old DW1560 Wi-Fi stack first')
    return {'target_build': build, 'expected_framework_uuids': EXPECTED,
            'disk_framework_uuids': disk,
            'loaded_framework_uuids': {k: v for k, v in loaded.items() if k in EXPECTED or k == 'com.apple.iokit.IO80211FamilyLegacy'},
            'userspace_wifi': userspace,
            'compatible': not errors, 'errors': errors,
            'remedy': 'Disable old DW1560 Wi-Fi injection and IOSkywalk block in OpenCore. If the legacy user-space shim is present, back up and revert the OCLP wireless root patches with the patcher, then reboot and rerun this check. Do not hot-unload IOSkywalk.' if errors else None}

if __name__ == '__main__':
    report = inspect()
    print(json.dumps(report, indent=2))
    sys.exit(0 if report['compatible'] else 4)
