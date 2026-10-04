"""Offline CLI contracts. No server, API key, Gemini call, or subjective gate."""
from contextlib import redirect_stdout
import importlib.util
import io
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import subprocess
import tempfile
import threading
from types import SimpleNamespace
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


client = load('visual_review_client', ROOT / 'tools/visual_review/check.py')
dev = load('dev_commands', ROOT / 'scripts/dev.py')
build_helper = load('build_helper', ROOT / 'scripts/build.py')


class VisualReviewTests(unittest.TestCase):
    def setUp(self):
        folder = ROOT / 'out/dev-command-tests'
        folder.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=folder)
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.output = self.folder / 'visual_review'
        self.png = self.folder / 'current.png'
        self.png.write_bytes(b'\x89PNG\r\n\x1a\n' + b'fixture')
        self.addCleanup(patch.stopall)
        patch.object(client, 'OUTPUT_ROOT', self.output).start()

    def run_cli(self, *arguments):
        stream = io.StringIO()
        with redirect_stdout(stream):
            code = client.main(list(map(str, arguments)))
        return code, json.loads(stream.getvalue())

    def validate(self, *arguments):
        with patch.object(client, 'exchange', side_effect=AssertionError('offline command contacted server')):
            return self.run_cli('--validate-only', *arguments)

    def test_local_catalog_has_density_reference_and_regression(self):
        with patch.object(client, 'exchange', side_effect=AssertionError('network call')):
            code, result = self.run_cli('--list-presets')
        self.assertEqual(code, 0)
        self.assertTrue({'general', 'chkdensity', 'chkreference', 'chkregression'} <= result['presets'].keys())
        self.assertFalse(self.output.exists())

    def test_current_before_reference_and_repeated_inputs(self):
        code, result = self.validate('--input', self.png, '-i', self.png, '-b', self.png,
                                     '-r', self.png, '--preset', 'chkreference', '--context', 'same view')
        self.assertEqual(code, 0)
        self.assertEqual([i['role'] for i in result['images']], ['current', 'current', 'before', 'reference'])
        self.assertEqual(result['task'], 'chkreference')
        self.assertIn('same view', result['context'])
        self.assertIn(client.load_presets(client.PRESETS_FILE)['chkreference']['criteria'][0], result['context'])
        self.assertTrue(result['local_preset'])
        self.assertFalse(result['server_registration_checked'])
        self.assertNotIn('data', result['images'][0])
        self.assertFalse(self.output.exists())

    def test_old_aliases_and_server_only_task_are_preserved(self):
        code, result = self.validate('--images', self.png, '--task', 'server_custom_task')
        self.assertEqual(code, 0)
        self.assertFalse(result['local_preset'])
        self.assertEqual(result['task'], 'server_custom_task')

    def test_custom_preset_can_map_to_general_server_task(self):
        catalog = self.folder / 'custom.json'
        catalog.write_text(json.dumps({'custom': {'description': 'custom', 'criteria': ['inspect windows'], 'task': 'general'}}), encoding='utf-8')
        code, result = self.validate('-i', self.png, '-t', 'custom', '--presets-file', catalog)
        self.assertEqual(code, 0)
        self.assertEqual(result['task'], 'general')
        self.assertIn('inspect windows', result['context'])

    def test_missing_or_malformed_preset_file(self):
        code, result = self.validate('-i', self.png, '--presets-file', self.folder / 'missing.json')
        self.assertEqual((code, result['error']['code']), (2, 'presets_read_error'))
        catalog = self.folder / 'bad.json'
        for value in ({}, [], {'bad': {'description': 'x', 'criteria': 'not a list'}}, {'bad': {'description': 'x', 'criteria': []}}):
            catalog.write_text(json.dumps(value), encoding='utf-8')
            code, result = self.validate('-i', self.png, '--presets-file', catalog)
            self.assertEqual((code, result['error']['code']), (2, 'invalid_presets'))

    def test_argument_errors_do_not_contact_server(self):
        cases = [
            ([], 'missing_images'),
            (['-i', self.png, '--timeout', 'nan'], 'invalid_timeout'),
            (['-i', self.png, '--server', 'https://example.com'], 'invalid_server'),
            (['-i', self.png, '--server', 'http://localhost:invalid'], 'invalid_server'),
            (['-i', self.png, '--unknown-option'], 'invalid_arguments'),
            (['-i', self.folder / 'missing.png'], 'image_read_error'),
            (['-i', self.png, '--context', 'x' * 12001], 'context_too_large'),
            (['-i', *([self.png] * 13)], 'too_many_images'),
        ]
        for arguments, error in cases:
            with self.subTest(error=error):
                code, result = self.validate(*arguments)
                self.assertEqual((code, result['error']['code']), (2, error))

    def test_bmp_rejected_and_png_jpeg_webp_supported(self):
        for name, header, mime in [('x.jpg', b'\xff\xd8\xff', 'image/jpeg'),
                                   ('x.webp', b'RIFFxxxxWEBP', 'image/webp'),
                                   ('x.bmp', b'BMxxxx', None)]:
            image = self.folder / name
            image.write_bytes(header)
            code, result = self.validate('-i', image)
            self.assertEqual(code, 0 if mime else 2)
            if mime:
                self.assertEqual(result['images'][0]['mime_type'], mime)
            else:
                self.assertEqual(result['error']['code'], 'invalid_image')

    def test_context_file_and_output_are_read_and_written_as_utf8(self):
        context = self.folder / 'context.txt'
        context.write_text('同じ視点', encoding='utf-8-sig')
        code, result = self.validate('-i', self.png, '--context-file', context, '--output', 'nested/local.json')
        self.assertEqual(code, 0)
        self.assertIn('同じ視点', result['context'])
        saved = self.output / 'nested/local.json'
        self.assertEqual(json.loads(saved.read_text(encoding='utf-8')), result)

    def test_output_cannot_escape_generated_directory(self):
        for destination in ('../escaped.json', self.folder / 'escaped.json'):
            code, result = self.validate('-i', self.png, '--output', destination)
            self.assertEqual((code, result['error']['code']), (2, 'invalid_output'))
        self.assertFalse((self.folder / 'escaped.json').exists())

    def test_default_review_is_advisory_and_saved_without_verdict_failure(self):
        for verdict in ('pass', 'needs_attention', 'inconclusive'):
            with patch.object(client, 'exchange', return_value={'ok': True, 'review': {'verdict': verdict}}):
                code, result = self.run_cli('-i', self.png)
            self.assertEqual(code, 0)
            self.assertTrue(result['advisory'])
            self.assertTrue(Path(result['output_file']).is_relative_to(self.output))
            self.assertEqual(json.loads(Path(result['output_file']).read_text(encoding='utf-8')), result)
        self.assertEqual(len(list(self.output.glob('review-*.json'))), 3)

    def test_explicit_legacy_fail_on_issues_is_preserved(self):
        with patch.object(client, 'exchange', return_value={'ok': True, 'review': {'verdict': 'needs_attention'}}):
            code, result = self.run_cli('-i', self.png, '--fail-on-issues')
        self.assertEqual(code, 4)

    def test_transport_failure_is_saved_and_keeps_exit_code(self):
        with patch.object(client, 'exchange', side_effect=client.ClientError('server_unavailable', 'offline', 3, True)):
            code, result = self.run_cli('-i', self.png)
        self.assertEqual(code, 3)
        self.assertEqual(json.loads(Path(result['output_file']).read_text(encoding='utf-8')), result)

    def test_legacy_wrapper_resolves_migrated_webp(self):
        if os.name != 'nt':
            self.skipTest('Windows batch entry point')
        migrated_image = ROOT / 'out/visual_review/legacy-inputs/01.webp'
        if not migrated_image.exists():
            migrated_image.parent.mkdir(parents=True, exist_ok=True)
            migrated_image.write_bytes(b'RIFFxxxxWEBP')
            self.addCleanup(migrated_image.unlink)
        process = subprocess.run([os.environ.get('COMSPEC', 'cmd.exe'), '/d', '/c', 'check.bat',
                                  '-i', '01.webp', '-t', 'chkdensity', '--validate-only'],
                                 cwd=ROOT / '作業場/game-client', capture_output=True, text=True, encoding='utf-8')
        self.assertEqual(process.returncode, 0, process.stderr + process.stdout)
        result = json.loads(process.stdout)
        self.assertEqual(result['images'][0]['mime_type'], 'image/webp')
        self.assertEqual(result['preset'], 'chkdensity')
        for image_arguments in (['-i', '作業場/game-client/01.webp'],
                                ['--images=' + str(ROOT / '作業場/game-client/01.webp')]):
            process = subprocess.run(['python3', '-B', str(ROOT / '作業場/game-client/check.py'),
                                      *image_arguments, '--validate-only'], cwd=ROOT,
                                     capture_output=True, text=True, encoding='utf-8')
            self.assertEqual(process.returncode, 0, process.stderr + process.stdout)
            self.assertEqual(json.loads(process.stdout)['images'][0]['mime_type'], 'image/webp')

    def test_local_http_protocol_and_advisory_result(self):
        requests = []

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def do_POST(self):
                request = json.loads(self.rfile.read(int(self.headers['Content-Length'])))
                requests.append((self.path, request))
                response = {'ok': True, 'api_version': 2, 'request_id': 'offline-fixture',
                            'images': [], 'review': {'verdict': 'needs_attention', 'summary': 'fixture',
                            'findings': [], 'comparison': {'improved': [], 'regressed': [], 'unchanged': [], 'limitations': []},
                            'limitations': [], 'next_checks': []}}
                raw = json.dumps(response).encode('utf-8')
                self.send_response(200)
                self.send_header('Content-Type', 'application/json')
                self.send_header('Content-Length', str(len(raw)))
                self.end_headers()
                self.wfile.write(raw)

        server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            code, result = self.run_cli('-i', self.png, '-b', self.png, '-r', self.png, '-t', 'chkdensity',
                                       '--server', f'http://127.0.0.1:{server.server_port}')
            self.assertEqual(code, 0)
            self.assertEqual(requests[0][0], '/review')
            self.assertEqual(set(requests[0][1]), {'task', 'context', 'images'})
            self.assertEqual([i['role'] for i in requests[0][1]['images']], ['current', 'before', 'reference'])
            self.assertTrue(result['advisory'])
            self.assertEqual(result['review']['verdict'], 'needs_attention')
            stream = io.StringIO()
            with redirect_stdout(stream):
                code = client.main(['-i', str(self.png), '--server', f'http://127.0.0.1:{server.server_port}', '--text'])
            self.assertEqual(code, 0)
            self.assertIn('気になる箇所あり', stream.getvalue())
            saved = next(self.output.glob('*.txt'))
            self.assertEqual(saved.read_text(encoding='utf-8'), stream.getvalue())
        finally:
            server.shutdown()
            server.server_close()
            thread.join()


    def test_flask_ui_fallback_preserves_images_roles_and_markdown(self):
        requests = []
        payloads = []
        from email import policy
        from email.parser import BytesParser

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def respond(self, value, status=200):
                raw = json.dumps(value).encode()
                self.send_response(status)
                self.send_header('Content-Type', 'application/json')
                self.end_headers()
                self.wfile.write(raw)

            def do_GET(self):
                requests.append(self.path)
                if self.path == '/health':
                    self.respond({'status': 'ok', 'model': 'fixture-model'})
                else:
                    self.respond({'modes': [{'id': 'real_like_japan'}],
                                  'default_model': 'fixture-model',
                                  'options': [{'id': 'evidence', 'default': True}]})

            def do_POST(self):
                requests.append(self.path)
                raw = self.rfile.read(int(self.headers['Content-Length']))
                if self.path == '/review':
                    self.respond({}, 404)
                    return
                message = BytesParser(policy=policy.default).parsebytes(
                    ('Content-Type: ' + self.headers['Content-Type'] + '\r\n\r\n').encode() + raw)
                fields = {part.get_param('name', header='content-disposition'):
                          part.get_payload(decode=True) for part in message.iter_parts()}
                payloads.append(json.loads(fields.pop('payload')))
                assert all(data == b'\x89PNG\r\n\x1a\nfixture' for data in fields.values())
                self.respond({'result': '## 道路評価\n横断歩道を確認',
                              'model': 'fixture-model', 'elapsed_sec': 1.25})

        server = ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            url = f'http://127.0.0.1:{server.server_port}'
            code, result = self.run_cli('-i', self.png, '-b', self.png, '-r', self.png,
                                       '-t', 'real_like_japan', '--server', url)
            self.assertEqual(code, 0, result)
            self.assertEqual(requests, ['/review', '/api/config', '/api/evaluate'])
            self.assertEqual(payloads[0]['kind'], 'compare')
            self.assertEqual(payloads[0]['mode'], 'real_like_japan')
            self.assertEqual([img['role'] for img in payloads[0]['images']],
                             ['after', 'before', 'reference'])
            self.assertEqual(payloads[0]['options'], ['evidence'])
            self.assertEqual(result['markdown_review'], '## 道路評価\n横断歩道を確認')
            self.assertEqual(result['server_mode'], 'real_like_japan')
            self.assertNotIn('review', result)  # never fabricate a machine verdict
            code, health = self.run_cli('--health', '--server', url)
            self.assertEqual(code, 0)
            self.assertTrue(health['ok'])
        finally:
            server.shutdown()
            server.server_close()
            thread.join()

    def test_timeout_does_not_try_a_second_review_endpoint(self):
        with patch.object(client, 'build_opener') as factory, \
             patch.object(client, 'exchange_flask', side_effect=AssertionError('duplicate review')):
            factory.return_value.open.side_effect = TimeoutError()
            code, result = self.run_cli('-i', self.png)
        self.assertEqual((code, result['error']['code']), (3, 'server_timeout'))
        self.assertEqual(factory.return_value.open.call_count, 1)

    def test_text_console_with_explicit_json_keeps_structured_receipt(self):
        receipt = dict(ok=True, backend='flask-ui', server_mode='real_like_japan',
                       model='fixture', markdown_review='評価本文', request_id='fixture-id')
        stream = io.StringIO()
        with redirect_stdout(stream), patch.object(client, 'exchange', return_value=receipt):
            code = client.main(['-i', str(self.png), '--text', '--output', 'receipt.json'])
        self.assertEqual(code, 0)
        self.assertIn('評価本文', stream.getvalue())
        saved = json.loads((self.output / 'receipt.json').read_text(encoding='utf-8'))
        self.assertEqual(saved['request_id'], 'fixture-id')
        self.assertEqual(saved['server_mode'], 'real_like_japan')


