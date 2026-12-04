#!/usr/bin/env python3
"""Package a paired optimized DEBUG candidate without touching a loaded kext or EFI."""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent.parent

def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--reports-dir', type=Path, required=True)
    args = parser.parse_args()
    out = args.output.resolve()
    archive = Path(str(out)+'.zip')
    if out.exists() or archive.exists():
        raise SystemExit('Output exists; choose a new destination to preserve prior deliveries.')

    backend = ROOT/'build/RELEASE'
    front = ROOT/'build/NATIVE-RELEASE'
    metadata = json.loads((backend/'build-config.json').read_text())
    for name, digest in metadata['source_sha256'].items():
        assert sha(ROOT/name) == digest, 'Source changed since build metadata: '+name
    assert sha(backend/'Nfa765Wifi.kext/Contents/MacOS/Nfa765Wifi') == metadata['binary_sha256']
    assert sha(front/'Nfa765Airport.kext/Contents/MacOS/Nfa765Airport') == metadata['native_front_binary_sha256']
    fixtures=ROOT/'tests/fixtures'
    fixture_header=(fixtures/'wcn6855-reg-064.h').read_text()
    for i,entry in enumerate(json.loads((fixtures/'wcn6855-reg-064.json').read_text())):
        binary=fixtures/entry['file']
        assert sha(binary)==entry['sha256'] and binary.stat().st_size==entry['bytes']
        body=re.search(r'captured_reg_'+str(i)+r'\[\] = \{(.*?)\};',fixture_header,re.S)[1]
        assert bytes(int(x,16) for x in re.findall(r'0x([0-9a-f]{2})',body))==binary.read_bytes()
    bundles = [(backend, 'Nfa765Wifi'), (front, 'Nfa765Airport')]
    identities = {}
    for directory, name in bundles:
        bundle = directory/(name+'.kext')
        plist = plistlib.loads((bundle/'Contents/Info.plist').read_bytes())
        assert plist['CFBundleVersion'] == metadata['version']
        for personality in plist['IOKitPersonalities'].values():
            assert personality['NfaBuildConfiguration'] == 'DEBUG'
            assert personality['NfaDebugLogging'] is True
        if name == 'Nfa765Wifi':
            config = plist['IOKitPersonalities']['Nfa765Wifi']
            assert config['NfaDebugMask'] == 2147483648 and config['NfaEnabled'] and config['NfaNativeWifi']
            assert config['CountryName']=='US' and config['Nfa6GHzScan'] is True
        subprocess.run(['codesign','--verify','--strict',str(bundle)], check=True)
        executable = bundle/'Contents/MacOS'/name
        dsym = directory/(name+'.kext.dSYM')
        uuid = subprocess.check_output(['xcrun','dwarfdump','--uuid',str(executable)],text=True).split()[1]
        assert uuid == subprocess.check_output(['xcrun','dwarfdump','--uuid',str(dsym)],text=True).split()[1]
        identities[name] = {'uuid':uuid, 'sha256':sha(executable)}
    with zipfile.ZipFile(backend/'Nfa765Wifi.kext/Contents/Resources/firmware.zip') as z:
        for path in (ROOT.parent/'firmware').rglob('*'):
            if path.is_file():
                assert z.read(str(path.relative_to(ROOT.parent/'firmware'))) == path.read_bytes()

    out.mkdir(parents=True)
    shutil.copytree(ROOT.parent, out/'Source', ignore=shutil.ignore_patterns('build','.git','__pycache__','*.pyc','.DS_Store'))
    for directory, name in bundles:
        shutil.copytree(directory/(name+'.kext'),out/'Drivers'/(name+'.kext'))
        shutil.copytree(directory/(name+'.kext.dSYM'),out/'Symbols'/(name+'.kext.dSYM'))
    (out/'Tools').mkdir()
    shutil.copy2(backend/'nfactl',out/'Tools/nfactl')
    shutil.copy2(backend/'nfatcp',out/'Tools/nfatcp')
    shutil.copy2(ROOT/'tools/nfatxtrace.py',out/'Tools/nfatxtrace.py')
    shutil.copytree(ROOT/'tools/stability-test',out/'Tools/StabilityTest',
                    ignore=shutil.ignore_patterns('__pycache__','*.pyc'))
    (out/'Scripts').mkdir()
    for script in (ROOT/'distribution').glob('*.command'):
        target=out/'Scripts'/script.name
        shutil.copy2(script,target)
        target.chmod(0o755)
    (out/'Docs').mkdir()
    for doc in (ROOT/'distribution').glob('*.md'):
        shutil.copy2(doc,out/'README.md' if doc.name=='README.md' else out/'Docs'/doc.name)
    for name in ['LICENSE','NOTICE.md','NOTICE.upstream.md']:
        shutil.copy2(ROOT/name,out/name)
    reports=out/'Reports'
    reports.mkdir()
    for name in ['build-backend.log','build-native.log','test-compat.log','test-native.log',
                 'test-tcp-debug.log','test-stability-checker.log','check-backend-abi.log',
                 'check-interface-abi.log','check-native-abi.log','check-output-queue-abi.log',
                 'check-interrupt-abi.log','symbols-Nfa765Wifi.json','symbols-Nfa765Airport.json',
                 'check-environment.json','check-firmware.log',
                 'review-064-to-065.patch','linux-layout-review.json','check-source-patch.log',
                 'regression-064.json','regression-064.log','sixghz-064.json','wire-fixtures.json']:
        shutil.copy2(args.reports_dir/name,reports/name)
    for src, name in [(backend/'build-config.json','build-config.json'),
                      (backend/'abi-report.json','backend-abi.json'),
                      (args.reports_dir/'symbols-Nfa765Wifi.json','backend-symbols.json'),
                      (front/'ethernet-interface-abi.json','interface-abi.json'),
                      (front/'output-queue-abi.json','output-queue-abi.json'),
                      (args.reports_dir/'symbols-Nfa765Airport.json','native-symbols.json'),
                      (front/'interrupt-source-abi.json','interrupt-source-abi.json')]:
        shutil.copy2(src,reports/name)
    for name in ['backend-abi.json','interface-abi.json','output-queue-abi.json','backend-symbols.json','native-symbols.json','interrupt-source-abi.json']:
        assert not json.loads((reports/name).read_text())['errors'], name
    assert json.loads((reports/'check-environment.json').read_text())['compatible']
    compat = re.search(r'compat tests: (\d+) checks, 0 failures', (reports/'test-compat.log').read_text())
    assert compat and int(compat[1]) >= 1710
    assert (reports/'test-native.log').read_text().count('tests: OK')==11
    assert 'fuzz tests: OK' in (reports/'test-tcp-debug.log').read_text()
    result={'version':metadata['version'],'variant':'DEBUG','status':'experimental passive 6GHz discovery; SAE/OWE connection not implemented; runtime validation pending',
            'identities':identities,'seam_api':14,'efi_modified':False,
            'source_baseline':'0.6.4 DEBUG','checks':{'compat':int(compat[1]),'native_groups':11},
            'files':{str(p.relative_to(out)):sha(p) for p in sorted(out.rglob('*')) if p.is_file()}}
    (out/'MANIFEST.json').write_text(json.dumps(result,indent=2,ensure_ascii=False)+'\n')
    files={str(p.relative_to(out)):sha(p) for p in sorted(out.rglob('*')) if p.is_file()}
    (out/'SHA256SUMS.txt').write_text(''.join(digest+'  '+name+'\n' for name,digest in files.items()))
    for name, digest in files.items():
        assert sha(out/name)==digest
    with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
        for path in sorted(out.rglob('*')):
            if path.is_file():
                z.write(path,str(path.relative_to(out.parent)))
    with zipfile.ZipFile(archive) as z:
        assert z.testzip() is None
    print(json.dumps({'directory':str(out),'zip':str(archive),'zip_bytes':archive.stat().st_size,
                      'zip_sha256':sha(archive),'identities':identities},indent=2,ensure_ascii=False))

if __name__ == '__main__':
    main()
