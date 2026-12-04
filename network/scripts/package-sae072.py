#!/usr/bin/env python3
"""Package a paired SAE radio candidate; never install or load it."""
from pathlib import Path
import argparse,hashlib,json,plistlib,re,shutil,subprocess,zipfile
ROOT=Path(__file__).resolve().parent.parent
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
def run(*args):return subprocess.check_output(args,cwd=ROOT,text=True)
def main():
 a=argparse.ArgumentParser();a.add_argument('--output',type=Path,required=True);a.add_argument('--reports-dir',type=Path,required=True);v=a.parse_args()
 out=v.output.resolve();reports=v.reports_dir.resolve();archive=Path(str(out)+'.zip')
 assert not out.exists() and not archive.exists(),'Preserve previous delivery; use a new path'
 meta=json.loads((ROOT/'build/RELEASE/build-config.json').read_text());assert meta['version']=='0.7.2'
 for name,digest in meta['source_sha256'].items():assert sha(ROOT/name)==digest,'Source changed: '+name
 assert 'checks, 0 failures' in (reports/'compat-072.log').read_text()
 assert '2292 checks, 0 failures' in (reports/'compat-072.log').read_text()
 assert '985 checks, 0 failures' in (reports/'userclient-072.log').read_text()
 assert (reports/'native-072-tests.log').read_text().count('tests: OK')>=12
 assert '21506 checks, 0 failures' in (reports/'sae-asan-072.log').read_text()
 for n in ['check-environment-072.json','symbols-Nfa765Wifi-072.json','symbols-Nfa765Airport-072.json']:
  assert not json.loads((reports/n).read_text())['errors'],n
 for p in [ROOT/'build/RELEASE/abi-report.json',ROOT/'build/RELEASE/userclient-abi-report.json',* (ROOT/'build/NATIVE-RELEASE').glob('*-abi.json')]:
  assert not json.loads(p.read_text())['errors'],str(p)
 identities={}
 for name,directory,key in [('Nfa765Wifi','RELEASE','binary_sha256'),('Nfa765Airport','NATIVE-RELEASE','native_front_binary_sha256')]:
  b=ROOT/'build'/directory/(name+'.kext');exe=b/'Contents/MacOS'/name
  assert sha(exe)==meta[key];assert plistlib.loads((b/'Contents/Info.plist').read_bytes())['CFBundleVersion']=='0.7.2'
  run('codesign','--verify','--strict',str(b))
  dsym=ROOT/'build'/directory/(name+'.kext.dSYM');uuid=run('xcrun','dwarfdump','--uuid',str(exe)).split()[1]
  assert uuid==run('xcrun','dwarfdump','--uuid',str(dsym)).split()[1]
  identities[name]={'uuid':uuid,'sha256':sha(exe)}
  shutil.copytree(b,out/'Drivers'/(name+'.kext'));shutil.copytree(dsym,out/'Symbols'/(name+'.kext.dSYM'))
 backend=ROOT/'build/RELEASE/Nfa765Wifi.kext'
 with zipfile.ZipFile(backend/'Contents/Resources/firmware.zip') as z:
  for p in (ROOT.parent/'firmware').rglob('*'):
   if p.is_file():assert z.read(str(p.relative_to(ROOT.parent/'firmware')))==p.read_bytes()
 binary=(backend/'Contents/MacOS/Nfa765Wifi').read_bytes()
 for n in ['amss','m3','board-2','regdb']:
  assert (ROOT.parent/f'firmware/ath11k/WCN6855/hw2.0/{n}.bin').read_bytes() in binary
 shutil.copytree(ROOT.parent,out/'Source',ignore=shutil.ignore_patterns('build','.git','__pycache__','*.pyc','.DS_Store'))
 (out/'Tools').mkdir();(out/'Docs').mkdir();(out/'Scripts').mkdir();(out/'Service').mkdir();(out/'Reports').mkdir()
 for d,n in [('RELEASE','nfactl'),('RELEASE','nfatcp'),('AUTH','nfa-authd')]:shutil.copy2(ROOT/'build'/d/n,out/'Tools'/n)
 shutil.copy2(ROOT/'tools/nfatxtrace.py',out/'Tools/nfatxtrace.py')
 for p in (ROOT/'distribution').glob('*.md'):shutil.copy2(p,out/'README.md' if p.name=='README.md' else out/'Docs'/p.name)
 for p in (ROOT/'distribution').glob('*.command'):shutil.copy2(p,out/'Scripts'/p.name)
 shutil.copy2(ROOT/'distribution/org.nfa765.sae-auth.plist',out/'Service/org.nfa765.sae-auth.plist')
 for n in ['LICENSE','NOTICE.md','NOTICE.upstream.md']:shutil.copy2(ROOT/n,out/n)
 names=['build-backend-072.log', 'build-native-072.log', 'compat-072.log', 'native-072-tests.log', 'userclient-072.log', 'sae-072.log', 'sae-asan-072.log', 'check-backend-abi-072.log', 'check-userclient-abi-072.log', 'check-native-abi-072.log', 'check-interface-abi-072.log', 'check-output-queue-abi-072.log', 'check-interrupt-abi-072.log', 'check-environment-072.json', 'security-caps-072.json', 'symbols-Nfa765Wifi-072.json', 'symbols-Nfa765Airport-072.json', 'backup-072.json', 'install-072.json', 'check-oc-072.log', 'review-071-to-072.patch', 'unchanged-sae-provenance.json']
 for n in names:shutil.copy2(reports/n,out/'Reports'/n)
 for p in [ROOT/'build/RELEASE/build-config.json',ROOT/'build/AUTH/sae-build.json',ROOT/'build/AUTH/sae-build-asan.json']:shutil.copy2(p,out/'Reports'/p.name)
 manifest={'version':'0.7.2','configuration':'DEBUG','seam_api':15,'status':'Restore 6 GHz OFDM Supported Rates following Linux mac80211; add association-stage diagnostics; SAE verified on 0.7.1, full connection on 0.7.2 unverified','identities':identities,'service_binary_sha256':sha(out/'Tools/nfa-authd'),'checks':{'compat':2292,'sae_userclient':985,'sae_transport_asan':21506},'files':{str(p.relative_to(out)):sha(p) for p in sorted(out.rglob('*')) if p.is_file()}}
 (out/'MANIFEST.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
 files={str(p.relative_to(out)):sha(p) for p in sorted(out.rglob('*')) if p.is_file()}
 (out/'SHA256SUMS.txt').write_text(''.join(h+'  '+n+'\n' for n,h in files.items()))
 with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=6) as z:
  for p in sorted(out.rglob('*')):
   if p.is_file():z.write(p,str(p.relative_to(out.parent)))
 with zipfile.ZipFile(archive) as z:assert z.testzip() is None
 (Path(str(archive)+'.sha256')).write_text(sha(archive)+'  '+archive.name+'\n')
 print(json.dumps({'directory':str(out),'zip':str(archive),'sha256':sha(archive),'identities':identities},ensure_ascii=False,indent=2))
if __name__=='__main__':main()