class DevCommandTests(unittest.TestCase):
    def command(self, *arguments):
        return dev.delegated_command(dev.parser().parse_args(arguments))

    def test_canonical_build_and_verify_routes(self):
        for action in ('build', 'test'):
            command, cwd = self.command(action)
            self.assertEqual(command[-2:], ['build.bat', action])
            self.assertEqual(cwd, ROOT)
        command, cwd = self.command('verify')
        self.assertEqual(command[-2:], ['verify_head.bat', 'quick'])

    def test_perf_and_capture_delegate_to_existing_scripts(self):
        command, cwd = self.command('perf', 'quick')
        self.assertEqual(command[-2:], ['scripts\\benchmark_city_50000.bat', '--no-pause'])
        command, cwd = self.command('capture', 'visual24', '-PlanOnly')
        self.assertEqual(command[-2:], ['scripts/capture_visual24.ps1', '-PlanOnly'])
        command, cwd = self.command('perf', 'render')
        self.assertEqual(command[-3:], ['scripts/run_render_benchmark.ps1', '-Output', str(ROOT / 'out/benchmarks/render')])

    def test_visual_passes_options_and_preserves_caller_directory(self):
        command, cwd = self.command('visual', 'chkdensity', '-i', 'relative.png', '--validate-only')
        self.assertEqual(command[-5:], ['--preset', 'chkdensity', '-i', 'relative.png', '--validate-only'])
        self.assertEqual(cwd, Path.cwd())
        self.assertNotIn('--fail-on-issues', command)

    def test_subprocess_exit_code_is_preserved(self):
        with patch.object(dev.subprocess, 'run', return_value=SimpleNamespace(returncode=8)):
            self.assertEqual(dev.main(['test']), 8)

    def test_dry_run_does_not_launch_work(self):
        output = io.StringIO()
        with redirect_stdout(output), patch.object(dev.subprocess, 'run', side_effect=AssertionError('launched')):
            self.assertEqual(dev.main(['--dry-run', 'verify']), 0)
        self.assertEqual(json.loads(output.getvalue())['command'][-2:], ['verify_head.bat', 'quick'])

    def test_old_build_helper_delegates_to_mandatory_build(self):
        for arguments, action in [([], 'build'), (['--clean'], 'rebuild'), (['--config', 'release'], 'build')]:
            with patch.object(build_helper.subprocess, 'run', return_value=SimpleNamespace(returncode=7)) as run:
                self.assertEqual(build_helper.main(arguments), 7)
            self.assertEqual(run.call_args.args[0][-2:], ['build.bat', action])
            self.assertEqual(run.call_args.kwargs['cwd'], ROOT)


