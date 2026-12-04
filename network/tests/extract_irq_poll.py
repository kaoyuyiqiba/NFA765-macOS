"""Real software-IRQ request and dispatch; IOKit scheduling is the host-test boundary."""
import pathlib,sys
s=pathlib.Path(sys.argv[1]).read_text()
for name in ('qwzmac_pci_intr_reschedule','qwzmac_intr_action'):
 a=s.index('\n'+('int ' if name.endswith('reschedule') else '')+name+'(') if name.endswith('reschedule') else s.index('\n'+name+'(')
 if name.endswith('reschedule'): a+=1
 else:a=s.rfind('\n',0,a)+1
 b=s.index('\n}\n',a)+3
 print(s[a:b])
