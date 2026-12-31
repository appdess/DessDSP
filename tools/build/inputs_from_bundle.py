#!/usr/bin/env python3
"""Read just the required factory sounds from a matching local DessAmp bundle."""

import argparse
import hashlib
import os
from pathlib import Path
import plistlib
import re
import runpy
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
SCRIPTS = ROOT / "DessAmp/scripts"
sys.path.insert(0, str(SCRIPTS))
from dessamp_release_licenses import open_regular_source_no_follow
from vanta_resources import DESSCAB, FIRE

FACTORY = runpy.run_path(str(SCRIPTS / "prepare_resources-mac.py"))["FACTORY"]
VERSION = re.search(
    r'^#define PLUG_VERSION_STR "([^"]+)"', (ROOT / "DessAmp/config.h").read_text(), re.M
)[1]
KINDS = {".app": "app", ".component": "audiounit", ".vst3": "vst3"}


def inventory():
    for name, digest in FACTORY.items():
        yield "IRs/" + name, "Factory/" + name, digest
    for name, digest in DESSCAB.items():
        yield "IRs/" + name, "DessCab/" + name, digest
    for name, (stored, _, digest) in FIRE.items():
        yield "Fire/" + stored, "Fire/" + name, digest


def read_file(bundle, name):
    source, info = open_regular_source_no_follow(bundle / name, bundle)
    with source:
        if info.st_size > 16 * 1024 * 1024:
            raise ValueError(f"Oversize resource {name}")
        return source.read(info.st_size + 1)


def prepare(bundle, destination):
    bundle = bundle.expanduser()
    if bundle.is_symlink() or bundle.suffix not in KINDS or not bundle.is_dir():
        raise ValueError("Select an installed DessAmp app, component or VST3")
    bundle = bundle.resolve(strict=True)
    destination = destination.expanduser()
    if destination.exists() or destination.is_symlink():
        raise ValueError("Choose a new directory")
    destination = destination.resolve()
    for parent in destination.parents:
        if parent in (ROOT, bundle) or (parent / ".git").exists():
            raise ValueError("Keep the sounds outside the bundle and source checkouts")
    info = plistlib.loads(read_file(bundle, "Contents/Info.plist"))
    expected = f"com.AlexanderDess.{KINDS[bundle.suffix]}.DessAmpVanta"
    if (info.get("CFBundleIdentifier") != expected
            or info.get("CFBundleShortVersionString") != VERSION):
        raise ValueError(f"Expected DessAmp {VERSION} for {bundle.suffix}")

    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".dessamp-import-", dir=destination.parent) as tmp:
        result = Path(tmp) / "inputs"
        for source, target, digest in inventory():
            data = read_file(bundle, "Contents/Resources/" + source)
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError(f"Resource does not match this revision: {source}")
            path = result / target
            path.parent.mkdir(parents=True, exist_ok=True, mode=0o700)
            with path.open("xb") as out:
                out.write(data)
            path.chmod(0o600)
        result.chmod(0o700)
        if destination.exists() or destination.is_symlink():
            raise ValueError("Destination appeared during import")
        result.rename(destination)
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    os.umask(0o077)
    try:
        print(prepare(args.bundle, args.destination))
    except (OSError, ValueError, RuntimeError, plistlib.InvalidFileException) as exc:
        raise SystemExit(f"Could not prepare local inputs. {exc}")
