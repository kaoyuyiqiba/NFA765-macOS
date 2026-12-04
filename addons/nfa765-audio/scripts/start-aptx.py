#!/usr/bin/env python3
"""Experimental session launcher using the native Bluetooth and Sound panes.

The UI adapter currently targets this Mac's Chinese Sequoia Bluetooth pane.
It checks the device name and button size before every connection action.
No pairing keys, Apple files, entitlements or EFI files are changed.
"""
from pathlib import Path
import argparse
import datetime
import fcntl
import json
import ctypes
import grp
import os
import re
import signal
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent.parent
ADDRESS = "00:1B:66:AE:A6:FA"
UID = "org.nfa765.aptx.001B66AEA6FA"
CODECS = {
    "aptx": dict(name="Classic aptX", label="aptX", bundle="NfaAptx", helper="classic_channel_probe",
                 uid="org.nfa765.aptx.001B66AEA6FA", shm=b"/org.nfa765.aptx.audio.v2", bitrate=352800),
    "lhdc": dict(name="LHDC V2", label="LHDC", bundle="NfaLhdc", helper="lhdc_channel_probe",
                 uid="org.nfa765.lhdc.001B66AEA6FA", shm=b"/org.nfa765.lhdc.audio.v2", bitrate=400000),
}
CODEC = CODECS["aptx"]


def configure_codec(name):
    global CODEC, UID
    if name is None:
        preference=Path.home() / "Library/Application Support/NFA765 Audio/codec-preference.json"
        if not preference.is_file():preference=ROOT / "codec-preference.json"
        name=json.loads(preference.read_text())["codec"] if preference.is_file() else "aptx"
    if name not in CODECS:
        raise RuntimeError("未知蓝牙音频编码："+str(name))
    CODEC=CODECS[name]
    UID=CODEC["uid"]
ROW = "group 2 of scroll area 1 of group 1 of group 2 of splitter group 1 of group 1 of window 1"
CHILD = None
STOPPING = False
AUTO = False
STATUS = Path.home() / "Library/Caches/org.nfa765.aptx/status.json"
LOGS = Path.home() / "Library/Logs/NFA765 aptX"
SESSION = Path.home() / "Library/Caches/org.nfa765.aptx/session.lock"


def acquire_session():
    SESSION.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    fd=os.open(SESSION,os.O_CREAT|os.O_RDWR|os.O_NOFOLLOW|os.O_CLOEXEC,0o600)
    try:
        fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
    except BlockingIOError:
        os.close(fd)
        raise RuntimeError("已有 aptX 会话；请先停止，避免重复连接")
    lease=os.fdopen(fd,"r+")
    started=subprocess.check_output(["/bin/ps","-p",str(os.getpid()),"-o","lstart="],text=True).strip()
    lease.seek(0);lease.truncate();json.dump({"pid":os.getpid(),"started":started},lease);lease.flush()
    return lease


def check_installation():
    bundle=CODEC["bundle"]
    if not Path(f"/Library/Audio/Plug-Ins/HAL/{bundle}.driver/Contents/MacOS/{bundle}").is_file():
        raise RuntimeError(f"请先构建、测试并安装 {bundle}.driver")
    if not (ROOT / "build" / CODEC["helper"]).is_file():
        raise RuntimeError("缺少音频传输程序："+CODEC["helper"])
    library=ctypes.CDLL(None,use_errno=True)
    fd=library.shm_open(CODEC["shm"],os.O_RDWR,0)
    if fd<0:
        raise RuntimeError("音频共享内存未初始化；重启后需先运行 sudo build/bridge_setup 当前用户ID，或安装自动服务")
    try:
        info=os.fstat(fd)
        if info.st_uid!=os.getuid() or info.st_gid!=grp.getgrnam("_coreaudiod").gr_gid or info.st_mode&0o777!=0o660:
            raise RuntimeError("音频共享内存权限不正确；应为当前用户与 _coreaudiod 组的 0660")
    finally:
        os.close(fd)


def apple(body):
    script = ('tell application "System Events" to tell process "System Settings"\n'
              f'set r to {ROW}\n'
              'set names to value of every static text of r\n'
              'if names does not contain "IE 80S BT" then error "Wrong Bluetooth row"\n'
              + body + '\nend tell')
    return subprocess.check_output(["/usr/bin/osascript", "-e", script], text=True, timeout=12).strip()


def prepare_ui():
    subprocess.run(["/usr/bin/open", "x-apple.systempreferences:com.apple.BluetoothSettings"], check=True)
    subprocess.run(["/usr/bin/osascript", "-e", 'tell application "System Settings" to activate'], check=True)
    for _ in range(20):
        try:
            position = apple("return (position of r) & (size of r)")
            x, y, width, height = map(int, position.split(", "))
            subprocess.run([str(ROOT / "build/native_ui"), "--hover", str(x+width-80), str(y+height/2)], check=True)
            return
        except subprocess.CalledProcessError:
            time.sleep(.25)
    raise RuntimeError("Native Bluetooth pane unavailable")


