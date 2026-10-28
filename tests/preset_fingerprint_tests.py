"""Exercise preset change and Ninja regeneration prerequisites in isolation."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/preset_fingerprint.py"


class PresetFingerprintTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        scripts = self.root / "scripts"
        scripts.mkdir()
        shutil.copyfile(SCRIPT, scripts / SCRIPT.name)
        self.script = scripts / SCRIPT.name
        self.build = self.root / "build/web-ui-release"
        self.build.mkdir(parents=True)
        self.preset = self.root / "CMakePresets.json"
        self.preset.write_text('{"version": 6}')
        (self.build / "CMakeCache.txt").write_text("fixture=ON")
        (self.build / "build.ninja").write_text("fixture")

    def run_script(self, mode):
        return subprocess.run([sys.executable, str(self.script), mode], capture_output=True).returncode

    def test_refresh_and_missing_files(self):
        self.assertEqual(self.run_script("check"), 1)
        self.assertEqual(self.run_script("write"), 0)
        self.assertEqual(self.run_script("check"), 0)
        for name in ("build.ninja", "CMakeCache.txt"):
            path = self.build / name
            original = path.read_text()
            path.unlink()
            self.assertEqual(self.run_script("check"), 1)
            path.write_text(original)
        self.assertEqual(self.run_script("check"), 0)

    def test_preset_user_preset_and_cache_changes(self):
        self.assertEqual(self.run_script("write"), 0)
        for path, content in ((self.preset, '{"version": 5}'),
                              (self.root / "CMakeUserPresets.json", '{"version": 6}'),
                              (self.build / "CMakeCache.txt", "fixture=OFF")):
            path.write_text(content)
            self.assertEqual(self.run_script("check"), 1)
            self.assertEqual(self.run_script("write"), 0)
            self.assertEqual(self.run_script("check"), 0)

    def test_included_preset_always_reconfigures(self):
        self.assertEqual(self.run_script("write"), 0)
        self.preset.write_text('{"version": 6, "include": ["other.json"]}')
        self.assertEqual(self.run_script("check"), 1)
        self.assertEqual(self.run_script("write"), 0)
        self.assertFalse((self.build / "metroplex-preset.sha256").exists())
        self.assertEqual(self.run_script("check"), 1)


if __name__ == "__main__":
    unittest.main()
