#!/usr/bin/env python3
"""Require every import to have a provider in declared, non-private libraries."""
import json,pathlib,plistlib,re,subprocess
ROOT=pathlib.Path(__file__).resolve().parent.parent

def verify(kext):
 kext=pathlib.Path(kext)
 info=plistlib.loads((kext/'Contents/Info.plist').read_bytes())
 declared=set(info['OSBundleLibraries'])
 forbidden=sorted(x for x in declared if x in {'com.apple.kpi.private','com.apple.kernel'} or 'private' in x.lower())
 if forbidden:raise RuntimeError(f'Forbidden private library dependencies: {forbidden}')
 binary=kext/'Contents/MacOS'/info['CFBundleExecutable']
 imports=set(subprocess.check_output(['nm','-u',str(binary)],text=True).splitlines())
 result=subprocess.run(['kmutil','libraries','-p',str(kext),'--onedef-symbols','--multdef-symbols','--undef-symbols','--unsupported'],capture_output=True,text=True,check=True)
 providers={}
 for line in result.stdout.splitlines():
  match=re.match(r'\s*(\S+) in .*: (\S+) \(',line)
  if match:providers.setdefault(match[1],set()).add(match[2])
 missing=sorted(s for s in imports if not providers.get(s,set())&declared)
 if missing:raise RuntimeError(f'Imports without a declared public provider: {missing}')
 if {'_thread_call_isactive','_thread_call_cancel_wait'}&imports:raise RuntimeError('Private thread-call API imported')
 return {'imports_checked':len(imports),'declared_libraries':sorted(declared),'errors':[]},result.stdout+result.stderr

if __name__=='__main__':
 report,raw=verify(ROOT/'build/RELEASE/Nfa765Wifi.kext')
 (ROOT/'build/RELEASE/symbol-report.json').write_text(json.dumps(report,indent=2)+'\n')
 (ROOT/'build/RELEASE/kernel-symbols.txt').write_text(raw)
 print(json.dumps(report,indent=2))