def click(expected_width):
    for _ in range(8):
        try:
            result=apple(f'set s to size of button 1 of r\n'
                         f'if item 1 of s is {expected_width} then\n'
                         'click button 1 of r\nreturn "clicked"\nend if\n'
                         f'if {expected_width} is 42 and item 1 of s is 68 and names as text does not contain "未连接" then return "already connected"\n'
                         f'if {expected_width} is 68 and item 1 of s is 42 and names as text contains "未连接" then return "already disconnected"\n'
                         'return "waiting"')
            if result!="waiting":return
        except subprocess.CalledProcessError:
            pass
        time.sleep(.15)
    raise RuntimeError("Native Bluetooth connection button is not ready")


def ensure_native():
    prepare_ui()
    for attempt in range(2):
        state = apple("return names as text")
        if "未连接" in state:
            click(42)
        for _ in range(65):
            if STOPPING: raise RuntimeError("Session cancelled")
            data = subprocess.check_output(["/usr/sbin/system_profiler", "SPBluetoothDataType"], text=True, timeout=12)
            match=re.search(r"IE 80S BT:.*?Services: 0x([0-9a-fA-F]+)", data, re.S)
            if match and int(match[1],16)&0x800019==0x800019:
                return
            if STOPPING:
                raise RuntimeError("Session cancelled")
            time.sleep(.5)
        if attempt == 0 and "未连接" not in apple("return names as text"):
            click(68)
            for _ in range(20):
                if "未连接" in apple("return names as text"):
                    break
                time.sleep(.25)
    raise RuntimeError("Native HFP/AVRCP/A2DP connection did not become ready")


def select_output(uid):
    return subprocess.run([str(ROOT / "build/audio_output"), "--select", uid],
                          stdout=subprocess.DEVNULL).returncode == 0


def stop(signum, frame):
    global STOPPING
    STOPPING = True
    if CHILD is not None and CHILD.poll() is None:
        CHILD.send_signal(signal.SIGTERM)


def set_status(state, **details):
    STATUS.parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    record = dict(state=state, updated=datetime.datetime.now().isoformat(), pid=os.getpid(), **details)
    temporary = STATUS.with_suffix(".tmp")
    temporary.write_text(json.dumps(record, ensure_ascii=False)+"\n")
    temporary.replace(STATUS)


def native_connected():
    data = json.loads(subprocess.check_output(
        ["/usr/sbin/system_profiler", "SPBluetoothDataType", "-json"], text=True, timeout=12))
    for controller in data.get("SPBluetoothDataType", []):
        if controller.get("controller_properties", {}).get("controller_state") != "attrib_on":
            continue
        for item in controller.get("device_connected", []):
            for device in item.values():
                if device.get("device_address", "").upper() == ADDRESS:
                    return True
    return False


def try_connect():
    return subprocess.run([str(ROOT / "build/native_connect"), ADDRESS],
                          stdout=subprocess.DEVNULL, timeout=10).returncode==0


def interruptible_wait(seconds):
    until=time.monotonic()+seconds
    while not STOPPING and time.monotonic()<until:
        time.sleep(min(.25,max(0,until-time.monotonic())))


