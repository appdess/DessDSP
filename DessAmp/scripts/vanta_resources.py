"""Original artwork and hash-bound private bank for the four-head player."""
import hashlib
from pathlib import Path

from dessamp_release_licenses import (
    copy_open_regular_source,
    copy_regular_file_no_follow,
    open_regular_source_no_follow,
)

DESSCAB = {
    "Three 412.wav": "fd5e443956e113ae3f2d081936c0f135942637f3e943388667d3fbab2cf8a7bf",
    "BASALT.wav": "47474b8925d449eaee2065a72da4fd44c4ef510ee99cb65ecae1211b89a09196",
    "Grove 412.wav": "773eededae3e5a376ca96c7effcc47befef80b700c06876cdfb46455e1740507"
}


# A tightly bounded subset of the owner's private listening bank. No other
# models, reference processors, cabinets or recordings enter Vanta.
FIRE = {
    "0.dess": ("Original.dess", 273558, "83636a24f0217e888495be26e7cf0e8f790a39e430317b6059366a6f72393e1d"),
    "1.dess": ("Tight.dess", 342766, "eb1fbb6eed1d7e27eeed6c14914de25a5bf7cca48b289b128ee322987c5755e5"),
    "2.dess": ("Focus.dess", 342829, "198155414e2556b844fef005f4bce9afd938aaf5213e0163f9a72f45063511a9"),
    "fire-both.nam": ("Both.nam", 340846, "3a8bc5ec75b56bcef7c50dcd4313eb7564f7a19a18cd331042a5b186672fa696"),
}


def stage_vanta(project, destination, ir_folder, fire_folder):
    """Only the three original DessCab IRs may extend the factory bank."""
    project, destination = Path(project), Path(destination)
    art = project / "resources" / "Vanta"
    copy_regular_file_no_follow(
        art / "head@2x.png", destination / "DessAmp/vanta@2x.png", project
    )
    for name in ("green", "blue", "fire", "dial", "switch", "mic", "pedals-pre", "pedals-post", "treadle"):
        copy_regular_file_no_follow(
            art / f"{name}@2x.png", destination / f"DessAmp/vanta-{name}@2x.png", project
        )
    if not fire_folder or not ir_folder:
        raise RuntimeError("The private Vanta build needs VANTA_FIRE_DIR and VANTA_IR_DIR")
    root = Path(fire_folder)
    for name, (target, length, digest) in FIRE.items():
        source, metadata = open_regular_source_no_follow(root / name, root)
        with source:
            if metadata.st_size != length or hashlib.sha256(source.read()).hexdigest() != digest:
                raise RuntimeError(f"Unexpected DessFire model in {name}")
            copy_open_regular_source(source, metadata, destination / "Fire" / target)
    root = Path(ir_folder)
    for name, digest in DESSCAB.items():
        source, metadata = open_regular_source_no_follow(root / name, root)
        with source:
            if metadata.st_size != 12332 or hashlib.sha256(source.read()).hexdigest() != digest:
                raise RuntimeError(f"Unexpected DessCab IR content in {name}")
            copy_open_regular_source(source, metadata, destination / "IRs" / name)
    for name in ("three", "basalt", "grove"):
        filename = f"studio-cab-{name}@2x.png"
        copy_regular_file_no_follow(art / filename, destination / "DessAmp" / filename, project)
