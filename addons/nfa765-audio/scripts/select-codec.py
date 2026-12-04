#!/usr/bin/env python3
"""Choose an installed native audio codec and restart its existing user job."""
import argparse,json,subprocess,sys
from pathlib import Path
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument('codec',choices=['aptx','lhdc'])
args=parser.parse_args()
base=Path('/Library/Application Support/NFA765 aptX')
bundle='NfaAptx' if args.codec=='aptx' else 'NfaLhdc'
if not Path(f'/Library/Audio/Plug-Ins/HAL/{bundle}.driver/Contents/MacOS/{bundle}').is_file():
    raise SystemExit('请先安装 '+bundle)
control=[sys.executable,str(base/'auto-service.py')]
subprocess.run(control+['stop'],check=True)
preference=Path.home()/'Library/Application Support/NFA765 Audio/codec-preference.json'
preference.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
temporary=preference.with_suffix('.tmp')
temporary.write_text(json.dumps(dict(codec=args.codec))+'\n');temporary.chmod(0o600);temporary.replace(preference)
subprocess.run(control+['start'],check=True)
print('自动连接偏好已设置为 '+args.codec+'；实际编码以配置回读和原生输出状态为准。')
