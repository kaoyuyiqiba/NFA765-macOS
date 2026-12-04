"""Check per-stream stalls and the real silent-worker failure signature."""
import copy
import pathlib
import sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent/'tools/stability-test'))
from 结果检查 import assess, worker_errors

ok = {'start': {'test_start': {'protocol': 'TCP'}},
      'end': {'sum_received': {'bits_per_second': 800e6},
              'streams': [{'receiver': {'socket': 4, 'bits_per_second': 800e6}}]},
      'intervals': [{'streams': [{'socket': 4, 'start': i, 'end': i+1,
                                  'seconds': 1, 'bytes': 1000000}]} for i in range(10)]}
assert not assess(ok)
stalled = copy.deepcopy(ok)
for interval in stalled['intervals'][2:8]:
    interval['streams'][0]['bytes'] = 0
assert any('连续零传输' in x for x in assess(stalled))
parallel = copy.deepcopy(ok)
parallel['end']['streams'].append({'receiver': {'socket': 6, 'bits_per_second': 0}})
assert assess(parallel)
missing = copy.deepcopy(ok)
missing['end']['streams'] = []
assert assess(missing)
assert assess({'error': 'control socket has closed unexpectedly'})
assert not worker_errors('unrelated status line\n')
errors = 'NFA_DIAG Nwrite fd=4 errno=1 (Operation not permitted) remaining=131072\nNFA_DIAG worker exit socket=4 sender=1 i_errno=205 errno=1\n'
assert len(worker_errors(errors)) == 2
# Successful JSON and process exit 0 must not hide an early worker failure.
assert assess(ok) + worker_errors(errors)
print('Stability checker: 8 cases passed; silent EPERM worker failure is rejected')
if len(sys.argv) > 1:
    import json
    for name in sys.argv[1:]:
        d = json.loads(pathlib.Path(name).read_text())
        assert assess(d), name + ' should fail'
        print(name + ': known real stall rejected')

# 0.5.5 real rates passed the old basic checks but are not duplex performance success.
from 结果检查 import assess_bidir_performance
bad={'end':{'sum_received':{'bits_per_second':7.675086777e6},'sum_received_bidir_reverse':{'bits_per_second':859.209538e6}}}
assert assess_bidir_performance(bad,936.16,881.95)
good={'end':{'sum_received':{'bits_per_second':200e6},'sum_received_bidir_reverse':{'bits_per_second':650e6}}}
assert not assess_bidir_performance(good,936.16,881.95)
assert assess_bidir_performance({},936.16,881.95)
print('duplex performance regression: 3 cases passed')
