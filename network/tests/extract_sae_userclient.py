"""Compile the production auth dispatch/lifecycle with host-side IOKit shims.

No test copy of ownership, authorization, shape checks or secret cleanup.
Legacy HeliPort dispatch following the auth-only early-return is excluded.
"""
from pathlib import Path
root = Path(__file__).resolve().parent.parent
radio = (root/'kext/Nfa765AuthRadio.cpp').read_text()
(root/'build/test/sae_radio_impl.cpp').write_text('\n'.join(line for line in radio.splitlines() if not line.startswith('#include')))
source = (root/'kext/Nfa765Auth.cpp').read_text()
print('\n'.join(line for line in source.splitlines() if not line.startswith('#include')))
source = (root/'kext/Nfa765UserClient.cpp').read_text()
for signature in [
    'bool\nNfa765UserClient::initWithTask(', 'bool\nNfa765UserClient::start(',
    'IOReturn\nNfa765UserClient::clientClose()',
    'IOReturn Nfa765UserClient::clientDied()', 'void\nNfa765UserClient::free()',
]:
    begin = source.index(signature)
    opening = source.index('{', begin)
    level = 1; end = opening + 1
    while level:
        level += (source[end] == '{') - (source[end] == '}')
        end += 1
    print(source[begin:end])
begin = source.index('IOReturn\nNfa765UserClient::externalMethod(')
end = source.index('\n\tif (selector == QWZ_IOCTL_RX_POLL_BUDGET)', begin)
print(source[begin:end] + '\n return kIOReturnUnsupported;\n}\n')
