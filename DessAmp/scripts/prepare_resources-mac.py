"""Build only DessAmp's player resources in the active target bundle."""
from pathlib import Path
import os,hashlib,shutil
from dessamp_release_licenses import (
 copy_regular_file_no_follow, copy_release_license_bundle, copy_open_regular_source, open_regular_source_no_follow)
from vanta_resources import stage_vanta

FACTORY={'SHFLD-Mix.wav': 'a905249c3c17d6a7a103fe130149d2a4ab81fde0f760056a2e121b368c0a88cd'}
def prepare():
    project=Path(__file__).resolve().parents[1]
    build=Path(os.environ['TARGET_BUILD_DIR']).resolve()
    rel=Path(os.environ['UNLOCALIZED_RESOURCES_FOLDER_PATH'])
    if rel.is_absolute() or '..' in rel.parts or rel.parts[-2:]!=('Contents','Resources'):
        raise ValueError('Expected resources inside a Mac app or plug-in')
    dst=build/rel
    if dst.resolve()!=dst or build==Path('/') or project.parent in dst.parents:
        raise ValueError('Use the separate build directory from tools/build/mac.sh')
    dst.mkdir(parents=True,exist_ok=True)
    for leaf in ('DessAmp','IRs','Fire','PrivateValidation','Amplifiers','models'):
        child=dst/leaf
        if child.is_symlink() or child.exists() and not child.is_dir():
            raise ValueError(f'Unsafe output directory {child}')
        if child.exists():
            shutil.rmtree(child)
    for name in ('Michroma-Regular.ttf','Roboto-Regular.ttf','Roboto-SemiBold.ttf','OFL-Roboto.txt'):
        copy_regular_file_no_follow(project/'resources/fonts'/name,dst/name,project)
    for name in ('studio-cab','studio-cab-blend'):
        filename=name+'@2x.png'
        copy_regular_file_no_follow(project/'resources/DessAmp'/filename,dst/'DessAmp'/filename,project)
    copy_regular_file_no_follow(project/'resources/PrivacyInfo.xcprivacy',dst/'PrivacyInfo.xcprivacy',project)
    copy_release_license_bundle(project.parent,dst)
    factory=Path(os.environ['VANTA_FACTORY_DIR'])
    for name,expected in FACTORY.items():
        source,metadata=open_regular_source_no_follow(factory/name,factory)
        with source:
            if hashlib.sha256(source.read()).hexdigest()!=expected:
                raise RuntimeError(f'Unexpected factory impulse {name}')
            copy_open_regular_source(source,metadata,dst/'IRs'/name)
    stage_vanta(project,dst,os.environ['VANTA_IR_DIR'],os.environ['VANTA_FIRE_DIR'])
if __name__=='__main__':
    prepare()
