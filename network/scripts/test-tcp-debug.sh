#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/test
clang++ -std=c++17 -g -fsanitize=address,undefined tests/tcp_debug_test.cpp -o build/test/tcp_debug_test
build/test/tcp_debug_test

clang++ -std=c++17 -arch x86_64 -mmacosx-version-min=15.5 -Wall -O2 -framework IOKit -framework CoreFoundation tools/nfatcp.cpp -o build/test/nfatcp
build/test/tcp_debug_test build/test/tcp-snapshot.bin
build/test/nfatcp --snapshot build/test/tcp-snapshot.bin > build/test/tcp-snapshot.json
python3 - <<'VERIFY'
import json,pathlib,subprocess
p=pathlib.Path('build/test/tcp-snapshot.bin');j=json.loads(pathlib.Path('build/test/tcp-snapshot.json').read_text())
assert j['version']==1 and j['size']==15560 and len(j['flows'])==16 and len(j['events'])==64
assert j['flow_evictions']==23 and j['flows_created']==39
bad=pathlib.Path('build/test/tcp-snapshot-truncated.bin');bad.write_bytes(p.read_bytes()[:-1])
a=subprocess.run(['build/test/nfatcp','--snapshot',str(bad)],capture_output=True,text=True)
assert a.returncode and 'length mismatch' in a.stderr
b=bytearray(p.read_bytes());b[:4]=(99).to_bytes(4,'little');bad.write_bytes(b)
a=subprocess.run(['build/test/nfatcp','--snapshot',str(bad)],capture_output=True,text=True)
assert a.returncode and 'ABI mismatch' in a.stderr
print('TCP binary snapshot/JSON decoder/truncated/ABI mismatch tests: OK')
VERIFY
