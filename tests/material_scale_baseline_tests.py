"""Contracts that keep visual capture and renderer timing evidence separate."""
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
import material_scale_baseline as baseline


class BaselineContracts(unittest.TestCase):
    def setUp(self):
        self.recipe = json.loads((ROOT / 'scripts/material_scale_scenes.json').read_text(encoding='utf-8'))
        self.scene = self.recipe['scenes'][0]

    def test_recipe_and_camera_matrix(self):
        baseline.validate_recipe(self.recipe)
        self.assertEqual(len(self.recipe['scenes']), 3)
        self.assertEqual(sum(len(s['bands']) for s in self.recipe['scenes']), 9)
        self.recipe['scenes'].append(dict(self.scene))
        with self.assertRaises(ValueError):
            baseline.validate_recipe(self.recipe)

    def test_no_player_save_or_profile_override_in_fixture(self):
        self.scene['fixture'].append('--perf-city-source=C:/player/save.city')
        with self.assertRaises(ValueError):
            baseline.validate_recipe(self.recipe)

    def test_motion_has_no_readback_or_fps_cap(self):
        for motion in ('pan', 'zoom'):
            args = baseline.command_for(Path('game.exe'), self.recipe, self.scene, motion, 'normal', Path('isolated'))
            self.assertNotIn('--perf-scene-capture', args)
            self.assertNotIn('--perf-cap-60', args)
            self.assertIn('--perf-no-ui-preview', args)
            self.assertIn('--perf-paused', args)
            self.assertIn('--perf-time-based-camera' if motion == 'pan' else '--perf-time-based-zoom', args)

    def test_capture_is_static_and_has_readback(self):
        args = baseline.command_for(Path('game.exe'), self.recipe, self.scene, 'capture', 'near', Path('isolated'))
        self.assertIn('--perf-scene-png', args)
        self.assertIn('--perf-still-camera', args)
        self.assertIn('--perf-frozen-animation', args)
        self.assertNotIn('--perf-time-based-zoom', args)

    def test_historical_zoom_requires_explicit_switch(self):
        args = baseline.command_for(Path('game.exe'), self.recipe, self.scene, 'zoom', 'normal', Path('isolated'), True)
        self.assertIn('--perf-zoom-sweep', args)
        self.assertNotIn('--perf-time-based-zoom', args)

    def test_live_motion_does_not_change_visual_capture(self):
        motion = baseline.command_for(Path('game.exe'), self.recipe, self.scene, 'pan', 'normal', Path('isolated'), simulation='live')
        self.assertIn('--perf-fixed-speed=1', motion)
        self.assertIn('--perf-warmup-paused', motion)
        self.assertNotIn('--perf-paused', motion)
        capture = baseline.command_for(Path('game.exe'), self.recipe, self.scene, 'capture', 'normal', Path('isolated'), simulation='live')
        self.assertIn('--perf-paused', capture)
        self.assertNotIn('--perf-fixed-speed=1', capture)

    def test_visual_fps_cannot_enter_motion_summary(self):
        summary = baseline.motion_summary([{'mode': 'capture', 'performance': {'fps': 999}}])
        self.assertEqual(summary, {})

    def test_empty_frames_preserve_validation_error(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'perf.txt').write_text('dynamic_resolution_target_ms=0\n', encoding='utf-8')
            (folder / 'perf.txt.frames.csv').write_text('frame_ms,camera_world_height\n', encoding='utf-8')
            _, errors, motion = baseline.check_run(folder, self.recipe, self.scene, 'pan', 'normal', False)
            self.assertIn('Invalid or empty raw frame timings', errors)
            self.assertIsNone(motion['height_min'])

    def test_missing_pose_is_not_accepted_as_nan(self):
        with tempfile.TemporaryDirectory() as directory:
            folder = Path(directory)
            (folder / 'perf.txt').write_text('dynamic_resolution_target_ms=0\n', encoding='utf-8')
            (folder / 'perf.txt.frames.csv').write_text('frame_ms,camera_world_height\n16,150\n', encoding='utf-8')
            _, errors, _ = baseline.check_run(folder, self.recipe, self.scene, 'pan', 'normal', False)
            self.assertIn('Camera yaw differs from recipe', errors)
            self.assertIn('Pan origin differs from fixed target', errors)

    def test_material_counters_are_deltas_not_summed(self):
        data = baseline.summarize_material_metrics({'material_pool_evictions_first': '100',
            'material_pool_evictions_last': '107', 'material_pool_upload_bytes_total': '4096'})
        self.assertEqual(data['material_pool_evictions_delta_since_first_sample'], 7)
        self.assertEqual(data['material_pool_upload_bytes_total'], 4096)
        self.assertEqual(baseline.summarize_material_metrics({})['available'], False)


if __name__ == '__main__':
    unittest.main()
