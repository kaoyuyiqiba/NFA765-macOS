#!/usr/bin/env python3
"""Read-only verification of the stock 24H32 native security capability bits."""
import json
from kclib import KC, KCS, Space, disasm

s = Space([KC(p) for p in KCS])
def instructions(name):
    a = s.addr[name]
    return [i for _, i in disasm(s, a, s.next_symbol(a)-a)]

card = instructions('__ZN16AppleBCMWLANCore20getCARD_CAPABILITIESEP23IO80211SkywalkInterfaceP26apple80211_capability_data')
evidence = []
for label, name, flag, offset, mask in [
    ('PMF', '__ZN16AppleBCMWLANCore18checkForPMFSupportEv', 0x26, 0xa, 0x10),
    ('WPA3-SAE', '__ZN16AppleBCMWLANCore22checkForWPA3SAESupportEv', 0x41, 0xd, 8),
    ('SAE-H2E', '__ZN16AppleBCMWLANCore15isSaeH2eEnabledEv', 0x64, 0x10, 8),
]:
    marker = f'mov esi, {flag:#x}'
    method = instructions(name)
    assert marker in method and any('featureFlagIsBitSet' in i for i in method), label
    at = card.index(marker)
    assert 'featureFlagIsBitSet' in card[at+1], label
    assert card[at+2] == 'test al, al' and card[at+3].startswith('je '), label
    assert card[at+4] == f'or byte ptr [rbx + {offset:#x}], {mask:#x}', label
    evidence.append({'capability': label, 'feature_flag': flag,
                     'byte': offset-4, 'mask': mask,
                     'instructions': card[at:at+5]})
print(json.dumps({'errors': [], 'verified': evidence}, indent=2))