def run_session(args):
    global CHILD
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    log_path = LOGS / f"native-bridge-{stamp}.txt"
    connected = False
    front = subprocess.check_output([str(ROOT / "build/native_ui"), "--front"], text=True).strip()
    def restore_focus():
        if AUTO and front and not front.endswith("/System Settings.app"):
            subprocess.run([str(ROOT / "build/native_ui"), "--restore", front], timeout=4)
    try:
        set_status("connecting")
        ensure_native()
        if STOPPING:
            return 130
        CHILD = subprocess.Popen([str(ROOT / "build" / CODEC["helper"]), ADDRESS, "--handoff", "--bridge"],
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, bufsize=1)
        clicked = False
        verified = False
        with log_path.open("w") as log:
            for line in CHILD.stdout:
                if not args.quiet:print(line, end="", flush=True)
                log.write(line)
                log.flush()
                if CODEC["label"]+" GetConfiguration VERIFIED" in line:
                    verified=True
                match = re.search(r"Peer services=0x([0-9a-f]+)", line)
                if match and int(match[1], 16) & 0x10 and not clicked:
                    click(68)
                    clicked = True
                if "BRIDGE_READY" in line:
                    if not verified:
                        raise RuntimeError("耳机编码配置尚未回读验证")
                    for _ in range(20):
                        if STOPPING:
                            break
                        if select_output(UID):
                            connected = True
                            break
                        time.sleep(.25)
                    if not connected:
                        raise RuntimeError(CODEC["label"]+" output did not appear in native CoreAudio")
                    restore_focus()
                    details=dict(codec=CODEC["name"],rate=44100,helper_pid=CHILD.pid,configuration_verified=True)
                    if CODEC["label"]=="LHDC":
                        details.update(bits=24,bitrate_target=CODEC["bitrate"])
                    else:
                        details.update(bitrate=CODEC["bitrate"])
                    set_status("ready", **details)
                    print("原生声音输出已选择：IE 80S BT · "+CODEC["label"]+"；停止请按 Ctrl+C。", flush=True)
                    if args.test_tone or args.test_file:
                        media=args.test_file or ROOT / "build/native-output-test.wav"
                        subprocess.Popen(["/usr/bin/afplay", str(media.resolve())])
            result=CHILD.wait()
            if result and not STOPPING:print(f"aptX 连接中断；记录：{log_path}",file=sys.stderr)
            return result
    finally:
        if CHILD is not None and CHILD.poll() is None:
            CHILD.send_signal(signal.SIGTERM)
            try:
                CHILD.wait(timeout=12)
            except subprocess.TimeoutExpired:
                CHILD.kill()
                CHILD.wait()
        if CHILD is not None and CHILD.stdout is not None:
            remaining=CHILD.stdout.read()
            if remaining:
                if not args.quiet:print(remaining,end="",flush=True)
                with log_path.open("a") as log:log.write(remaining)
        # Native default-device fallback occurs when the HAL removes its output.
        # Reconnect the regular profiles so the user can return to AAC immediately.
        try:
            if AUTO and not STOPPING:
                # A killed client can leave AVRCP on the old ACL without A2DP.
                # Release that one paired device before the next native handoff.
                if CHILD is not None and CHILD.returncode:
                    subprocess.run([str(ROOT / "build/native_disconnect"), ADDRESS],
                                   stdout=subprocess.DEVNULL, timeout=12)
            else:
                restore_native()
        except Exception as error:
            print(f"原生连接恢复需在蓝牙设置中确认：{error}", file=sys.stderr)
        CHILD = None
        restore_focus()


def restore_native():
    prepare_ui()
    if "未连接" not in apple("return names as text") and not select_output("00-1B-66-AE-A6-FA:output"):
        click(68)
        for _ in range(20):
            if "未连接" in apple("return names as text"): break
            time.sleep(.25)
    if "未连接" in apple("return names as text"):
        click(42)
    for _ in range(65):
        if select_output("00-1B-66-AE-A6-FA:output"):
            print("已恢复原生耳机音频连接。", flush=True)
            break
        time.sleep(.5)
    else:
        print("请在原生蓝牙设置中确认 IE 80S BT 的普通音频连接。",file=sys.stderr)



def main():
    global AUTO
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--test-tone", action="store_true")
    parser.add_argument("--test-file", type=Path)
    parser.add_argument("--quiet", action="store_true")
    parser.add_argument("--auto", action="store_true", help="Wait for headset; reconnect with bounded backoff")
    parser.add_argument("--codec", choices=list(CODECS), help="Override installed codec preference")
    args=parser.parse_args()
    configure_codec(args.codec)
    AUTO=args.auto
    lease=acquire_session()
    signal.signal(signal.SIGINT,stop)
    signal.signal(signal.SIGTERM,stop)
    os.chdir(ROOT)
    LOGS.mkdir(mode=0o700, parents=True, exist_ok=True)
    failures=0
    next_probe=0
    try:
        while not STOPPING:
            try:
                check_installation()
                if AUTO:
                    if subprocess.run([str(ROOT / "build/native_ui"), "--trusted"]).returncode:
                        set_status("waiting_for_permission")
                        interruptible_wait(5)
                        continue
                    if not native_connected() and (failures==0 or failures>=3):
                        connected=False
                        if time.monotonic()>=next_probe:
                            next_probe=time.monotonic()+45
                            connected=try_connect()
                        if not connected:
                            set_status("waiting_for_headset")
                            interruptible_wait(5)
                            continue
                since=time.monotonic()
                run_session(args)
                if time.monotonic()-since>120: failures=0
                if not AUTO: return 0
                failures+=1
            except Exception as error:
                print(f"aptX: {error}",file=sys.stderr,flush=True)
                set_status("retry", error=str(error))
                if not AUTO: return 1
                failures+=1
            if STOPPING: break
            delay=min(120,5*2**min(failures-1,5))
            set_status("retry", seconds=delay)
            interruptible_wait(delay)
            # Logs are private and bounded; never fill a disk with retries.
            for old in sorted(LOGS.glob("native-bridge-*.txt"))[:-20]:
                old.unlink()
        return 0
    finally:
        set_status("stopped")
        lease.close()


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as error:
        print(f"aptX 会话未启动或已结束：{error}", file=sys.stderr)
        sys.exit(1)
