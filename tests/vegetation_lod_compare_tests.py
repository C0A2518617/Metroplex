"""Comparison evidence must reject mismatched conditions and preserve RGB facts."""
import copy
import csv
import json
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'scripts'))
from PIL import Image
import vegetation_lod_compare as compare


def fixture(folder, after=False):
    folder.mkdir()
    case = folder / 'shore-capture-normal-1'
    case.mkdir()
    image = Image.new('RGB', (32, 24), (20, 100, 30))
    if after:
        image.putpixel((16, 12), (21, 100, 30))
    image.save(case / 'perf.txt.scene.png')
    with (case / 'perf.txt.frames.csv').open('w', newline='') as stream:
        writer = csv.writer(stream)
        writer.writerow(('frame_ms', 'render_scale', 'pre_sim_ms', 'render_call_ms'))
        for value in (1, 2, 4, 100):
            writer.writerow((value + 1, 1, value, 1))
    actual = {key: '0' for key in ('terrain_generator', 'terrain_fixture', 'terrain_seed', 'actual_population',
              'actual_city_active', 'requested_speed_at_end', 'dynamic_resolution_target_ms', 'camera_pitch',
              'camera_yaw', 'camera_fov', 'camera_target_height', 'camera_x', 'camera_z', 'camera_eye_x',
              'camera_eye_y', 'camera_eye_z', 'vsync')}
    actual.update(width='32', height='24', graphics='1', weather='clear', render_scale_mean='1',
                  render_scale_minimum='1', camera_height='240', gpu_vegetation_ms='12.5', api_draw_vegetation='100')
    run = {'scene': 'shore', 'mode': 'capture', 'band': 'normal', 'status': 'passed', 'validation_errors': [],
           'simulation': 'paused', 'actual': actual, 'motion': {'frames': 4},
           'image_sha256': compare.digest(case / 'perf.txt.scene.png'),
           'command': ['game.exe', '--time-of-day=13.5', '--month=7', '--weather=clear', '--perf-paused',
                       '--perf-frozen-animation', '--perf-still-camera', f'--perf-profile={case}/profile']}
    manifest = {'status': 'passed', 'identity': {'exe_sha256': 'a' * 64, 'shader_sha256': {'basic.cso': 'b' * 64}},
                'staged_material_sha256': {'assets/textures/a.png': 'c' * 64}, 'hardware': {'test': True},
                'recipe': {'width': 32, 'height': 24, 'hour': 13.5, 'month': 7, 'weather': 'clear', 'graphics': 1,
                           'tuning': {'renderScale': 1}, 'scenes': [{'id': 'shore', 'fixture': ['--seed=1'],
                            'camera': {'x': 0}, 'bands': {'normal': 240}}]}, 'runs': [run]}
    compare.save_json(folder / 'manifest.json', manifest)
    return manifest


