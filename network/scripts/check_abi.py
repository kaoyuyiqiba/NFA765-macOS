#!/usr/bin/env python3
"""Check Ethernet or IOUserClient inherited vtable/size against this Mac."""
import json,pathlib,re,struct,subprocess,tempfile,sys
from kclib import KC, KCS, Space, metaclass_hits, class_sizes, disasm
from macho_object import macho_object
ROOT=pathlib.Path(__file__).resolve().parent.parent
if sys.argv[1:] not in ([], ['--userclient']): raise SystemExit('Usage: check_abi.py [--userclient]')
BASE='IOUserClient' if sys.argv[1:] else 'IOEthernetController'
HEADER='IOKit/IOUserClient.h' if sys.argv[1:] else 'IOKit/network/IOEthernetController.h'
sdk=subprocess.check_output(['xcrun','--sdk','macosx','--show-sdk-path'],text=True).strip()
kh=sdk+'/System/Library/Frameworks/Kernel.framework/Headers'
with tempfile.TemporaryDirectory() as tmp:
 p=pathlib.Path(tmp);cpp=p/'probe.cpp'; obj=p/'probe.o'
 extra_decl='IOReturn getHardwareAddress(IOEthernetAddress *) override;' if BASE=='IOEthernetController' else ''
 extra_impl='IOReturn NfaABIProbe::getHardwareAddress(IOEthernetAddress *) {return 0;}' if extra_decl else ''
 cpp.write_text(f'''#include <{HEADER}>
 class NfaABIProbe: public {BASE} {{ public: NfaABIProbe(); {extra_decl} }};
 NfaABIProbe::NfaABIProbe(): {BASE}((const OSMetaClass *)nullptr) {{}}
 {extra_impl}
 extern "C" const unsigned long nfa_base_size=sizeof({BASE});
 ''')
 subprocess.run(['clang++','-arch','x86_64','-mmacosx-version-min=15.5','-mkernel','-std=gnu++17','-fapple-kext','-fno-rtti','-fno-exceptions','-w','-isysroot',sdk,'-I'+str(ROOT/'build/sdk-overlay'),'-isystem',kh,'-DKERNEL','-DKERNEL_PRIVATE','-DDRIVER_PRIVATE','-c',str(cpp),'-o',str(obj)],check=True)
 data,sects,syms=macho_object(str(obj))
 vt=next(s for s in syms if s[0].startswith('__ZTV') and s[0].endswith('NfaABIProbe'))
 sc=sects[vt[2]-1]; later=sorted(s[3] for s in syms if s[2]==vt[2] and s[3]>vt[3]);end=later[0] if later else sc['addr']+sc['size']
 headers=[]
 for address in range(vt[3]+16,end,8):
  symbol=sc['rel'].get(address-sc['addr'])
  if symbol is None: break
  headers.append(symbol)
 size_symbol=next(s for s in syms if s[0]=='_nfa_base_size'); size_section=sects[size_symbol[2]-1]
 header_size=struct.unpack_from('<Q',data,size_section['off']+size_symbol[3]-size_section['addr'])[0]
kcs=[KC(p) for p in KCS]; space=Space(kcs); va=space.addr['__ZTV'+str(len(BASE))+BASE];end=space.next_symbol(va);kernel=[]
for address in range(va+16,end,8):
 pointer=space.ptr(address)
 if not pointer: break
 kernel.append(space.syms.get(pointer))
def key(name):
 if not name: return name
 m=re.match(r'__ZN(K?)(\d+)',name)
 return m[1]+name[len(m[0])+int(m[2]):] if m else name
hits,_=metaclass_hits(kcs,space,[BASE])
kernel_sizes=class_sizes(space,hits)[BASE][0]
if not kernel_sizes:
 # Some kernel collections suffix-share class name strings. Confirm size
 # directly in the named metaclass constructor's OSMetaClass call sequence.
 ctor=space.addr['__ZN'+str(len(BASE))+BASE+'9MetaClassC1Ev']
 size=None
 for address,instruction in disasm(space,ctor,64):
  match=re.match(r'mov ecx, (0x[0-9a-fA-F]+|[0-9]+)$',instruction)
  if match: size=int(match[1],0)
  if 'call ' in instruction and '__ZN11OSMetaClassC' in instruction:
   if size is not None: kernel_sizes=[size]
   break
errors=[]
if kernel_sizes != [header_size]: errors.append(f"base class size {header_size} != {kernel_sizes}")
if len(headers)!=len(kernel):errors.append(f'vtable lengths {len(headers)} != {len(kernel)}')
for i,(h,k) in enumerate(zip(headers,kernel)):
 if k=='___cxa_pure_virtual' and 'getHardwareAddress' in h: continue
 if key(h)!=key(k): errors.append(f'slot {i}: SDK {h}, kernel {k}')
report={'target_build':subprocess.check_output(['sysctl','-n','kern.osversion'],text=True).strip(),'base_class':BASE,'base_header_size':header_size,'base_kernel_sizes':kernel_sizes,'slots_checked':len(kernel),'errors':errors,'note':'Checks inherited vtable signatures and positions. Runtime load and firmware bring-up remain untested.'}
output=ROOT/'build/RELEASE'/('userclient-abi-report.json' if sys.argv[1:] else 'abi-report.json');output.write_text(json.dumps(report,indent=2)+'\n')
print(json.dumps(report,indent=2))
if errors:raise SystemExit(1)
