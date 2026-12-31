"""Form a local test bundle. No installer, Developer ID identity or registration."""
import argparse,plistlib,shutil
from pathlib import Path
p=argparse.ArgumentParser()
p.add_argument('kind',choices=['component','vst3'])
p.add_argument('binary',type=Path)
p.add_argument('destination',type=Path)
p.add_argument('license',type=Path)
a=p.parse_args()
au=a.kind=='component'
root=a.destination/('DessCab.'+a.kind)
if root.is_symlink() or (root.exists() and not (root/'Contents/Info.plist').is_file()):
    raise SystemExit('Unsafe build destination')
if (root/'Contents/_CodeSignature').exists():
    raise SystemExit('Choose a fresh directory for an unsigned test bundle.')
if root.exists():
    with (root/'Contents/Info.plist').open('rb') as f:
        if plistlib.load(f).get('CFBundleIdentifier')!='de.dessdynamics.desscab.'+('au' if au else 'vst3'):
            raise SystemExit('Destination belongs to a different project')
if '/Audio/Plug-Ins/' in str(root.resolve()): raise SystemExit('Use a staging directory')
contents=root/'Contents'
(contents/'MacOS').mkdir(parents=True,exist_ok=True)
(contents/'Resources').mkdir(parents=True,exist_ok=True)
meta=dict(CFBundleDevelopmentRegion='en',CFBundleExecutable='DessCab',
  CFBundleIdentifier='de.dessdynamics.desscab.'+('au' if au else 'vst3'),
  CFBundleInfoDictionaryVersion='6.0',CFBundleName='DessCab',
  CFBundlePackageType='BNDL',CFBundleSignature='????',
  CFBundleShortVersionString='0.3.0',CFBundleVersion='0.3.0',
  LSMinimumSystemVersion='13.0',NSHighResolutionCapable=True,
  NSHumanReadableCopyright='DessDynamics · 2026')
if au:
    meta['AudioComponents']=[dict(name='DessDynamics: DessCab',type='aufx',subtype='Dc4x',
        manufacturer='DsDy',version=768,factoryFunction='DessCabFactory',sandboxSafe=True,
        description='DessCab 4x12 cabinet and microphone',tags=['Effects'])]
with (contents/'Info.plist').open('wb') as f:plistlib.dump(meta,f)
dst=contents/'MacOS/DessCab'
if dst.exists():dst.unlink()
shutil.copy(a.binary,dst)
shutil.copyfile(a.license,contents/'Resources'/('AudioUnitSDK-LICENSE.txt' if au else 'VST3-LICENSE.txt'))
(contents/'Resources/Notices.txt').write_text('DessCab 0.3.0\n'+
    ('AudioUnitSDK 1.4.0, Copyright 2000-2025 Apple Inc., Apache-2.0.\n' if au else
     'VST3 SDK 3.8.0, Copyright 2025 Steinberg Media Technologies GmbH, MIT.\n'))
