#!/usr/bin/env python3
"""Stop only the live aptX launcher that owns this user's session lock."""
import fcntl
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
control=Path('/Library/Application Support/NFA765 aptX/auto-service.py')
if control.is_file():
    subprocess.run(['/usr/bin/python3',str(control),'stop'],check=True)
path=Path.home()/"Library/Caches/org.nfa765.aptx/session.lock"
try:
    fd=os.open(path,os.O_RDWR|os.O_NOFOLLOW|os.O_CLOEXEC)
except FileNotFoundError:
    print("没有运行中的 aptX 会话。");sys.exit(0)
with os.fdopen(fd,"r+") as lock:
    try:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        print("没有运行中的 aptX 会话。");sys.exit(0)
    except BlockingIOError:
        record=json.load(lock)
    pid=int(record["pid"])
    started=subprocess.check_output(["/bin/ps","-p",str(pid),"-o","lstart="],text=True).strip()
    command=subprocess.check_output(["/bin/ps","-p",str(pid),"-o","command="],text=True).strip()
    if started!=record["started"] or "start-aptx.py" not in command:
        raise SystemExit("会话记录与进程不一致，未发送停止信号。")
    os.kill(pid,signal.SIGTERM)
    print("正在停止 aptX 并恢复原生耳机音频。")
