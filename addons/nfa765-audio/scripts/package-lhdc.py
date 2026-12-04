#!/usr/bin/env python3
"""Archive the native LHDC experiment, corresponding source, and validation."""
from pathlib import Path
import datetime,hashlib,json,shutil,subprocess,zipfile

root=Path(__file__).resolve().parent.parent
stamp=datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
folder=Path.home()/'Desktop'/f'NFA765-LHDC-0.2.0-实验版-{stamp}'
folder.mkdir()
for name in ['src','tools','scripts','tests','third_party']:
    shutil.copytree(root/name,folder/name,ignore=shutil.ignore_patterns('__pycache__','*.pyc'))
for path in list(root.glob('*.command'))+list(root.glob('*.md'))+[root/'VERSION']:
    shutil.copy2(path,folder/path.name)
(folder/'build').mkdir()
for name in ['NFA765 aptX Auto.app','NfaAptx.driver','NfaLhdc.driver']:
    shutil.copytree(root/'build'/name,folder/'build'/name)
for name in ['classic_channel_probe','lhdc_channel_probe','audio_output','bridge_setup','lhdc_bridge_setup',
             'native_ui','native_connect','native_disconnect','libfreeaptx.dylib','libNfaAptxComponent.dylib']:
    shutil.copy2(root/'build'/name,folder/'build'/name)
shutil.copytree(root/'research/lhdc',folder/'research/lhdc',ignore=shutil.ignore_patterns('linux-x86_64'))
for bundle in ['NFA765 aptX Auto.app','NfaAptx.driver','NfaLhdc.driver']:
    subprocess.run(['/usr/bin/codesign','--verify','--deep','--strict',str(folder/'build'/bundle)],check=True)
files=sorted(p for p in folder.rglob('*') if p.is_file())
manifest=dict(version='0.2.0-experimental',baseVersion='0.5',
    files={str(p.relative_to(folder)):hashlib.sha256(p.read_bytes()).hexdigest() for p in files})
(folder/'MANIFEST.sha256.json').write_text(json.dumps(manifest,ensure_ascii=False,indent=2)+'\n')
archive=folder.parent/(folder.name+'.zip')
with zipfile.ZipFile(archive,'w',zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for p in sorted(folder.rglob('*')):z.write(p,str(p.relative_to(folder.parent)))
with zipfile.ZipFile(archive) as z:assert z.testzip() is None
result=dict(directory=str(folder),fileCount=len(files)+1,zip=str(archive),
            sha256=hashlib.sha256(archive.read_bytes()).hexdigest(),zipBytes=archive.stat().st_size)
(root/'research/latest-lhdc-package.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
print(json.dumps(result,ensure_ascii=False,indent=2))
