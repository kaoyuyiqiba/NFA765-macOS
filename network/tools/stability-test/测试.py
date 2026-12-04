#!/usr/bin/env python3
"""Bound Wi-Fi iperf3 suite with concurrent link/PHY/ping monitoring."""
import argparse,datetime,fcntl,json,os,pathlib,re,subprocess,sys,threading,time
from 结果检查 import assess,worker_errors,assess_bidir_performance
BASE=pathlib.Path(__file__).resolve().parent
parser=argparse.ArgumentParser(description='通过指定 Wi-Fi 接口测试到局域网 iperf3 服务的吞吐与稳定性。')
parser.add_argument('--minutes',type=int,default=10,help='持续双向测试分钟数，默认 10')
parser.add_argument('--quick',action='store_true',help='只测基线和 UDP，跳过持续测试')
parser.add_argument('--server',default='192.168.50.240')
parser.add_argument('--interface',default='en4')
parser.add_argument('--sustained-mbps',type=float,default=0,help='持续测试每个方向总速率 Mbps；0 表示不限速')
parser.add_argument('--min-bidir-fraction',type=float,default=.1,help='不限速双向各方向至少达到对应单向基线的比例，默认0.1；性能判据')
parser.add_argument('--socket-buffer',help='可选 socket 缓冲，例如 512K；需服务端允许，不修改系统全局设置')
args=parser.parse_args()
if not 1<=args.minutes<=1440:parser.error('minutes 应在 1–1440 之间')
if not 0<=args.min_bidir_fraction<=1:parser.error('min-bidir-fraction 应在 0–1 之间')
if args.sustained_mbps<0:parser.error('sustained-mbps 不能小于 0')
ROOT=BASE/'Results'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S-%f')
IPERF=str(BASE/'Tools/iperf3')
PHY=str(BASE/'Tools/nfactl')
SERVER=args.server
IFACE=args.interface
if os.geteuid()!=0:raise SystemExit('请通过 sudo 运行，或双击 Wi-Fi稳定性测试.command。')
loaded=subprocess.check_output(['/usr/bin/kmutil','showloaded'],text=True)
for bundle in ['org.nfa765.Nfa765Wifi','org.nfa765.Nfa765Airport']:
 if not re.search(re.escape(bundle)+r'\s+\(0\.6\.1\)',loaded):
  raise SystemExit('本工具要求双驱动实际运行0.6.1；请先重启并核对OC加载版本。')

