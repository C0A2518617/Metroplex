import copy
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import capture_scene as scene


class CaptureSceneTests(unittest.TestCase):
    def setUp(self):
        self.data = {'terrain': 'flat', 'tracks': [{'lanes': 1, 'structure': 'ground',
                     'arc': {'radius': 150, 'angle': 60, 'start': [0, 0], 'heading': 0, 'approach': 60}}],
                     'camera': {'preset': 'head'}}

    def test_expand_and_validation(self):
        text = scene.expand_scene(self.data)
        self.assertIn('track 1 ground 19 ', text)
        self.assertIn('camera head', text)
        invalid = copy.deepcopy(self.data)
        invalid['tracks'][0]['lanes'] = 5
        with self.assertRaises(ValueError): scene.expand_scene(invalid)
        invalid = copy.deepcopy(self.data)
        invalid['tracks'][0]['arc']['radius'] = float('nan')
        with self.assertRaises(ValueError): scene.expand_scene(invalid)

    def test_set_and_sweep_do_not_mutate_source(self):
        variants = scene.expand_sweep(self.data, ['camera.preset=top'], 'tracks.0.arc.radius=25,40')
        self.assertEqual([v['tracks'][0]['arc']['radius'] for _, v in variants], [25, 40])
        self.assertEqual(variants[0][1]['camera']['preset'], 'top')
        self.assertEqual(self.data['tracks'][0]['arc']['radius'], 150)
        with self.assertRaises(ValueError): scene.set_path(self.data, 'tracks.2.arc.radius=40')

    def test_distance_scale_expansion_validation_and_overrides(self):
        self.assertIn('camera head 1\n', scene.expand_scene(self.data))
        for value in (0.3, 0.7, 3.0):
            variant = copy.deepcopy(self.data)
            variant['camera']['distance_scale'] = value
            self.assertIn(f"camera head {value:.17g}\n", scene.expand_scene(variant))
        for value in (0.29, 3.01, True, '1', float('nan'), float('inf')):
            variant = copy.deepcopy(self.data)
            variant['camera']['distance_scale'] = value
            with self.subTest(value=value), self.assertRaises(ValueError):
                scene.expand_scene(variant)
        variants = scene.expand_sweep(self.data, ['camera.distance_scale=0.7'],
                                      'camera.distance_scale=0.3,3')
        self.assertEqual([v['camera']['distance_scale'] for _, v in variants], [0.3, 3])
        self.assertNotEqual(scene.cache_key(self.data), scene.cache_key(variants[0][1]))
        self.assertNotIn('distance_scale', self.data['camera'])
        direct = copy.deepcopy(self.data)
        direct['camera'] = {'eye': [0, 1, 2], 'target': [0, 0, 0], 'fov': 60, 'distance_scale': 0.7}
        self.assertIn('camera direct 0 1 2 0 0 0 60\n', scene.expand_scene(direct))

    def test_catenary_and_signal_flags(self):
        text = scene.expand_scene(self.data)
        self.assertIn('catenary 0\n', text)
        self.assertIn('signals 0\n', text)
        for name in ('catenary', 'signals'):
            for value in (True, False):
                variant = copy.deepcopy(self.data)
                variant[name] = value
                self.assertIn(f'{name} {int(value)}\n', scene.expand_scene(variant))
            for value in (0, 1, 'true', None):
                variant = copy.deepcopy(self.data)
                variant[name] = value
                with self.subTest(name=name, value=value), self.assertRaises(ValueError):
                    scene.expand_scene(variant)

    def test_cache_key_depends_on_content_not_order(self):
        reordered = dict(reversed(list(self.data.items())))
        self.assertEqual(scene.cache_key(self.data), scene.cache_key(reordered))
        changed = copy.deepcopy(self.data)
        scene.set_path(changed, 'tracks.0.arc.radius=40')
        self.assertNotEqual(scene.cache_key(self.data), scene.cache_key(changed))


if __name__ == '__main__': unittest.main()
