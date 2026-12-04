#!/usr/bin/env python3
"""Read-only, bounded diagnostic sampling; no kernel printf, scan or radio toggle."""
import argparse,datetime,json,pathlib,subprocess,time,plistlib
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--seconds',type=int,default=300)
p.add_argument('--interval',type=float,default=1)
p.add_argument('--output',type=pathlib.Path)
a=p.parse_args()
if not 1<=a.seconds<=86400 or not .2<=a.interval<=60:p.error('seconds 1..86400; interval .2..60')
base=pathlib.Path(__file__).resolve().parent
root=a.output or base/'Diagnostics'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
root.mkdir(parents=True,exist_ok=False)
print('只读采样，不切换 Wi-Fi、不启动流量。记录：'+str(root),flush=True)
trace_files=[(root/"txtrace.jsonl").open("w"),(root/"txtrace.stderr").open("w")]
trace=None
try:
 trace=subprocess.Popen([str(base/"Tools/nfactl"),"txtrace-follow",str(min(a.seconds,3600))],stdout=trace_files[0],stderr=trace_files[1])
except OSError as e:
 trace_files[1].write(str(e)+"\n")
deadline=time.monotonic()+a.seconds
try:
 with (root/'samples.jsonl').open('w') as f:
  while time.monotonic()<deadline:
   start=time.monotonic()
   d={'time':datetime.datetime.now(datetime.timezone(datetime.timedelta(hours=8))).isoformat()}
   for name in ['phy','flow','queue','native','tcp']:
    try:
     r=subprocess.run([str(base/('Tools/nfatcp' if name=='tcp' else 'Tools/nfactl'))]+([] if name=='tcp' else [name]),capture_output=True,text=True,timeout=5)
     d[name]=json.loads(r.stdout) if not r.returncode else {'error':r.stderr.strip(),'exit':r.returncode}
    except (OSError,ValueError,subprocess.TimeoutExpired) as e:d[name]={'error':str(e)}
   f.write(json.dumps(d,ensure_ascii=False)+'\n');f.flush()
   time.sleep(max(0,min(deadline-time.monotonic(),a.interval-(time.monotonic()-start))))
except KeyboardInterrupt:
 print('已停止，保留已有采样。',flush=True)
finally:
 if trace is not None:
  if trace.poll() is None:trace.terminate()
  try:trace.wait(timeout=5)
  except subprocess.TimeoutExpired:trace.kill();trace.wait(timeout=5)
  (root/'txtrace-process.json').write_text(json.dumps({'exit':trace.returncode,'note':'exit 3 = bounded output limit; missed_events reports ring overwrite; neither is an on-air loss count'},ensure_ascii=False)+'\n')
 for stream in trace_files:stream.close()
print('诊断记录：'+str(root),flush=True)

# Capture bounded driver log once, outside the sampling loop; no scan or radio operation.
try:
 raw=subprocess.check_output(['ioreg','-a','-r','-c','IOPCIDevice','-l'],timeout=15)
 def logs(nodes):
  for node in nodes:
   value=node.get('QwzLog')
   if isinstance(value,str):yield value
   yield from logs(node.get('IORegistryEntryChildren',[]))
 (root/'backend-debug.log').write_text('\n'.join(logs(plistlib.loads(raw))))
except (OSError,ValueError,subprocess.SubprocessError) as e:
 (root/'backend-debug-error.txt').write_text(str(e)+'\n')
