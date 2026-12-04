#!/usr/bin/env python3
"""Manage the per-user automatic aptX job without granting it root privileges."""
from pathlib import Path
import argparse
import json
import os
import plistlib
import subprocess
import sys
import time

LABEL='org.nfa765.aptx.auto'
DOMAIN=f'gui/{os.getuid()}'
JOB=f'{DOMAIN}/{LABEL}'
APP=Path('/Applications/NFA765 aptX Auto.app')
PLIST=Path.home()/f'Library/LaunchAgents/{LABEL}.plist'
LOGS=Path.home()/'Library/Logs/NFA765 aptX'

def ctl(*args,check=False):
    return subprocess.run(['/bin/launchctl',*args],check=check,stdout=subprocess.PIPE,stderr=subprocess.PIPE,text=True)

def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action',choices=['start','stop','status','uninstall'])
    args=parser.parse_args()
    if args.action=='status':
        loaded=ctl('print',JOB).returncode==0
        print('自动服务：'+('已加载，登录后自动启动' if loaded else '未运行'))
        status=Path.home()/'Library/Caches/org.nfa765.aptx/status.json'
        if loaded and status.exists():
            record=json.loads(status.read_text())
            names={'waiting_for_permission':'等待 macOS 辅助功能授权','waiting_for_headset':'等待 IE 80S BT 连接','connecting':'正在协商蓝牙音频',
                   'retry':'连接恢复中','ready':record.get('codec','音频')+' 会话已建立','stopped':'会话已停止'}
            print(names.get(record.get('state'),record.get('state','未知状态')))
        helper=Path('/Library/Application Support/NFA765 aptX/runtime/build/audio_output')
        if helper.is_file():
            outputs=subprocess.check_output([str(helper)],text=True)
            active='普通声音输出'
            for line in outputs.splitlines():
                if 'default=1' not in line or 'alive=1' not in line:continue
                if 'uid=org.nfa765.aptx.001B66AEA6FA ' in line:active='Classic aptX，44.1 kHz 立体声，352.8 kbps'
                if 'uid=org.nfa765.lhdc.001B66AEA6FA ' in line:active='LHDC V2，44.1 kHz / 24 位立体声，目标 400 kbps（可变码率）'
            print('当前默认输出：'+active)
        return
    if args.action in ('stop','uninstall'):
        ctl('disable',JOB,check=True)
        ctl('bootout',JOB)
        # launchd removes a job asynchronously. Starting while the previous
        # instance is exiting can otherwise attach to a job about to disappear.
        until=time.monotonic()+70
        while ctl('print',JOB).returncode==0:
            if time.monotonic()>until:
                raise SystemExit('自动服务仍在退出，请稍后查看状态。')
            time.sleep(.2)
        if args.action=='uninstall': PLIST.unlink(missing_ok=True)
        print('自动 aptX 已停用；下次登录也保持停用。')
        return
    if not (APP/'Contents/MacOS/NfaAptxAuto').is_file():
        raise SystemExit('请先安装自动 aptX 模块。')
    LOGS.mkdir(mode=0o700,parents=True,exist_ok=True)
    PLIST.parent.mkdir(mode=0o700,parents=True,exist_ok=True)
    PLIST.write_bytes(plistlib.dumps(dict(Label=LABEL,
        ProgramArguments=[str(APP/'Contents/MacOS/NfaAptxAuto')],
        RunAtLoad=True,KeepAlive=dict(SuccessfulExit=False),ThrottleInterval=30,
        ExitTimeOut=65,LimitLoadToSessionType='Aqua',ProcessType='Interactive',
        StandardOutPath=str(LOGS/'auto.log'),StandardErrorPath=str(LOGS/'auto-error.log'))))
    PLIST.chmod(0o600)
    # Bound the launchd stdout/stderr logs at each explicit start.
    for name in ('auto.log','auto-error.log'):
        p=LOGS/name
        if p.exists() and p.stat().st_size>2*1024*1024:
            p.replace(LOGS/(name+'.previous'))
    ctl('enable',JOB,check=True)
    if ctl('print',JOB).returncode:
        result=ctl('bootstrap',DOMAIN,str(PLIST))
        if result.returncode: raise SystemExit(result.stderr)
    ctl('kickstart',JOB,check=True)
    print('自动 aptX 已启用：登录后待命，IE 80S BT 连接后切换。')

if __name__=='__main__': main()
