#!/usr/bin/env python3
"""Verify pinned userspace sources; optionally build local static libcrypto.

All output stays in build/AUTH. No system installation or privileged action.
"""
from pathlib import Path
import hashlib, json, subprocess, sys
ROOT=Path(__file__).resolve().parent.parent
VENDOR=ROOT/'auth/vendor'
def verify_sources():
    expected=json.loads((VENDOR/'sources-lock.json').read_text())
    for name,files in expected.items():
        base=VENDOR/name
        actual={str(p.relative_to(base)) for p in base.rglob('*') if p.is_file()}
        if actual!=set(files):raise RuntimeError('Vendor source file list changed: '+name)
        for rel,digest in files.items():
            p=base/rel
            if p.is_symlink() or hashlib.sha256(p.read_bytes()).hexdigest()!=digest:
                raise RuntimeError('Vendor source differs from archive: '+str(p))
    return expected
def build():
    verify_sources()
    source=VENDOR/'openssl-3.5.9';out=ROOT/'build/AUTH/openssl'
    out.mkdir(parents=True,exist_ok=True)
    config=['darwin64-x86_64-cc','no-shared','no-tests','no-apps','no-docs',
            'no-legacy','no-engine','-mmacosx-version-min=15.5']
    subprocess.run([str(source/'Configure')]+config,cwd=out,check=True)
    subprocess.run(['make','-j6','build_libs'],cwd=out,check=True)
    manifest={'source_archive':json.loads((VENDOR/'openssl-source.json').read_text()),
              'configure':config,'userspace_only':True,
              'sha256':hashlib.sha256((out/'libcrypto.a').read_bytes()).hexdigest()}
    (out.parent/'libcrypto-build.json').write_text(json.dumps(manifest,indent=2)+'\n')
if __name__=='__main__':
    if sys.argv[1:]==['build']:build()
    elif sys.argv[1:] in [[],['verify']]:
        tree=verify_sources();print('Pinned auth sources verified:',sum(map(len,tree.values())),'files')
    else:raise SystemExit('Usage: python3 scripts/sae_dependencies.py [verify|build]')
