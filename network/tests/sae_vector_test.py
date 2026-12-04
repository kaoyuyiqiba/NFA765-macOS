#!/usr/bin/env python3
"""Run hostap's exact IEEE 802.11 Annex J.10 and H2E/PWE vectors, unedited."""
from pathlib import Path
root=Path(__file__).resolve().parent.parent
p=root/'auth/vendor/wpa_supplicant-2.11/src/common/common_module_tests.c'
s=p.read_text();start=s.index('static int sae_tests(void)');end=s.index('static int sae_pk_tests(void)',start)
print('''#include "includes.h"
#include "common.h"
#include "crypto/crypto.h"
#include "common/sae.h"
#include "utils/wpabuf.h"
''')
print(s[start:end])
print('int main(void) { int r=sae_tests(); if (!r) puts("hostap IEEE Annex J.10 / H2E PWE vectors: OK"); return r ? 1 : 0; }')
