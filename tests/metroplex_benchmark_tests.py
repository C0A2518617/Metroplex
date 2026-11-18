import csv
import importlib.util
import json
from pathlib import Path
import tempfile
import threading
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('metroplex_benchmark', ROOT / 'scripts/metroplex_benchmark.py')
benchmark = importlib.util.module_from_spec(spec)
spec.loader.exec_module(benchmark)


class BenchmarkTests(unittest.TestCase):
    def test_frame_statistics_and_validation(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)
            fields = {'frames': '1000', 'width': '1920', 'height': '1080', 'visual_render_purpose': '0',
                      'render_scale_minimum': '1', 'simulation_to_wall_ratio': '1', 'wall_seconds': '10',
                      'cpu_ms': '2', 'gpu_ms': '3', 'sim_ms': '4', 'graphics': '1'}
            (path / 'perf.txt').write_text(''.join(f'{k}={v}\n' for k, v in fields.items()))
            with (path / 'perf.txt.frames.csv').open('w', newline='') as f:
                writer = csv.writer(f); writer.writerow(['frame_ms']); writer.writerows([[10]] * 990 + [[20]] * 9 + [[100]])
            with (path / 'perf.txt.telemetry.csv').open('w', newline='') as f:
                writer = csv.writer(f); writer.writerow(['working_set', 'private_bytes', 'local_vram']); writer.writerow([100, 80, 50])
            result = benchmark.parse_results(path, benchmark.CHAPTERS[0], 'Mid', 1920, 1080)
            self.assertAlmostEqual(result['fps_1_low'], 1000 / 28)
            self.assertEqual(result['fps_0_1_low'], 10)
            self.assertEqual(result['p999_ms'], 20)
            self.assertEqual(result['memory']['working_set']['max_sampled_bytes'], 100)
            chapter_dir = path / benchmark.CHAPTERS[0]['id']; chapter_dir.mkdir()
            (chapter_dir / 'perf.txt.frames.csv').write_bytes((path / 'perf.txt.frames.csv').read_bytes())
            state = {'chapters':[result], 'total_score':result['score'], 'quality':'Mid',
                     'width':1920, 'height':1080, 'version':benchmark.VERSION, 'seconds_per_chapter':30}
            benchmark.write_report(path, state)
            self.assertIn('<polyline', (path / 'result.html').read_text(encoding='utf-8'))
            with self.assertRaises(ValueError):
                benchmark.parse_results(path, benchmark.CHAPTERS[0], 'High', 1920, 1080)
            with (path / 'perf.txt').open('a') as f:
                f.write('fixture_buildings=100\nresident_instances=100\nauthored_building_instances=0\nauthored_building_skipped_limits=0\n')
            self.assertEqual(benchmark.parse_results(path, benchmark.CHAPTERS[-1], 'Mid', 1920, 1080)['fixture_buildings'], 100)
            with (path / 'perf.txt').open('a') as f:
                f.write('resident_instances=90\n')
            with self.assertRaises(ValueError):
                benchmark.parse_results(path, benchmark.CHAPTERS[-1], 'Mid', 1920, 1080)
            with (path / 'perf.txt').open('a') as f:
                f.write('authored_building_instances=100\nauthored_building_instances_sample_mean=10\n')
            result = benchmark.parse_results(path, benchmark.CHAPTERS[-1], 'Mid', 1920, 1080)
            self.assertEqual(result['authored_building_instances'], 10)
            with (path / 'perf.txt').open('a') as f:
                f.write('fixture_representation_mismatch_frames=1\n')
            with self.assertRaises(ValueError):
                benchmark.parse_results(path, benchmark.CHAPTERS[-1], 'Mid', 1920, 1080)

    def test_skipped_final_chapter_is_not_a_total_score(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); exe = root / 'metroplex.exe'; exe.write_bytes(b'fixture')
            skip = threading.Event(); skip.set()
            def fake_chapter(exe, chapter, *args):
                return {'id': chapter['id'], 'title': chapter['title'], 'status':'completed', 'score': 250, 'fps':60}
            with patch.object(benchmark, 'run_chapter', fake_chapter), patch.object(benchmark, 'write_report'):
                result = benchmark.run_benchmark('Mid', 1920, 1080, root / 'result', skip_hachiyo=skip, exe=exe)
            self.assertEqual(result['status'], 'incomplete')
            self.assertIsNone(result['total_score'])
            self.assertEqual(result['completed_chapter_points'], 250 * (len(benchmark.CHAPTERS) - 1))
            self.assertEqual(result['chapters'][-1]['status'], 'skipped')
            self.assertEqual(json.loads((root / 'result/result.json').read_text(encoding='utf-8'))['status'], 'incomplete')

    def test_failed_chapter_continues_and_records_failure_reason(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp); exe = root / 'metroplex.exe'; exe.write_bytes(b'fixture')
            def fake_chapter(exe, chapter, directory, *args):
                if chapter['id'] == '05_shinkyo':
                    raise RuntimeError('out of memory')
                directory.mkdir(parents=True, exist_ok=True)
                (directory / 'perf.txt.frames.csv').write_text('frame_ms\n16.6\n', encoding='utf-8')
                return {'id': chapter['id'], 'title': chapter['title'], 'status':'completed', 'score': 200, 'fps':60.0,
                        'fps_1_low': 50.0, 'fps_0_1_low': 45.0, 'p999_ms': 22.0, 'cpu_draw_ms': 5.0, 'gpu_ms': 8.0,
                        'simulation_to_wall_ratio': 1.0, 'wall_seconds': 30.0, 'frames': 1800,
                        'gpu_budget_tier_frames': {'0': 1800, '1': 0, '2': 0, '3': 0},
                        'memory': {'working_set': None, 'local_vram': None}}
            with patch.object(benchmark, 'run_chapter', fake_chapter):
                result = benchmark.run_benchmark('Mid', 1920, 1080, root / 'result', exe=exe)
            self.assertEqual(len(result['chapters']), len(benchmark.CHAPTERS))
            self.assertEqual(result['status'], 'incomplete')
            self.assertIsNone(result['total_score'])
            failed = next(c for c in result['chapters'] if c['id'] == '05_shinkyo')
            self.assertEqual(failed['status'], 'failed')
            self.assertIn('out of memory', failed['reason'])
            report_html = (root / 'result/result.html').read_text(encoding='utf-8')
            self.assertIn('out of memory', report_html)
            self.assertIn('失敗', report_html)

    def test_command_uses_product_preset_and_safe_camera(self):
        for chapter in benchmark.CHAPTERS:
            args = benchmark.command_for(Path('metroplex.exe'), chapter, Path('output'), 'XHigh', 1920, 1080, 30, 120)
            self.assertIn('--metroplex-benchmark-quality=xhigh', args)
            self.assertGreaterEqual(chapter['height'], 40)
            self.assertNotIn('--cinematic', args)
            self.assertEqual('--perf-require-ready-scene' in args, chapter['city'] != 'hachiyo')

    def test_hachiyo_stalled_telemetry_stops_owned_process(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp) / 'chapter'
            class Process:
                returncode = None
                def __init__(self, *args, **kwargs):
                    (directory / 'perf.txt.telemetry.csv').write_text('seconds\n0\n')
                    self.killed = False
                    Process.instance = self
                def poll(self):
                    return -1 if self.killed else None
                def kill(self):
                    self.killed = True
                def wait(self):
                    return -1
            with patch.object(benchmark.subprocess, 'Popen', Process), \
                 patch.object(benchmark.time, 'monotonic', side_effect=[0, 1, 2, 92, 93]):
                result = benchmark.run_chapter(Path('game.exe'), benchmark.CHAPTERS[-1], directory,
                                               'Low', 1280, 720, 20, 5, 240,
                                               threading.Event(), threading.Event())
            self.assertEqual(result['status'], 'skipped')
            self.assertIn('90秒', result['reason'])
            self.assertTrue(Process.instance.killed)


    def test_owned_process_completion_and_grace(self):
        class Clock:
            now = 0
            def monotonic(self): return self.now
            def is_set(self): return False
            def wait(self, seconds): self.now += 1

        def run_case(root, exit_at, exit_code, grace=12, valid=True, confirmed=True):
            directory = root / 'chapter'
            clock = Clock()
            class Process:
                returncode = None
                killed = False
                def __init__(self, *args, **kwargs):
                    for name in ('perf.txt', 'perf.txt.frames.csv', 'perf.txt.telemetry.csv'):
                        (directory / name).write_text('fixture')
                    if confirmed:
                        log = directory / 'profile/Metroplex/logs/metroplex.log'
                        log.parent.mkdir(parents=True)
                        log.write_text('Perf capture wrote')
                    Process.instance = self
                def poll(self):
                    if self.returncode is None and exit_at is not None and clock.now >= exit_at:
                        self.returncode = exit_code
                    return self.returncode
                def kill(self):
                    self.killed = True
                    self.returncode = -9
                def wait(self): return self.returncode
            def parse(*args):
                if not valid: raise ValueError('incomplete capture')
                return {'status': 'completed'}
            with patch.object(benchmark.subprocess, 'Popen', Process), \
                 patch.object(benchmark.time, 'monotonic', clock.monotonic), \
                 patch.object(benchmark, 'parse_results', side_effect=parse):
                try:
                    result = benchmark.run_chapter(Path('game.exe'), benchmark.CHAPTERS[0], directory,
                                                   'Low', 1280, 720, 20, 5, 100, clock, clock, grace)
                except (ValueError, RuntimeError) as exc:
                    result = exc
            return result, Process.instance, clock

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            result, process, _ = run_case(root / 'natural', 3, 0)
            self.assertEqual(result['process_exit_code'], 0)
            self.assertFalse(result['post_capture_forced_termination'])
            self.assertEqual(result['owned_process_elapsed_seconds'], 3)
            self.assertFalse(process.killed)

            result, process, _ = run_case(root / 'crash', 3, 7)
            self.assertIsInstance(result, RuntimeError)
            self.assertIn('7', str(result))
            self.assertFalse(process.killed)

            result, process, clock = run_case(root / 'forced', None, 0)
            self.assertTrue(result['post_capture_forced_termination'])
            self.assertEqual(result['process_exit_code'], -9)
            self.assertEqual(result['owned_process_elapsed_seconds'], clock.now)
            self.assertGreater(clock.now, 12)
            self.assertTrue(process.killed)

            result, process, _ = run_case(root / 'invalid', None, 0, valid=False)
            self.assertIsInstance(result, ValueError)
            self.assertTrue(process.killed)

            result, process, _ = run_case(root / 'override', 20, 0, grace=90)
            self.assertFalse(result['post_capture_forced_termination'])
            self.assertEqual(result['owned_process_elapsed_seconds'], 20)
            self.assertFalse(process.killed)

            result, process, _ = run_case(root / 'unconfirmed', None, 0, confirmed=False)
            self.assertEqual(result['status'], 'timeout')
            self.assertTrue(process.killed)

    def test_invalid_completion_grace_rejected_before_launch(self):
        with tempfile.TemporaryDirectory() as tmp:
            for grace in (-1, float('nan'), float('inf')):
                directory = Path(tmp) / str(grace)
                with self.assertRaises(ValueError):
                    benchmark.run_chapter(Path('game.exe'), benchmark.CHAPTERS[0], directory,
                                          'Low', 1280, 720, 20, 5, 100,
                                          threading.Event(), threading.Event(), grace)
                self.assertFalse(directory.exists())


if __name__ == '__main__':
    unittest.main()