class ComparisonTests(unittest.TestCase):
    def test_single_rgb_byte_change_is_never_exact(self):
        a = Image.new('RGB', (100, 100), 'black')
        b = a.copy(); b.putpixel((99, 99), (1, 0, 0))
        metrics = compare.pixel_metrics(a, b)
        self.assertFalse(metrics['exact_rgb_bytes_equal'])
        self.assertEqual(metrics['changed_pixel_count'], 1)
        self.assertEqual(metrics['absolute_rgb_error_sum'], 1)
        self.assertEqual(metrics['mae_rgb_0_255'], 1 / 30000)

    def test_color_area_tracks_loss_not_alpha_or_resized_thumbnails(self):
        a = Image.new('RGB', (4, 4), (0, 128, 0))
        b = Image.new('RGB', (4, 4), (128, 0, 0))
        metric = compare.pixel_metrics(a, b)
        self.assertEqual(metric['color_coverage']['green']['delta_percentage_points'], -100)
        self.assertEqual(metric['coarse_rgb_histogram_total_variation'], 1)

    def test_p95_and_max_preserve_cpu_stall(self):
        stats = compare.statistics_for([1] * 19 + [6000])
        self.assertEqual(stats['p95'], 1)
        self.assertEqual(stats['max'], 6000)
        self.assertEqual(stats['samples'], 20)

    def test_missing_new_counter_is_not_zero(self):
        before = {'timings_ms': {}, 'reported_counters': {'gpu_vegetation_ms': 10}}
        after = {'timings_ms': {}, 'reported_counters': {'gpu_vegetation_ms': 5, 'vegetation_billboard_draws': 20}}
        result = compare.compare_metrics(before, after)
        self.assertIsNone(result['counters']['vegetation_billboard_draws']['before'])
        self.assertIsNone(result['counters']['vegetation_billboard_draws']['delta'])

    def test_capture_conditions_are_required_even_for_identical_pixels(self):
        with tempfile.TemporaryDirectory() as temp:
            manifest = fixture(Path(temp) / 'before')
            for key, value in (('camera_yaw', '0.1'), ('render_scale_minimum', '.5'), ('camera_pitch', 'nan'),
                               ('camera_target_height', '.0014')):
                changed = copy.deepcopy(manifest)
                changed['runs'][0]['actual'][key] = value
                with self.subTest(key=key), self.assertRaises(ValueError):
                    compare.validate_pair(manifest, changed, manifest['runs'][0], changed['runs'][0])
            changed = copy.deepcopy(manifest)
            changed['runs'][0]['command'].append('--month=8')
            with self.assertRaises(ValueError):
                compare.validate_pair(manifest, changed, manifest['runs'][0], changed['runs'][0])

    def test_motion_endpoint_height_is_recorded_but_path_still_must_match(self):
        with tempfile.TemporaryDirectory() as temp:
            original = fixture(Path(temp) / 'before')
            for mode in ('pan', 'zoom'):
                before = copy.deepcopy(original)
                run = before['runs'][0]
                run['mode'] = mode
                run['command'].remove('--perf-still-camera')
                flag = 'perf_time_based_camera' if mode == 'pan' else 'perf_time_based_zoom'
                run['command'].append('--' + flag.replace('_', '-'))
                run['actual'].update({flag: '1', 'perf_time_based_pan_origin_x': '0'})
                after = copy.deepcopy(before)
                after['runs'][0]['actual']['camera_target_height'] = '.0014'
                result = compare.validate_pair(before, after, run, after['runs'][0])
                self.assertEqual(result['terminal_target_height']['after'], .0014)
                self.assertNotIn('camera_target_height', result['matched_actual_fields'])
                key = 'perf_time_based_pan_origin_x' if mode == 'pan' else 'camera_x'
                after['runs'][0]['actual'][key] = '1'
                with self.subTest(mode=mode), self.assertRaises(ValueError):
                    compare.validate_pair(before, after, run, after['runs'][0])

    def test_real_pair_artifacts_and_hash_rejection(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            fixture(root / 'before'); fixture(root / 'after', after=True)
            output = root / 'review'
            report = compare.compare(root / 'before', root / 'after', output)
            self.assertEqual(report['pairs'][0]['pixels']['absolute_rgb_error_sum'], 1)
            self.assertTrue((output / 'index.html').is_file())
            self.assertTrue((output / 'contact-sheet.png').is_file())
            with Image.open(output / report['pairs'][0]['images']['side_by_side']) as pair:
                self.assertEqual(pair.size, (64, 60))
                self.assertEqual(pair.getpixel((16, 48)), (20, 100, 30))
                self.assertEqual(pair.getpixel((48, 48)), (21, 100, 30))
            Image.new('RGB', (32, 24), 'red').save(root / 'after/shore-capture-normal-1/perf.txt.scene.png')
            with self.assertRaisesRegex(ValueError, 'SHA256'):
                compare.compare(root / 'before', root / 'after', root / 'invalid')
            self.assertFalse((root / 'invalid').exists())

    def test_changed_materials_are_not_attributed_to_lod(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            fixture(root / 'before'); after = fixture(root / 'after')
            after['staged_material_sha256']['assets/textures/a.png'] = 'd' * 64
            compare.save_json(root / 'after/manifest.json', after)
            with self.assertRaisesRegex(ValueError, 'material hashes'):
                compare.compare(root / 'before', root / 'after', root / 'invalid')

    def test_crop_coordinates_cannot_escape_image(self):
        self.assertEqual(compare.crop_box((1920, 1080), (.5, .25, 1, .75)), (960, 270, 1920, 810))
        for crop in ((-.1, 0, 1, 1), (0, 0, 0, 1), (0, 0, 2, 1)):
            with self.assertRaises(ValueError):
                compare.crop_box((1920, 1080), crop)


if __name__ == '__main__':
    unittest.main()
