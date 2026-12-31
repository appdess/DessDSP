"""Rebuild the production bank in an empty folder and compare exact bytes."""
import hashlib
import os
from pathlib import Path
import runpy
import sys
import tempfile

from bank_files import NAMES


def build():
    scratch, delivered, header = [Path(p).resolve() for p in sys.argv[1:]]
    project = Path(__file__).resolve().parents[1]
    assert project not in [scratch, *scratch.parents]
    script = project / 'tools' / 'synthesize.py'
    checking = True
    with tempfile.TemporaryDirectory(prefix='regeneration-', dir=scratch) as area:
        target = Path(area)
        bank = target / 'IRs'
        design = target / 'Design.h'

        def watch(event, arguments):
            # Scope this regression check to Python file operations during
            # synthesis. This is a dependency check, not a security sandbox.
            if checking and event == 'open' and not isinstance(arguments[0], int):
                p = Path(os.fsdecode(arguments[0])).resolve()
                if target not in p.parents and p.suffix.lower() in (
                        '.wav', '.aiff', '.aif', '.flac', '.f32', '.npy',
                        '.npz', '.csv', '.json', '.nam', '.f64', '.ir'):
                    raise ValueError(f'Unexpected generator input {p}')

        sys.path.insert(0, str(script.parent))
        sys.addaudithook(watch)
        sys.argv = [str(script), '--wav', str(bank), '--header', str(design)]
        runpy.run_path(str(script), run_name='__main__')
        checking = False
        expected = sorted(f'{name}.wav' for name in NAMES)
        assert sorted(f.name for f in bank.iterdir()) == expected
        for name in expected:
            assert (bank / name).read_bytes() == (delivered / name).read_bytes(), name
        assert design.read_bytes() == header.read_bytes()
        print('Rebuilt WAV bank and plug-in header match exactly.')
        print('Design.h', hashlib.sha256(design.read_bytes()).hexdigest())


if __name__ == '__main__':
    build()
