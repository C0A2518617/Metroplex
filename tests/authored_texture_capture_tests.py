"""Stable texture IDs survive the production export/review boundary."""
import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('capture_contract', ROOT / 'tools/scripts/capture_building.py')
capture = importlib.util.module_from_spec(spec)
spec.loader.exec_module(capture)


class AuthoredTextureCapture(unittest.TestCase):
    def test_old_and_extended_vertex_rows(self):
        with tempfile.TemporaryDirectory() as temporary:
            mesh = Path(temporary) / 'fixture.mesh'
            legacy_flags = 16 << 24
            photo_flags = (1 << 23) | (1 << 7)
            mesh.write_text('3 0\n'
                f'0 0 0 1 1 1 1 0 {legacy_flags} 0 0 0\n'
                f'0 0 0 1 1 1 1 0 {legacy_flags} 0 0 {photo_flags} 0\n'
                f'0 0 0 1 1 1 1 0 {legacy_flags} 0 0 {photo_flags} 2000\n', encoding='utf-8')
            self.assertEqual(capture.referenced_textures([mesh]), {16, 144, 2000})

    def test_sparse_reordered_manifest_uses_identity(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            directory = root / 'assets_source/textures/buildings'
            directory.mkdir(parents=True)
            (directory / 'target.png').write_bytes(b'target source')
            (directory / 'unrelated.png').write_bytes(b'unrelated source')
            (directory / 'textures.manifest').write_text(
                'texture|2000|target|target.png|BaseColor|test|generated|project\n'
                'texture|1|unrelated|unrelated.png|BaseColor|test|generated|project\n', encoding='utf-8')
            mesh = root / 'fixture.mesh'
            mesh.write_text('1 0\n0 0 0 1 1 1 1 0 2147483648 0 0 0 2000\n', encoding='utf-8')
            previous = capture.REPOSITORY
            try:
                capture.REPOSITORY = root
                verified = capture.validate_textures([mesh], root / 'texture-cache')
            finally:
                capture.REPOSITORY = previous
            self.assertEqual(verified[0]['texture_id'], 2000)
            self.assertEqual((root / 'texture-cache/target.png').read_bytes(), b'target source')

    def test_invalid_vertex_is_rejected(self):
        with tempfile.TemporaryDirectory() as temporary:
            mesh = Path(temporary) / 'fixture.mesh'
            mesh.write_text('1 0\n0 0 0 1 1 1 1 0 0 0 0\n', encoding='utf-8')
            with self.assertRaises(capture.CaptureError):
                capture.referenced_textures([mesh])


if __name__ == '__main__':
    unittest.main()
