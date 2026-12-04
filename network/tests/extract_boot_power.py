"""Compile production startup ordering and BSD radio flags in a mock boundary."""
from pathlib import Path
import sys
root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent
for path, signature in [('adapter/device.c', 'static void\nmountroot_thread('),
                        ('airport/QwzAirportEthernet.cpp', 'bool\nQwzAirportEthernet::setLinkState(')]:
    source = (root/path).read_text()
    start = source.index(signature)
    end = source.index('\n}\n', start)+3
    # C's implicit void-pointer conversion needs an explicit cast in C++.
    print(source[start:end].replace('struct mountroot_hook *h = arg;',
                                   'struct mountroot_hook *h = static_cast<struct mountroot_hook *>(arg);'))
