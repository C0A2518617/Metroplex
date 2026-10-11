"""Isolated CPU texture/UV contract checks; no Blender required."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('grocery_contract', Path(__file__).resolve().parents[1] / 'scripts/grocery_material_contract.py')
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)


class GroceryContract(unittest.TestCase):
    def packed(self, texture, family):
        return (texture & 127) << 24, (1 << 23) | (1 << 7) | family << 24

    def test_high_bit_isolated(self):
        for tex, family in ((144, 3), (145, 0), (145, 1), (143, 2)):
            flags, asset = self.packed(tex, family)
            self.assertEqual(c.decode_texture_index(flags, asset), tex)
        self.assertEqual(c.decode_texture_index(16 << 24, 1 << 7), 16)
        self.assertEqual(c.decode_texture_index(0, (1 << 7) | (1 << 30)), 0)
        self.assertIsNone(c.grocery_family(*self.packed(143, 0)))
        self.assertIsNone(c.grocery_family(*self.packed(144, 0)))

    def test_produce_no_night_remap(self):
        flags, asset = self.packed(144, 3)
        for cell in range(6):
            for u, v in ((0, 0), (1, 1), (.5, .5)):
                uv = ((cell % 3 + .03 + .94 * u) / 3, (cell // 3 + .03 + .94 * v) / 2)
                self.assertEqual(c.review_uv(*uv, flags, asset, False), uv)
                self.assertEqual(c.review_uv(*uv, flags, asset, True), uv)

    def test_interior_quadrants_and_bleed_guard(self):
        for column in (0, 1):
            flags, asset = self.packed(145, column)
            for night in (False, True):
                low = c.review_uv(-.1, -.1, flags, asset, night)
                high = c.review_uv(1.1, 1.1, flags, asset, night)
                self.assertAlmostEqual(low[0], column * .5 + .015)
                self.assertAlmostEqual(high[0], column * .5 + .485)
                self.assertAlmostEqual(low[1], int(night) * .5 + .015)
                self.assertAlmostEqual(high[1], int(night) * .5 + .485)

    def test_legacy_uv_unchanged_and_material_values(self):
        self.assertEqual(c.review_uv(.2, .8, 6 << 24, 0, True), (.2, .8))
        self.assertEqual(c.review_uv(.2, .8, *self.packed(143, 0), True), (.2, .8))
        self.assertAlmostEqual(c.roughness(204 << 8), .8)
        self.assertEqual(c.emission_strength(0), 0)


if __name__ == '__main__':
    unittest.main()
