#!/usr/bin/env python3
"""Summarize bounded nfactl txtrace-follow JSONL without treating capture loss as Wi-Fi loss."""
import argparse,collections,json,pathlib
p=argparse.ArgumentParser(description=__doc__);p.add_argument('trace',type=pathlib.Path);p.add_argument('--output',type=pathlib.Path);a=p.parse_args()
counts=collections.Counter();bad=collections.Counter();stages=collections.Counter();statuses=collections.Counter();seen=set();pending={};latencies=[];snapshots=[]
for line in a.trace.read_text().splitlines():
 if not line.strip():continue
 page=json.loads(line)
 if page.get('version')!=1 or page.get('size')!=2536:raise SystemExit('TX trace ABI mismatch')
 snapshots.append({k:page[k] for k in ['sample_ns','events','packets','encap_checks','encap_mismatches','parse_failures']})
 counts['missed_capture_events']+=page['missed_events']
 for e in page['records']:
  if e['event_id'] in seen:counts['duplicate_capture_events']+=1;continue
  seen.add(e['event_id']);counts['unique_events']+=1;stages[e['stage']]+=1
  for bit,label in {1:'ip_bad_pre',2:'tcp_bad_pre',4:'ip_bad_post',8:'tcp_bad_post',16:'l3_hash_changed',32:'post_unparsed',64:'l2_changed',128:'dma_changed',256:'dma_unchecked'}.items():
   if e['integrity']&bit:bad[label]+=1
  if e['stage']==3:pending[e['packet_id']]=e
  elif e['stage']==4:
   counts['completion_without_captured_submit']+=e['packet_id'] not in pending
   pending.pop(e['packet_id'],None);statuses[str(e['source'])+':'+str(e['status'])]+=1
   if e['submit_ns'] and e['complete_ns']>=e['submit_ns']:latencies.append(e['complete_ns']-e['submit_ns'])
  elif e['stage']==5:pending.pop(e['packet_id'],None)
report={'trace':str(a.trace),'counts':dict(counts),'stages':dict(stages),'integrity_event_counts':dict(bad),'completion_source_status_counts':dict(statuses),'unpaired_submits_at_capture_end':len(pending),'completion_latency_max_ns':max(latencies,default=None),'first_counters':snapshots[0] if snapshots else None,'last_counters':snapshots[-1] if snapshots else None,'limits':['Integrity counts are event counts: submit and completion may both describe the same packet.','missed_capture_events is bounded ring overwrite, not network loss.','Unpaired events may be capture boundaries/overwrite, not evidence of a stalled packet.','Source/status use hardware namespaces; TQM FRAME_ACKED is not TCP delivery.','Hash equality and host 802.11 sequence do not prove on-air bytes/sequence.']}
s=json.dumps(report,ensure_ascii=False,indent=2)+'\n'
if a.output:a.output.write_text(s)
print(s,end='')
