#!/usr/bin/env python3
"""Record exact corresponding sources after the final binary/signature is built."""
import hashlib,json,pathlib,subprocess
root=pathlib.Path(__file__).resolve().parent.parent
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
paths=[]
for name in ['airport','adapter','compat','kext','openbsd','scripts','config','tests','tools','patches','distribution','auth']:
 paths.extend(p for p in (root/name).rglob('*') if p.is_file() and '__pycache__' not in p.parts and p.suffix!='.pyc' and (not ('vendor' in p.parts and 'auth' in p.parts) or p.parent==root/'auth/vendor'))
paths.extend(root/name for name in ['README.md','LICENSE','NOTICE.md','NOTICE.upstream.md'])
base=root/'build/RELEASE';binary=base/'Nfa765Wifi.kext/Contents/MacOS/Nfa765Wifi'
metadata={'version':'0.8.0','variant':'DEBUG','debug_logging':True,'debug_mask':2147483648,'optimization':'-O2','flags':['-g','-fno-omit-frame-pointer','-DNFA_TARGETED_DEBUG','-DNFA_QUIET=1'],'native_tx_capacity':1024,'target_build':subprocess.check_output(['sysctl','-n','kern.osversion'],text=True).strip(),'binary_sha256':sha(binary),'source_sha256':{str(p.relative_to(root)):sha(p) for p in sorted(paths)}}
front=root/'build/NATIVE-RELEASE/Nfa765Airport.kext/Contents/MacOS/Nfa765Airport'
if front.exists(): metadata['native_front_binary_sha256']=sha(front)
(base/'build-config.json').write_text(json.dumps(metadata,indent=2)+'\n')
print('Recorded',len(paths),'source files and final binary SHA256')
