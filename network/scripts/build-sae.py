#!/usr/bin/env python3
"""Build the userspace-only SAE library and tests. Never load/install a kext."""
from pathlib import Path
import hashlib, json, subprocess, sys
from sae_dependencies import verify_sources
ROOT=Path(__file__).resolve().parent.parent
HOST=ROOT/'auth/vendor/wpa_supplicant-2.11'
SSL=ROOT/'auth/vendor/openssl-3.5.9'
OUT=ROOT/'build/AUTH'
SAN='--sanitize' in sys.argv
verify_sources()
OBJ=OUT/('obj-asan' if SAN else 'obj')
OBJ.mkdir(parents=True,exist_ok=True)
def run(cmd):
    subprocess.run([str(a) for a in cmd],cwd=ROOT,check=True)
flags=['-arch','x86_64','-mmacosx-version-min=15.5','-std=gnu11','-O1' if SAN else '-O2','-g',
       '-fno-omit-frame-pointer','-Wall','-Wextra','-Wno-unused-parameter','-Wno-deprecated-declarations',
       '-DCONFIG_SAE','-DCONFIG_ECC','-DCONFIG_SHA256','-DCONFIG_SHA384','-DCONFIG_SHA512',
       '-DCONFIG_NO_RANDOM_POOL','-DCONFIG_NO_STDOUT_DEBUG',
       '-I'+str(HOST/'src'),'-I'+str(HOST/'src/utils'),'-I'+str(OUT/'openssl/include'),'-I'+str(SSL/'include')]
if SAN: flags+=['-fsanitize=address,undefined']
sources=['src/common/sae.c','src/common/dragonfly.c','src/common/wpa_common.c','src/crypto/crypto_openssl.c',
         'src/crypto/dh_groups.c','src/crypto/sha256-prf.c','src/crypto/sha256-kdf.c',
         'src/crypto/sha384-prf.c','src/crypto/sha384-kdf.c',
         'src/crypto/sha512-prf.c','src/crypto/sha512-kdf.c',
         'src/crypto/sha1-prf.c',
         'src/utils/common.c','src/utils/wpabuf.c','src/utils/os_unix.c','src/utils/wpa_debug.c']
objects=[]
for p in [HOST/s for s in sources]+[ROOT/'auth/nfa_sae.c', ROOT/'auth/nfa_auth_worker.c']:
    o=OBJ/(p.stem+'.o');run(['clang']+flags+['-c',p,'-o',o]);objects.append(o)
archive=OUT/('libNfaSae-asan.a' if SAN else 'libNfaSae.a')
run(['libtool','-static','-o',archive]+objects)
crypto=OUT/'openssl/libcrypto.a'
assert crypto.exists(), 'Build pinned OpenSSL userspace libcrypto first'
for test in ['sae_engine_test','sae_vector_test','sae_wpa_reference', 'sae_transport_test']:
    source=ROOT/'tests'/(test+('.py' if test=='sae_vector_test' else '.c'))
    if source.suffix=='.py':
        dest=OUT/'sae_vector_test.c'
        dest.write_bytes(subprocess.check_output(['python3',str(source)],cwd=ROOT))
        source=dest
    exe=OUT/(test+('-asan' if SAN else ''))
    run(['clang']+flags+[source,*([ROOT/'compat/sae_broker.c',ROOT/'compat/sae_mgmt.c'] if test=='sae_transport_test' else []),archive,crypto,'-Wl,-dead_strip','-o',exe])
    run([exe])
if not SAN:
    run(['clang']+flags+[ROOT/'tools/nfa-authd.c',archive,crypto,'-framework','IOKit','-framework','CoreFoundation','-Wl,-dead_strip','-o',OUT/'nfa-authd'])
manifest={'userspace_only':True,'radio_backend':'requires paired 0.6.9 kernel transport','h2e':True,'group':19,
          'sanitize':SAN,'archive_sha256':hashlib.sha256(archive.read_bytes()).hexdigest(),
          'compiler':subprocess.check_output(['clang','--version'],text=True).splitlines()[0],
          'flags':flags,
          'source_sha256':{str(p.relative_to(ROOT)):hashlib.sha256(p.read_bytes()).hexdigest()
                           for p in [ROOT/'auth/nfa_sae.c',ROOT/'auth/nfa_sae.h',
                                     ROOT/'auth/nfa_auth_worker.c',ROOT/'auth/nfa_auth_worker.h',
                                     ROOT/'auth/nfa_auth_wire.h',ROOT/'auth/nfa_auth_broker.h',ROOT/'compat/sae_broker.c',
                                     ROOT/'auth/nfa_auth_mgmt.h',ROOT/'compat/sae_mgmt.c',
                                     ROOT/'tools/nfa-authd.c',
                                     ROOT/'scripts/build-sae.py',ROOT/'scripts/sae_dependencies.py']},
          'vendor_lock_sha256':hashlib.sha256((ROOT/'auth/vendor/sources-lock.json').read_bytes()).hexdigest(),
          'libcrypto_sha256':hashlib.sha256(crypto.read_bytes()).hexdigest(),
          'hostap_sources':{s:hashlib.sha256((HOST/s).read_bytes()).hexdigest() for s in sources},
          'artifacts':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in
                       [archive]+[OUT/(t+('-asan' if SAN else '')) for t in
                        ['sae_engine_test','sae_vector_test','sae_wpa_reference','sae_transport_test']]+
                       ([] if SAN else [OUT/'nfa-authd'])}}
(OUT/('sae-build-asan.json' if SAN else 'sae-build.json')).write_text(json.dumps(manifest,indent=2)+'\n')