run_lock=(BASE/'测试进行中.lock').open('a')
try:fcntl.flock(run_lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
except BlockingIOError:raise SystemExit('已有一轮测试正在运行，请等待结束后再启动。')
ROOT.mkdir(parents=True,exist_ok=False)
SOURCE=subprocess.check_output(['/usr/sbin/ipconfig','getifaddr',IFACE],text=True).strip()
print('测试接口：'+IFACE+'（'+SOURCE+'），服务器：'+SERVER+':5201',flush=True)
print('结果目录：'+str(ROOT),flush=True)
stop=threading.Event()
def now():return datetime.datetime.now(datetime.timezone(datetime.timedelta(hours=8))).isoformat()
def capture(args):
 r=subprocess.run(args,capture_output=True,text=True,timeout=15)
 return r.stdout,r.stderr,r.returncode
def monitor():
 with (ROOT/'monitor.jsonl').open('w') as f:
  while not stop.is_set():
   rec={'time':now()}
   try:rec['tcp_system']=capture(['/usr/sbin/netstat','-s','-p','tcp'])[0]
   except Exception as e:rec['tcp_system_error']=str(e)
   try:
    out,err,code=capture([PHY,'phy']);rec['phy']=json.loads(out) if not code else {'error':err,'exit':code}
    out,err,code=capture([PHY,'flow']);rec['flow']=json.loads(out) if not code else {'error':err,'exit':code}
    out,err,code=capture([PHY,'queue']);rec['queue']=json.loads(out) if not code else {'error':err,'exit':code}
    out,err,code=capture([PHY,'native']);rec['native']=json.loads(out) if not code else {'error':err,'exit':code}
    out,err,code=capture([str(BASE/'Tools/nfatcp')]);rec['tcp']=json.loads(out) if not code else {'error':err,'exit':code}
    rec['interface']=capture(['/sbin/ifconfig',IFACE])[0]
   except Exception as e:rec['error']=str(e)
   f.write(json.dumps(rec)+'\n');f.flush();stop.wait(5)
results=[]
def run_test(name,options,seconds):
 cmd=[IPERF,'-c',SERVER,'-p','5201','-B',SOURCE,'--bind-dev',IFACE,'--connect-timeout','5000','--rcv-timeout','20000','-i','1','-J','--get-server-output']+(['-w',args.socket_buffer] if args.socket_buffer else [])+options
 print('开始：'+name,flush=True)
 start=time.monotonic()
 with (ROOT/(name+'.json')).open('w') as out,(ROOT/(name+'.stderr')).open('w') as err:
  try:r=subprocess.run(cmd,stdout=out,stderr=err,timeout=seconds+50);code=r.returncode
  except subprocess.TimeoutExpired:code=124
 rec={'name':name,'command':cmd,'exit_code':code,'elapsed':round(time.monotonic()-start,2),'time':now()}
 try:
  doc=json.loads((ROOT/(name+'.json')).read_text());rec['error']=doc.get('error');rec['end']=doc.get('end',{})
  rec['issues']=assess(doc,args.sustained_mbps if '--bidir' in options else None)
  rec['issues'].extend(worker_errors((ROOT/(name+'.stderr')).read_text()))
  if '--bidir' in options and not args.sustained_mbps:
   baselines={r['name']:r.get('end',{}).get('sum_received',{}).get('bits_per_second',0)/1e6 for r in results}
   rec['issues'].extend(assess_bidir_performance(doc,baselines.get('tcp-up-4'),baselines.get('tcp-down-4'),args.min_bidir_fraction))
 except Exception as e:rec['error']=str(e)
 results.append(rec);(ROOT/'results.json').write_text(json.dumps(results,indent=2)+'\n')
 summary={k:round(v.get('bits_per_second',0)/1e6,2) for k,v in rec.get('end',{}).items() if isinstance(v,dict) and 'bits_per_second' in v}
 print('完成：'+name+'；Mbps '+str(summary)+'；'+str(rec.get('issues') or rec.get('error') or '退出码 '+str(code)),flush=True)
 return rec
if os.geteuid()!=0:raise SystemExit('Run using sudo; LAN sockets require administrator execution on this Mac.')
route=capture(['/sbin/route','-n','get',SERVER])[0]
if 'interface: '+IFACE not in route:raise SystemExit('NAS route is not Wi-Fi: '+route)
(ROOT/'route-test.txt').write_text(route)
initial=json.loads(capture([PHY,'phy'])[0])
if initial['state']!=4:raise SystemExit('Wi-Fi is not in RUN state')
flow_before,flow_err,flow_code=capture([PHY,'flow'])
if flow_code:raise SystemExit('需要运行 0.6.1 配套驱动（flow v6）以读取 flow：'+flow_err)
(ROOT/'flow-test-before.json').write_text(flow_before)
queue_before,queue_err,queue_code=capture([PHY,'queue'])
if queue_code:raise SystemExit('无法读取系统发送队列：'+queue_err)
(ROOT/'queue-test-before.json').write_text(queue_before)
(ROOT/'phy-test-before.json').write_text(json.dumps(initial,indent=2)+'\n')
thread=threading.Thread(target=monitor,daemon=True);thread.start()
pings=[]
for name,host in [('gateway','192.168.50.1'),('nas',SERVER)]:
 f=(ROOT/('ping-'+name+'.txt')).open('w');p=subprocess.Popen(['/sbin/ping','-n','-b',IFACE,'-S',SOURCE,'-i','1',host],stdout=f,stderr=subprocess.STDOUT);pings.append((p,f))
try:
 for name,opts,secs in [
  ('tcp-up-1',['-t','20','-O','3','-P','1'],20),
  ('tcp-down-1',['-t','20','-O','3','-P','1','-R'],20),
  ('tcp-up-4',['-t','30','-O','3','-P','4'],30),
  ('tcp-down-4',['-t','30','-O','3','-P','4','-R'],30),
  ('tcp-up-8',['-t','30','-O','3','-P','8'],30),
  ('tcp-down-8',['-t','30','-O','3','-P','8','-R'],30)]:
  rec=run_test(name,opts,secs)
  if rec['exit_code'] or rec.get('error') or rec.get('issues'):raise RuntimeError('基线测试未通过：'+name)
 # Use measured capacity to avoid deliberately overloading UDP.
 rates=[x.get('end',{}).get('sum_received',{}).get('bits_per_second',0) for x in results]
 available=[x for x in rates if x>0]
 udp_mbps=max(1,min(100,int(min(available)/2000000))) if available else 10
 for reverse,label in [(False,'up'),(True,'down')]:
  rec=run_test('udp-'+label,['-u','-b',str(udp_mbps)+'M','-l','1200','-t','30']+(['-R'] if reverse else []),30)
  if rec['exit_code'] or rec.get('error') or rec.get('issues'):raise RuntimeError('UDP 测试未通过：'+label)
 if not args.quick:
  duration=args.minutes*60
  pacing=['-b',str(args.sustained_mbps/4)+'M'] if args.sustained_mbps else []
  rec=run_test('tcp-bidir-'+str(args.minutes)+'min',['--bidir','-P','4','-t',str(duration),'-O','3']+pacing,duration)
  if rec['exit_code'] or rec.get('error') or rec.get('issues'):raise RuntimeError('持续测试未通过')
finally:
 passed=False
 stop.set();thread.join(timeout=20)
 for p,f in pings:
  if p.poll() is None:p.send_signal(2)
  try:p.wait(timeout=5)
  except subprocess.TimeoutExpired:p.kill();p.wait()
  f.close()
 queue_out,queue_err,queue_code=capture([PHY,'queue']);(ROOT/'queue-test-after.json').write_text(queue_out or queue_err)
 flow_out,flow_err,flow_code=capture([PHY,'flow']);(ROOT/'flow-test-after.json').write_text(flow_out or flow_err)
 out,err,code=capture([PHY,'phy']);(ROOT/'phy-test-after.json').write_text(out or err)
 try:
  final=json.loads(out)
  changes={key:final[key]-initial[key] for key in ['run_exits','recoveries','state_failures','beacon_misses','assoc_fallbacks']}
  expected=8 if args.quick else 9
  passed=len(results)==expected and all(not r['exit_code'] and not r.get('error') and not r.get('issues') for r in results) and not any(changes.values()) and final['state']==4 and not flow_code and not queue_code
  (ROOT/'summary.json').write_text(json.dumps({'passed':passed,'counter_changes':changes,'sustained_mbps_per_direction':args.sustained_mbps,'min_bidir_fraction':args.min_bidir_fraction,'queue_drops_delta':json.loads(queue_out)['drops']-json.loads(queue_before)['drops'] if not queue_code else None,'completed_tests':len(results),'expected_tests':expected,'note':'限速测试不能代表满载稳定；五秒采样不能排除更短波动。'},ensure_ascii=False,indent=2)+'\n')
  print('本轮判定：'+('所选测试通过' if passed else '未通过或未完成，请查看记录'),flush=True)
 except Exception as exc:
  print('无法完成最终状态判定：'+str(exc),flush=True)
 print('测试结束，记录 '+str(len(results))+' 项；结果：'+str(ROOT),flush=True)
 uid=int(os.environ.get('SUDO_UID','0'));gid=int(os.environ.get('SUDO_GID','0'))
 for path in list(ROOT.rglob('*'))+[ROOT]:os.chown(path,uid,gid)
if not passed:sys.exit(1)
