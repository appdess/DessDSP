"""Exercise the bundle importer without any artist's recordings or models."""
import hashlib
import importlib.util
from pathlib import Path
import plistlib
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("inputs", ROOT / "tools/build/inputs_from_bundle.py")
inputs = importlib.util.module_from_spec(SPEC)
with patch.object(sys, "path", sys.path.copy()):
    SPEC.loader.exec_module(inputs)


def digest(value):
    return hashlib.sha256(value).hexdigest()


class BuildInputs(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()
        self.output = self.root / "private"
        self.bundle = self.root / "test.app"
        self.resources = self.bundle / "Contents/Resources"
        self.plist = self.resources.parent / "Info.plist"
        for name, value in [("IRs/mix.wav", b"mix"), ("IRs/test.wav", b"speaker"),
                            ("Fire/Original.dess", b"fire"), ("IRs/other.wav", b"ignore")]:
            path = self.resources / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(value)
        self.identity()
        overrides = patch.multiple(inputs, FACTORY={"mix.wav": digest(b"mix")},
                                   DESSCAB={"test.wav": digest(b"speaker")},
                                   FIRE={"0.dess": ("Original.dess", 4, digest(b"fire"))})
        overrides.start()
        self.addCleanup(overrides.stop)

    def identity(self, kind="app", version=inputs.VERSION):
        self.plist.write_bytes(plistlib.dumps({
            "CFBundleIdentifier": f"com.AlexanderDess.{kind}.DessAmpVanta",
            "CFBundleShortVersionString": version,
        }))

    def test_import_only_required_inputs_in_all_formats(self):
        for suffix, kind in inputs.KINDS.items():
            with self.subTest(suffix=suffix):
                self.identity(kind)
                bundle = self.bundle.rename(self.bundle.with_suffix(suffix))
                out = inputs.prepare(bundle, self.output.with_suffix(suffix))
                self.assertEqual(out.stat().st_mode & 0o777, 0o700)
                files = {p.relative_to(out).as_posix():p.read_bytes()
                         for p in out.rglob("*") if p.is_file()}
                self.assertEqual(files, {"Factory/mix.wav": b"mix", "DessCab/test.wav": b"speaker",
                                         "Fire/0.dess": b"fire"})
                self.assertTrue(all((out / f).stat().st_mode & 0o777 == 0o600 for f in files))
                bundle.rename(self.bundle)

    def reject(self, output=None):
        with self.assertRaises((OSError, RuntimeError, ValueError)):
            inputs.prepare(self.bundle, output or self.output)
        self.assertFalse((output or self.output).exists())
        self.assertFalse(list(self.root.rglob(".dessamp-import-*")))

    def test_different_product_or_release(self):
        self.identity("different")
        self.reject()
        self.identity(version="0.0.0")
        self.reject()

    def test_reject_tampering_even_after_other_files_passed(self):
        model = self.resources / "Fire/Original.dess"
        model.write_bytes(b"fake")
        self.reject()
        model.unlink()
        self.reject()

    def test_reject_link_in_a_resource_path(self):
        folder = self.resources / "Fire"
        folder.rename(self.root / "outside")
        folder.symlink_to(self.root / "outside", target_is_directory=True)
        self.reject()
        folder.unlink()
        folder.mkdir()
        (folder / "Original.dess").symlink_to(self.root / "outside/Original.dess")
        self.reject()

    def test_refuse_versioned_tree_and_bundle(self):
        repo = self.root / "repo"
        repo.mkdir()
        (repo / ".git").write_text("gitdir: ../worktree")
        self.reject(repo / "assets/private")
        self.reject(self.bundle / "private")

    def test_existing_folder_and_broken_link_stay_untouched(self):
        self.output.mkdir()
        with self.assertRaises(ValueError):
            inputs.prepare(self.bundle, self.output)
        self.assertEqual(list(self.output.iterdir()), [])
        self.output.rmdir()
        self.output.symlink_to(self.root / "missing")
        with self.assertRaises(ValueError):
            inputs.prepare(self.bundle, self.output)
        self.assertTrue(self.output.is_symlink())


if __name__ == "__main__":
    unittest.main()
