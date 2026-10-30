import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from texture_manifest import read_texture_manifest


class ManifestTests(unittest.TestCase):
    def parse(self, text):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'textures.manifest'
            path.write_text(text, encoding='utf-8')
            return read_texture_manifest(path)

    def test_sparse_reverse_ids_and_optional_dimension(self):
        rows = self.parse('texture|4000000000|sign|sign.png|Emissive|a|s|l|1024\n'
                          'texture|2001|wall|wall.png|BaseColor|a|s|l\n')
        self.assertEqual([(row[0], row[2]) for row in rows], [(2001, 512), (4000000000, 1024)])

    def test_more_than_one_array_of_logical_sources(self):
        rows = self.parse('\n'.join(f'texture|{i}|wall{i}|same.png|BaseColor|a|s|l'
                                     for i in range(5000, 2499, -1)))
        self.assertEqual(len(rows), 2501)
        self.assertEqual(rows[0][0], 2500)

    def test_invalid_dimension_and_duplicate(self):
        for text in ('texture|1|a|a.png|BaseColor|a|s|l|2048',
                     'texture|1|a|a.png|BaseColor|a|s|l\ntexture|1|b|b.png|BaseColor|a|s|l'):
            with self.assertRaises(ValueError):
                self.parse(text)


if __name__ == '__main__':
    unittest.main()