@unittest.skipUnless(os.name == 'nt', 'PowerShell capture recipe')
class Visual24RecipeTests(unittest.TestCase):
    def setUp(self):
        folder = ROOT / 'out/dev-command-tests'
        folder.mkdir(parents=True, exist_ok=True)
        self.temp = tempfile.TemporaryDirectory(dir=folder)
        self.addCleanup(self.temp.cleanup)
        self.folder = Path(self.temp.name)
        self.scripts = self.folder / 'scripts'
        self.scripts.mkdir()
        self.recipe = self.scripts / 'capture_visual24.ps1'
        self.recipe.write_bytes((ROOT / 'scripts/capture_visual24.ps1').read_bytes())
        self.fake = self.scripts / 'capture_city_200k.ps1'

    def run_recipe(self, *arguments):
        return subprocess.run(['powershell.exe', '-NoProfile', '-File', str(self.recipe), *arguments],
                              capture_output=True, text=True, encoding='utf-8', errors='replace')

    def test_plan_is_24_captures_without_creating_output(self):
        result = self.run_recipe('-PlanOnly')
        self.assertEqual(result.returncode, 0, result.stderr)
        plan = json.loads(result.stdout)
        self.assertEqual(len(plan['views']) * len(plan['phases']), 24)
        self.assertEqual(plan['build'], 'web-ui-release')
        self.assertFalse(Path(plan['output']).exists())

    def test_recipe_delegation_collects_24_images_and_preserves_conditions(self):
        self.fake.write_text('''param($OutputDirectory, [string[]]$Views, [double]$DayHour, [UInt64]$Seed, [int]$PrepareFrames, [switch]$Cinematic)
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root $OutputDirectory
New-Item -ItemType Directory -Path $out | Out-Null
$captures = @()
foreach ($view in $Views) {
    $png = Join-Path $out ($view + '.png')
    [IO.File]::WriteAllBytes($png, [byte[]](137,80,78,71,13,10,26,10))
    $captures += @{ view=$view; hour=$DayHour; seed=$Seed; prepare_frames=$PrepareFrames; cinematic=[bool]$Cinematic; png=$png }
}
@{ captures=$captures } | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $out 'capture-manifest.json') -Encoding utf8
''', encoding='utf-8')
        result = self.run_recipe('-OutputDirectory', 'out/visual_review/test-run', '-Seed', '42', '-PrepareFrames', '24', '-Cinematic')
        self.assertEqual(result.returncode, 0, result.stderr)
        manifest = json.loads((self.folder / 'out/visual_review/test-run/visual24-manifest.json').read_text(encoding='utf-8-sig'))
        self.assertEqual(len(manifest['captures']), 24)
        self.assertEqual({i['phase'] for i in manifest['captures']}, {'day', 'evening', 'night'})
        self.assertEqual({i['capture']['hour'] for i in manifest['captures']}, {13.5, 18.25, 21})
        for item in manifest['captures']:
            self.assertEqual(item['capture']['seed'], 42)
            self.assertEqual(item['capture']['prepare_frames'], 24)
            self.assertTrue(item['capture']['cinematic'])
            self.assertTrue(Path(item['capture']['png']).is_file())

    def test_capture_failure_is_visible(self):
        self.fake.write_text("throw 'fixture capture failed'", encoding='utf-8')
        result = self.run_recipe('-OutputDirectory', 'out/visual_review/failing-run')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('fixture capture failed', result.stderr)
        self.assertFalse((self.folder / 'out/visual_review/failing-run/visual24-manifest.json').exists())

    def test_source_directory_output_is_rejected(self):
        result = self.run_recipe('-OutputDirectory', 'tools/visual_review/incorrect')
        self.assertNotEqual(result.returncode, 0)
        self.assertFalse((self.folder / 'tools').exists())


if __name__ == '__main__':
    unittest.main()
