"""Private host only. The head excerpt never enters the plug-in bundles."""
from pathlib import Path
import sys,shutil,plistlib
import numpy as np
import soundfile as sf
exe,head,stage=map(Path,sys.argv[1:])
root=stage/'DessCab Listen.app'
if root.is_symlink() or '/Applications/' in str(root.resolve()):raise SystemExit('Use staging only')
contents=root/'Contents'
meta=dict(CFBundleIdentifier='de.dessdynamics.desscab.listen',CFBundlePackageType='APPL',
          CFBundleExecutable='DessCabListen',CFBundleName='DessCab Listen',CFBundleIconFile='DessCab.icns',CFBundleVersion='0.3.0',
          CFBundleShortVersionString='0.3.0',CFBundleInfoDictionaryVersion='6.0',
          LSMinimumSystemVersion='13.0',NSHighResolutionCapable=True,NSPrincipalClass='NSApplication')
if (contents/'_CodeSignature').exists():
    raise SystemExit('Choose a fresh staging directory for an unsigned test player.')
if root.exists():
    with (contents/'Info.plist').open('rb') as f:
        assert plistlib.load(f)['CFBundleIdentifier']==meta['CFBundleIdentifier']
(contents/'MacOS').mkdir(parents=True,exist_ok=True)
(contents/'Resources').mkdir(parents=True,exist_ok=True)
with (contents/'Info.plist').open('wb') as f:plistlib.dump(meta,f)
dst=contents/'MacOS/DessCabListen'
if dst.exists():dst.unlink()
shutil.copy(exe,dst)
shutil.copyfile(exe.parent/'DessCab.icns',contents/'Resources/DessCab.icns')
x,sr=sf.read(head)
assert sr==48000 and x.ndim==1 and len(x)>=419520
x[160320:419520].astype('<f4').tofile(contents/'Resources/Loop.f32')
