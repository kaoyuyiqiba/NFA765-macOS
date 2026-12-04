#!/usr/bin/python3
"""Configure the native Sequoia legacy advertising path for USB 0489:E0E1."""
import argparse
import os
import pathlib
import platform
import plistlib
import subprocess
import tempfile

DOMAIN = 'com.apple.MobileBluetooth.debug'
KEY = 'SupportsMultipleAdvertising'


def run(*args):
    return subprocess.run(args, capture_output=True, check=False)


def read_settings():
    result = run('/usr/bin/defaults', 'export', DOMAIN, '-')
    if result.returncode:
        # Distinguish an absent domain from an unreadable existing preference file.
        path = pathlib.Path('/var/root/Library/Preferences') / (DOMAIN + '.plist')
        if path.exists():
            raise RuntimeError(result.stderr.decode(errors='replace'))
        return {}
    return plistlib.loads(result.stdout)


def has_controller(node):
    if isinstance(node, dict):
        if node.get('idVendor') == 0x0489 and node.get('idProduct') == 0xE0E1:
            return True
        return any(has_controller(value) for value in node.values())
    if isinstance(node, list):
        return any(has_controller(value) for value in node)
    return False


def write_settings(settings):
    if settings:
        with tempfile.NamedTemporaryFile(suffix='.plist') as file:
            file.write(plistlib.dumps(settings))
            file.flush()
            # Import merges domains. Delete first so restore can remove our key.
            run('/usr/bin/defaults', 'delete', DOMAIN)
            result = run('/usr/bin/defaults', 'import', DOMAIN, file.name)
    else:
        result = run('/usr/bin/defaults', 'delete', DOMAIN)
    if result.returncode:
        raise RuntimeError(result.stderr.decode(errors='replace'))
    if read_settings() != settings:
        raise RuntimeError('Native preference readback failed')
    subprocess.run(['/usr/bin/notifyutil', '-p', 'com.apple.bluetooth.prefsChanged'], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['apply', 'restore', 'status'])
    parser.add_argument('--backup', type=pathlib.Path)
    args = parser.parse_args()
    if os.geteuid() != 0:
        parser.error('Run as root to configure the system bluetoothd preferences')
    settings = read_settings()
    if args.action == 'status':
        print('LE/' + KEY + ' = ' + repr(settings.get('LE', {}).get(KEY, 'unset')))
        return
    if args.backup is None:
        parser.error('--backup is required')
    if args.action == 'apply':
        if platform.system() != 'Darwin' or platform.release() != '24.6.0':
            parser.error('This workaround was verified only on Darwin 24.6.0')
        usb = run('/usr/sbin/ioreg', '-a', '-l', '-p', 'IOUSB')
        if usb.returncode or not has_controller(plistlib.loads(usb.stdout)):
            parser.error('USB 0489:E0E1 is not present')
        if not isinstance(settings.get('LE', {}), dict):
            parser.error('Existing LE preference section is not a dictionary')
        with args.backup.open('xb') as file:
            os.chmod(args.backup, 0o600)
            file.write(plistlib.dumps(settings))
        settings.setdefault('LE', {})[KEY] = False
    else:
        original = plistlib.loads(args.backup.read_bytes())
        previous = original.get('LE', {})
        if KEY in previous:
            settings.setdefault('LE', {})[KEY] = previous[KEY]
        elif 'LE' in settings:
            settings['LE'].pop(KEY, None)
            if not settings['LE'] and 'LE' not in original:
                del settings['LE']
    write_settings(settings)
    print('Verified LE/' + KEY + ' = ' + repr(settings.get('LE', {}).get(KEY, 'unset')))
    print('The change is read during native Bluetooth stack initialization.')


if __name__ == '__main__':
    main()
