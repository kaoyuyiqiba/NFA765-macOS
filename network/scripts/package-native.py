#!/usr/bin/env python3
"""Package the checked Sequoia native candidate; never load or install it."""
import hashlib, json, pathlib, plistlib, re, shutil, subprocess, zipfile
from check_symbols import verify
ROOT = pathlib.Path(__file__).resolve().parent.parent
PARENT = ROOT.parent
BACK = ROOT / 'build/DEBUG'
FRONT = ROOT / 'build/NATIVE-DEBUG'
STEM = 'Nfa765Wifi-0.4.6-NATIVE-DEBUG-Sequoia-with-firmware'

def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def run(*args):
    return subprocess.run(args, cwd=ROOT, check=True, text=True, capture_output=True)

def uuids(p):
    return re.findall(r'UUID: ([A-Fa-f0-9-]+)', run('dwarfdump', '--uuid', str(p)).stdout)

def main():
    meta = json.loads((BACK / 'build-config.json').read_text())
    assert meta['version'] == '0.4.6' and meta['target_build'] == '24H32'
    for name, expected in meta['source_sha256'].items():
        if sha(ROOT / name) != expected:
            raise RuntimeError('Source changed after build: ' + name)
    bundles = [(BACK, 'Nfa765Wifi'), (FRONT, 'Nfa765Airport')]
    reports = {}
    for base, name in bundles:
        kext = base / (name + '.kext')
        info = plistlib.loads((kext / 'Contents/Info.plist').read_bytes())
        assert info['CFBundleVersion'] == '0.4.6'
        binary = kext / 'Contents/MacOS' / name
        key = 'binary_sha256' if name == 'Nfa765Wifi' else 'native_front_binary_sha256'
        assert sha(binary) == meta[key]
        run('codesign', '--verify', '--strict', str(kext))
        dsym = base / (name + '.kext.dSYM')
        assert uuids(binary) and uuids(binary) == uuids(dsym)
        assert 'DW_TAG_compile_unit' in run('dwarfdump', '--debug-info', str(dsym)).stdout
        symbol_report, raw = verify(kext)
        (base / 'symbol-report.json').write_text(json.dumps(symbol_report, indent=2) + '\n')
        (base / 'kernel-symbols.txt').write_text(raw)
        reports[name] = {'uuid': uuids(binary)[0], 'sha256': sha(binary), 'symbols': symbol_report}
    backend = BACK / 'Nfa765Wifi.kext'
    personality = plistlib.loads((backend / 'Contents/Info.plist').read_bytes())['IOKitPersonalities']['Nfa765Wifi']
    assert personality['NfaEnabled'] and personality['NfaNativeWifi']
    assert personality['IOPCIPrimaryMatch'] == '0x110317cb'
    for p in plistlib.loads((FRONT / 'Nfa765Airport.kext/Contents/Info.plist').read_bytes())['IOKitPersonalities'].values():
        assert p['QwzAirportBuilds'] == ['24H32']
    run('python3', '../scripts/firmware.py', 'verify')
    manifest = json.loads((PARENT / 'firmware/manifest.json').read_text())
    for entry in manifest['files']:
        assert sha(backend / 'Contents/Resources/firmware' / entry['path']) == entry['sha256']
    payload = (backend / 'Contents/MacOS/Nfa765Wifi').read_bytes()
    for name in ['amss', 'm3', 'board-2', 'regdb']:
        assert (PARENT / f'firmware/ath11k/WCN6855/hw2.0/{name}.bin').read_bytes() in payload
    abi = json.loads((BACK / 'abi-report.json').read_text())
    interface_abi = json.loads((FRONT / 'ethernet-interface-abi.json').read_text())
    assert not abi['errors'] and not interface_abi['errors']
    native_abi = (ROOT / 'build/native-abi-sequoia.txt').read_text()
    assert len(re.findall(r'\bOK\s*$', native_abi, re.M)) == 8
    compat = (ROOT / 'build/native-compat-final.txt').read_text()
    match = re.search(r'compat tests: (\d+) checks, 0 failures', compat)
    assert match and int(match[1]) >= 229
    native_tests = (ROOT / 'build/native-tests-sequoia.txt').read_text()
    assert len(re.findall(r'tests: OK', native_tests)) == 6
    # WCL can associate successfully and then leave immediately if one of
    # its mandatory post-association commands still has an Unsupported stub.
    stubs = (ROOT / 'airport/QwzAirportStubs.inc').read_text()
    for command in ['setWCL_LINK_STATE_UPDATE', 'setWCL_LINK_UP_DONE',
                    'getWCL_BSS_INFO', 'getWCL_EXTENDED_BSS_INFO',
                    'setWCL_UPDATE_FAST_LANE', 'getCHANNEL']:
        assert not re.search(r'\b' + command + r'\s*\(', stubs), command + ' is still a stub'
    for script in (ROOT / 'distribution').glob('*.command'):
        run('bash', '-n', str(script))
    # Preserve a reviewable diff against the exact pinned OpenBSD originals.
    patches = []
    for entry in json.loads((ROOT / 'config/openbsd-lock.json').read_text())['files']:
        new = ROOT / 'openbsd' / entry['path']
        if sha(new) == entry['sha256']:
            continue
        old = ROOT / 'upstream/openbsd' / entry['path']
        assert sha(old) == entry['sha256']
        diff = subprocess.run(['diff', '-u', '--label', 'a/' + entry['path'], '--label', 'b/' + entry['path'], str(old), str(new)], capture_output=True, text=True)
        assert diff.returncode == 1
        patches.append(diff.stdout)
    release = PARENT / 'dist' / STEM
    archive = release.parent / (release.name + '.zip')
    if release.exists() or archive.exists():
        raise RuntimeError('Refusing to overwrite an existing candidate')
    release.mkdir(parents=True)
    for base, name in bundles:
        for suffix in ['.kext', '.kext.dSYM']:
            shutil.copytree(base / (name + suffix), release / (name + suffix))
    shutil.copy2(BACK / 'nfactl', release / 'nfactl')
    docs = ['README.md', 'LICENSE', 'NOTICE.md', 'NOTICE.upstream.md']
    for name in docs:
        shutil.copy2(ROOT / name, release / name)
    for script in (ROOT / 'distribution').glob('*.command'):
        shutil.copy2(script, release / script.name)
    source = release / 'Source/network'
    source.mkdir(parents=True)
    for name in ['airport', 'adapter', 'compat', 'kext', 'openbsd', 'scripts', 'config', 'tests', 'tools', 'patches', 'distribution']:
        shutil.copytree(ROOT / name, source / name, ignore=shutil.ignore_patterns('__pycache__', '*.pyc'))
    for name in docs:
        shutil.copy2(ROOT / name, source / name)
    (source / 'patches/local-openbsd.patch').write_text(''.join(patches))
    (release / 'Source/scripts').mkdir()
    shutil.copy2(PARENT / 'scripts/firmware.py', release / 'Source/scripts/firmware.py')
    checks = release / 'Checks'
    checks.mkdir()
    for name in ['native-abi-sequoia.txt', 'native-return-check.txt', 'native-compat-final.txt', 'native-tests-sequoia.txt', 'native-build.log', 'native-backend-final.log', 'native-environment.json']:
        shutil.copy2(ROOT / 'build' / name, checks / name)
    for base, name in bundles:
        for filename in ['kernel-symbols.txt', 'symbol-report.json']:
            shutil.copy2(base / filename, checks / (name + '-' + filename))
    shutil.copy2(BACK / 'build-config.json', checks / 'build-config.json')
    report = {'version': '0.4.6', 'configuration': 'NATIVE-DEBUG', 'target_build': '24H32',
              'bundles': reports, 'ethernet_controller_abi': abi, 'ethernet_interface_abi': interface_abi,
              'current_environment': json.loads((ROOT / 'build/native-environment.json').read_text()),
              'runtime_metaclass_guard': True, 'native_classes_checked': 8, 'compat_asan_checks': int(match[1]), 'sequoia_wire_test_suites': 6,
              'firmware_files_verified': len(manifest['files']), 'firmware_revision': manifest['revision'],
              'native_runtime_verified': False, 'native_connectivity_verified': False,
              'private_mac_supported': False, 'nfa_enabled_default': True, 'native_wifi_default': True,
              'dynamic_loading_supported_in_code': True, 'native_hot_unload_verified': False,
              'signature': 'ad-hoc; macOS approval may require restart', 'efi_modified': False,
              'registration_info_driver_owned': True, 'transition_scan_psk_selection': True,
              'known_good_backup': '0.3.3 DEBUG; Ethernet/HeliPort; WPA2/DHCP/DNS/ping/HTTPS verified locally',
              'limitations': ['New native path is not yet kernel tested', 'Factory MAC only; disable private Wi-Fi address',
                              '2.4/5 GHz a/b/g/n HT; open/WPA2-PSK CCMP only',
                              'No Bluetooth, 6 GHz, ac/ax, WPA3-only, enterprise, P2P or sleep/resume support',
                              'Static ABI checks do not prove all internal wire semantics or runtime stability']}
    (release / 'build-report.json').write_text(json.dumps(report, indent=2) + '\n')
    sums = [f'{sha(p)}  {p.relative_to(release)}' for p in sorted(release.rglob('*')) if p.is_file()]
    (release / 'SHA256SUMS.txt').write_text('\n'.join(sums) + '\n')
    with zipfile.ZipFile(archive, 'w', zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for p in sorted(release.rglob('*')):
            if p.is_file():
                z.write(p, str(p.relative_to(release.parent)))
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
        assert json.loads(z.read(STEM + '/build-report.json'))['native_runtime_verified'] is False
    print(json.dumps({'archive': str(archive), 'bytes': archive.stat().st_size,
                      'sha256': sha(archive), 'bundles': reports,
                      'native_runtime_verified': False}, indent=2))

if __name__ == '__main__':
    main()
