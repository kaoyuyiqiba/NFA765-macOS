"""Production MAC worker and its gated completion/scan branches."""
from pathlib import Path
s = Path('airport/QwzAirportInterface.cpp').read_text()
for name in ('macBusy', 'macPendingAddress', 'queueMacAddress', 'joinTc', 'scheduleJoin'):
    a = s.index('QwzAirportInterface::' + name + '(')
    a = s.rfind('\n', 0, a) + 1
    print(s[a:s.index('\n}\n', a) + 3])
a = s.index('IOReturn QwzAirportInterface::joinCommand(')
b = s.index('\n\tif (operation >= 9', a)
print(s[a:b])
a = s.index('\n\tif (operation == 16)', b)
b = s.index('\n\tif (operation == 5 ||', a)
print(s[a:b])
a = s.index('\n\tif (operation == 4)', b)
b = s.index('\n\t\tconst auto &status', a)
print(s[a:b])
print('return kIOReturnSuccess; } return kIOReturnAborted; }')
for path, signature in [('airport/QwzAirport.cpp', 'IOReturn\nQwzAirport::macCommand('),
                        ('airport/QwzAirportInterface.cpp', 'IOReturn\nQwzAirportInterface::setMacAddress(')]:
    source = Path(path).read_text()
    a = source.index(signature)
    print(source[a:source.index('\n}\n', a) + 3])
