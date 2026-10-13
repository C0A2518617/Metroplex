"""Independent run state, serialized capture and four concurrent Gemini requests."""
import base64
from concurrent.futures import ThreadPoolExecutor
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1] / 'tools/visual_review'
sys.path.insert(0, str(TOOLS))
import building_batch as batch
loop = batch.loop
PNG = b'\x89PNG\r\n\x1a\nfixture'


class BatchTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name).resolve()
        self.exe = self.root / 'snapshot/metroplex.exe'
        self.exe.parent.mkdir()
        self.exe.write_bytes(b'executable')
        (self.exe.parent / 'shaders').mkdir()
        (self.exe.parent / 'shaders/basic.hlsl').write_text('shader', encoding='utf-8')
        self.inventory = self.root / 'inventory.json'
        self.rows = [{'slot': slot, 'name': f'店舗{slot}', 'density': 'low', 'context': f'店舗{slot}',
                      'run': str(self.root / f'building-{slot}')} for slot in range(4)]
        loop.save(self.inventory, {'buildings': self.rows})
        self.guard = threading.Lock()
        self.capture_active = self.capture_peak = 0
        self.api_active = self.api_peak = 0
        self.capture_calls = 0

    def args(self, action, *extra):
        return batch.parser().parse_args([action, '--inventory', str(self.inventory), '--exe', str(self.exe), *extra])

    def capture(self, command, **kwargs):
        with self.guard:
            self.capture_active += 1
            self.capture_calls += 1
            self.capture_peak = max(self.capture_peak, self.capture_active)
        time.sleep(.02)
        out = Path(command[1].split('=', 1)[1])
        slot = int(next(part for part in command if part.startswith('--quality-index=')).split('=')[1])
        (out / 'asset_utility_capture.txt').write_text(f'specimen_index={slot}\nasset_count=1\nbuilding_frame_complete=1\nfile=current.png\n', encoding='utf-8')
        (out / 'current.png').write_bytes(PNG + str(slot).encode())
        with self.guard:
            self.capture_active -= 1

    def target(self, server, endpoint, images, context):
        self.assertEqual(endpoint, '/building/target')
        self.assertEqual(base64.b64decode(images[0]['data']), PNG + context[-1].encode())
        raw = PNG + context.encode()
        return {'ok': True, 'image': {'mime_type': 'image/png', 'data': base64.b64encode(raw).decode(),
                                      'sha256': loop.hashlib.sha256(raw).hexdigest()}}

    def review(self, server, endpoint, images, context):
        self.assertEqual(endpoint, '/building/evaluate')
        self.assertEqual(base64.b64decode(images[1]['data']), PNG + context.encode())
        return dict(loop.JUDGE, ok=True, gate={'passed': True},
                    evaluation={'verdict': 'pass', 'comparable': True,
                                'criteria': [{'id': key, 'status': 'pass'} for key in loop.CRITERIA]})

    def prepare(self):
        with patch.object(loop, 'CAPTURE_LOCK', self.root / 'capture.lock'), patch.object(loop.subprocess, 'run', side_effect=self.capture), patch.object(loop, 'request', side_effect=self.target):
            code, result = batch.execute(self.args('prepare'))
        self.assertEqual(code, 0)
        return result

    def test_parallel_target_api_and_serial_capture_with_unique_runs(self):
        barrier = threading.Barrier(4)
        def provider(*args):
            with self.guard:
                self.api_active += 1
                self.api_peak = max(self.api_peak, self.api_active)
            barrier.wait(timeout=5)
            result = self.target(*args)
            with self.guard:
                self.api_active -= 1
            return result
        with patch.object(loop, 'CAPTURE_LOCK', self.root / 'capture.lock'), patch.object(loop.subprocess, 'run', side_effect=self.capture), patch.object(loop, 'request', side_effect=provider):
            code, result = batch.execute(self.args('prepare'))
        self.assertEqual(code, 0)
        self.assertEqual(self.capture_peak, 1)
        self.assertEqual(self.api_peak, 4)
        self.assertEqual(result['summary']['prepared'], 4)
        hashes = set()
        for row in self.rows:
            state = json.loads((Path(row['run']) / 'state.json').read_text(encoding='utf-8'))
            self.assertEqual(state['slot'], row['slot'])
            self.assertEqual(state['context'], row['context'])
            self.assertEqual(state['judge'], loop.JUDGE)
            self.assertFalse(state['advance'])
            hashes.add(state['target_sha256'])
        self.assertEqual(len(hashes), 4)
        self.assertTrue(Path(result['overview']).exists())

    def test_check_selected_and_pass_survives_other_build(self):
        self.prepare()
        with patch.object(loop, 'CAPTURE_LOCK', self.root / 'capture.lock'), patch.object(loop.subprocess, 'run', side_effect=self.capture), patch.object(loop, 'request', side_effect=self.review) as api:
            code, result = batch.execute(self.args('check', '--slots', '1,3'))
        self.assertEqual(code, 0)
        self.assertEqual(api.call_count, 2)
        self.assertEqual(result['summary']['passed'], 2)
        other = self.root / 'other-build/metroplex.exe'
        other.parent.mkdir()
        other.write_bytes(b'other')
        args = self.args('status')
        args.exe = None
        with patch.object(loop, 'DEFAULT_EXE', other), patch.object(loop, 'request') as api:
            code, result = batch.execute(args)
        api.assert_not_called()
        self.assertEqual(code, 0)
        self.assertEqual(result['summary']['passed'], 2)

    def test_prepare_never_regenerates_existing_targets(self):
        self.prepare()
        before = {row['slot']: loop.digest(Path(row['run']) / 'state.json') for row in self.rows}
        with patch.object(loop, 'request') as api, patch.object(loop, 'capture') as capture:
            code, _ = batch.execute(self.args('prepare'))
        self.assertEqual(code, 0)
        api.assert_not_called()
        capture.assert_not_called()
        self.assertEqual(before, {row['slot']: loop.digest(Path(row['run']) / 'state.json') for row in self.rows})

    def test_failed_target_resume_is_explicit_and_retains_before(self):
        with patch.object(loop, 'CAPTURE_LOCK', self.root / 'capture.lock'), patch.object(loop.subprocess, 'run', side_effect=self.capture), patch.object(loop, 'request', return_value={'ok': False, 'error': {'code': 'gemini_timeout'}}):
            code, _ = batch.execute(self.args('prepare'))
        self.assertEqual(code, 3)
        before = loop.digest(Path(self.rows[2]['run']) / 'before.png')
        with patch.object(loop, 'request') as api:
            code, _ = batch.execute(self.args('prepare'))
        self.assertEqual(code, 3)
        api.assert_not_called()
        with patch.object(loop, 'request', side_effect=self.target) as api:
            code, _ = batch.execute(self.args('resume-target', '--slots', '2'))
        self.assertEqual(code, 0)
        self.assertEqual(api.call_count, 1)
        self.assertEqual(before, loop.digest(Path(self.rows[2]['run']) / 'before.png'))

    def test_inventory_and_source_changes_rejected_before_api(self):
        self.prepare()
        self.rows[0]['context'] = '別用途'
        loop.save(self.inventory, self.rows)
        with patch.object(loop, 'request') as api:
            code, result = batch.execute(self.args('check', '--slots', '0'))
        self.assertEqual(code, 3)
        self.assertEqual(result['summary']['errors'], 1)
        api.assert_not_called()
        self.rows.append(dict(self.rows[0]))
        loop.save(self.inventory, self.rows)
        with self.assertRaises(ValueError):
            batch.load_inventory(self.inventory)

    def test_bad_workers_or_missing_snapshot_rejected(self):
        args = self.args('prepare')
        args.workers = 5
        with self.assertRaises(ValueError):
            batch.execute(args)
        args.workers = 4
        args.exe = None
        with self.assertRaises(ValueError):
            batch.execute(args)

    def test_shared_capture_lock_across_processes(self):
        # A foreign process holding capture.lock prevents even a mocked GPU launch.
        path = self.root / 'capture.lock'
        path.write_text('{"pid":0}', encoding='utf-8')
        with self.assertRaises(ValueError):
            with loop.file_lock(path, wait_seconds=.01):
                self.fail('lock entered unexpectedly')
        self.assertTrue(path.exists())


if __name__ == '__main__':
    unittest.main()
