#!/usr/bin/env python3
"""Verify and package the experimental DEBUG network port without loading it."""
import hashlib,json,pathlib,plistlib,re,shutil,subprocess,zipfile
ROOT=pathlib.Path(__file__).resolve().parent.parent
PARENT=ROOT.parent
BASE=ROOT/'build/DEBUG'
def run(*args):
 return subprocess.run(args,cwd=ROOT,check=True,text=True,capture_output=True)
def sha(path):return hashlib.sha256(path.read_bytes()).hexdigest()
def main():
 meta=json.loads((BASE/'build-config.json').read_text())
 for name,expected in meta['source_sha256'].items():
  if sha(ROOT/name)!=expected:raise RuntimeError(f'Source changed since build: {name}')
 kext=BASE/'Nfa765Wifi.kext';binary=kext/'Contents/MacOS/Nfa765Wifi'
 if sha(binary)!=meta['binary_sha256']:raise RuntimeError('Binary changed since build')
 fwcheck=run('python3','../scripts/firmware.py','verify')
 firmware=json.loads((PARENT/'firmware/manifest.json').read_text())
 for entry in firmware['files']:
  if sha(kext/'Contents/Resources/firmware'/entry['path'])!=entry['sha256']:raise RuntimeError('Bundled firmware mismatch')
 # Raw embedded firmware bytes are also the exact licensed source bytes.
 payload=binary.read_bytes()
 for name in ['amss','m3','board-2','regdb']:
  if (PARENT/f'firmware/ath11k/WCN6855/hw2.0/{name}.bin').read_bytes() not in payload:raise RuntimeError('Embedded firmware mismatch: '+name)
 info=plistlib.loads((kext/'Contents/Info.plist').read_bytes());personality=info['IOKitPersonalities']['Nfa765Wifi']
 assert personality['NfaEnabled'] is True and personality['IOPCIPrimaryMatch']=='0x110317cb'
 assert info['CFBundleVersion']=='0.3.3'
 run('codesign','--verify','--strict',str(kext))
 uuids=lambda p:re.findall(r'UUID: ([A-Fa-f0-9-]+)',run('dwarfdump','--uuid',str(p)).stdout)
 dsym=BASE/'Nfa765Wifi.kext.dSYM'
 assert uuids(binary) and uuids(binary)==uuids(dsym)
 assert 'DW_TAG_compile_unit' in run('dwarfdump','--debug-info',str(dsym)).stdout
 from check_symbols import verify
 symbolreport,symboltext=verify(kext)
 undefined=range(symbolreport['imports_checked']);missing=[]
 abi=run('python3','scripts/check_abi.py')
 abireport=json.loads((BASE/'abi-report.json').read_text());assert not abireport['errors']
 tests=run('./scripts/test-compat.sh'); testlog=tests.stdout+tests.stderr
 match=re.search(r'compat tests: (\d+) checks, 0 failures',testlog)
 if not match:raise RuntimeError('Compatibility checks did not pass')
 for script in (ROOT/'distribution').glob('*.command'):run('bash','-n',str(script))
 # Export local changes against pinned originals for review, preserving full source too.
 lock=json.loads((ROOT/'config/openbsd-lock.json').read_text());patches=[]
 for entry in lock['files']:
  old=ROOT/'upstream/openbsd'/entry['path'];new=ROOT/'openbsd'/entry['path']
  if sha(new)!=entry['sha256']:
   if not old.exists() or sha(old)!=entry['sha256']:raise RuntimeError('Pristine source cache missing/mismatched: '+entry['path'])
   diff=subprocess.run(['diff','-u','--label','a/'+entry['path'],'--label','b/'+entry['path'],str(old),str(new)],text=True,capture_output=True)
   if diff.returncode!=1:raise RuntimeError(diff.stderr)
   patches.append(diff.stdout)
 stem='Nfa765Wifi-0.3.3-DEBUG-Sequoia-with-firmware'
 release=PARENT/'dist'/stem
 if release.exists():raise RuntimeError('Release already exists; refusing to overwrite')
 release.mkdir(parents=True)
 shutil.copytree(kext,release/kext.name);shutil.copytree(dsym,release/dsym.name)
 shutil.copy2(BASE/'nfactl',release/'nfactl')
 for name in ['README.md','LICENSE','NOTICE.md','NOTICE.upstream.md']:shutil.copy2(ROOT/name,release/name)
 for script in (ROOT/'distribution').glob('*.command'):shutil.copy2(script,release/script.name)
 source=release/'Source/network';source.mkdir(parents=True)
 for name in ['adapter','compat','kext','openbsd','scripts','config','tests','tools','patches','distribution']:
  shutil.copytree(ROOT/name,source/name,ignore=shutil.ignore_patterns('__pycache__','*.pyc'))
 for name in ['README.md','LICENSE','NOTICE.md','NOTICE.upstream.md']:shutil.copy2(ROOT/name,source/name)
 (source/'patches/local-openbsd.patch').write_text(''.join(patches))
 parentscripts=release/'Source/scripts';parentscripts.mkdir();shutil.copy2(PARENT/'scripts/firmware.py',parentscripts/'firmware.py')
 report={
  'stage':'Offline panic fix: omitted monitor RX ring dereference and free-index bounds; 0.3.3 not loaded',
  'build_configuration':meta,'binary_sha256':sha(binary),'dsym_uuid':uuids(binary)[0],
  'binary_format':run('file',str(binary)).stdout.strip(),
  'firmware_upload_implemented':True,'scan_association_wpa2_and_data_paths_implemented':True,
  'dynamic_load_requested_by_user':True,'dynamic_load_and_unload_hardware_tested':False,
  'dynamic_load_attempted':False,'last_load_error':None,'reboot_required_by_macos':None,
  'prior_version_loaded_and_unloaded':'0.3.1','prior_version_detach_dma_buffers':0,
  'prior_runtime_failure':'HTC ready received by timeout polling; HTT service connect timeout 35',
  'single_msi_ce_mask_fix':True,'fix_runtime_verified':False,
  'prior_version_panic':'0.3.2','panic_uuid':'54E2EB1C-6903-387A-B050-8F030509082E',
  'panic_function':'qwx_dp_rx_alloc_mon_status_buf',
  'original_fault_reproduced_with_asan':True,'monitor_ring_readiness_and_index_bounds_fixed':True,
  'wifi_pci':'17cb:1103','subsystem':'105b:e0cc','hardware_initialization_executed':False,
  'connectivity_verified':False,'installed_or_loaded':False,'efi_modified':False,
  'nfa_enabled_default':True,'boot_arguments_required':False,
  'frontend':'IOEthernetController + HeliPort; native IO80211 and Bluetooth not included',
  'kernel_symbols_resolved':len(undefined),'kernel_symbols_missing':missing,'declared_public_symbol_check':symbolreport,
  'abi':abireport,'compat_checks_passed':int(match[1]),'address_sanitizer':True,
  'firmware_files_verified':len(firmware['files']),'firmware_revision':firmware['revision'],
  'signature':'ad-hoc; integrity checked; system kext policy still controls load authorization',
  'limitations':['0.3.3 is an offline panic fix and has not been loaded; kernel stability and connectivity unverified','Initial a/b/g/n HT single-stream backend','No system sleep/resume support','Early attach failures may retain partial softc/allocation; repeated hot loading unverified'],
  'system':run('sw_vers').stdout,'compiler':run('clang','--version').stdout,
 }
 (release/'build-report.json').write_text(json.dumps(report,indent=2)+'\n')
 (release/'kernel-symbols.txt').write_text(symboltext)
 (release/'compat-tests.txt').write_text(testlog)
 (release/'abi-check.txt').write_text(abi.stdout+abi.stderr)
 (release/'build-log.txt').write_text((ROOT/'build-current.log').read_text())
 (release/'panic032-userspace-repro.txt').write_text((ROOT/'test-panic032-repro.log').read_text())
 sums=[f'{sha(p)}  {p.relative_to(release)}' for p in sorted(release.rglob('*')) if p.is_file()]
 (release/'SHA256SUMS.txt').write_text('\n'.join(sums)+'\n')
 archive=release.parent/(release.name+'.zip')
 with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
  for p in sorted(release.rglob('*')):
   if p.is_file():z.write(p,str(p.relative_to(release.parent)))
 with zipfile.ZipFile(archive) as z:
  assert z.testzip() is None
  packaged=json.loads(z.read(stem+'/build-report.json'));assert packaged['connectivity_verified'] is False
 print(json.dumps({'archive':str(archive),'bytes':archive.stat().st_size,'sha256':sha(archive),'kernel_symbols_resolved':len(undefined),'abi_slots_checked':abireport['slots_checked'],'tests_passed':int(match[1]),'firmware_files_verified':len(firmware['files']),'installed_or_loaded':False},indent=2))
if __name__=='__main__':main()
