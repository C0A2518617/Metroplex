#!/usr/bin/env python3
"""Persistent capture -> fixed Gemini target -> author -> Flash HIGH acceptance."""
import argparse
import base64
from contextlib import contextmanager
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import uuid
import importlib.util
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_RUN = ROOT / 'out/visual_review/commercial-flash-high-v4/building-45'
DEFAULT_EXE = ROOT / 'build/web-ui-release/bin/metroplex.exe'
CAPTURE_LOCK = ROOT / 'out/visual_review/capture.lock'
JUDGE = {'model': 'gemini-3.8-flash', 'thinking_level': 'HIGH',
         'judge_policy': 'building-reference-flash-high-v4'}
CONTEXT = '元の商業用途・階数・屋根形状・敷地を保ち、日本のその店舗に合った素材・日本語看板・入口の細部へ改善する。固定目標にない設備や装飾は要求しない。'
CRITERIA = {'silhouette', 'facade', 'signage', 'storefront', 'rooftop'}
_detail_spec = importlib.util.spec_from_file_location('building_detail', Path(__file__).with_name('building_detail.py'))
detail = importlib.util.module_from_spec(_detail_spec)
_detail_spec.loader.exec_module(detail)


def state_approved(result, state):
    return detail.approved(result, CRITERIA) if state.get('detail_profile') else approved(result)


def judge_matches(result):
    return isinstance(result, dict) and all(result.get(key) == value for key, value in JUDGE.items())


def approved(result):
    if not isinstance(result, dict):
        return False
    evaluation = result.get('evaluation', {})
    if not isinstance(evaluation, dict):
        return False
    rows = evaluation.get('criteria', [])
    gate = result.get('gate', {})
    return (result.get('ok') is True and judge_matches(result) and isinstance(gate, dict)
            and gate.get('passed') is True and evaluation.get('verdict') == 'pass'
            and evaluation.get('comparable') is True and isinstance(rows, list) and len(rows) == 5
            and all(isinstance(row, dict) and isinstance(row.get('id'), str) for row in rows)
            and {row.get('id') for row in rows} == CRITERIA
            and all(row.get('status') == 'pass' for row in rows))


def digest(path):
    result = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            result.update(block)
    return result.hexdigest()


def save(path, value):
    path = Path(path)
    temporary = path.with_name(path.name + '.' + uuid.uuid4().hex + '.tmp')
    try:
        temporary.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        temporary.replace(path)
    finally:
        temporary.unlink(missing_ok=True)


@contextmanager
def file_lock(path, wait_seconds=0):
    """Cross-process exclusive lock. Never steal a potentially live lock."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    deadline = time.monotonic() + wait_seconds
    while True:
        try:
            descriptor = os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
            break
        except FileExistsError:
            if time.monotonic() >= deadline:
                raise ValueError(f'別プロセスが使用中です: {path}。残存lockは所有PIDの終了を確認してから手動で除去してください。') from None
            time.sleep(.1)
    try:
        with os.fdopen(descriptor, 'w', encoding='utf-8') as stream:
            json.dump({'pid': os.getpid(), 'created_at': datetime.now(timezone.utc).isoformat()}, stream)
        yield
    finally:
        path.unlink(missing_ok=True)


def encode(path, role):
    path = Path(path)
    raw = path.read_bytes()
    mime = ('image/png' if raw.startswith(b'\x89PNG\r\n\x1a\n') else
            'image/jpeg' if raw.startswith(b'\xff\xd8\xff') else
            'image/webp' if raw[:4] == b'RIFF' and raw[8:12] == b'WEBP' else None)
    if mime is None or len(raw) > 8 * 1024 * 1024:
        raise ValueError('PNG/JPEG/WebP、8MiB以内の画像が必要です。')
    return {'name': path.name, 'role': role, 'mime_type': mime, 'data': base64.b64encode(raw).decode()}


def recommended_timeout(server, endpoint):
    key = 'judge_recommended_timeout_seconds' if endpoint in ('/building/evaluate', '/building/evaluate-detail') else 'target_recommended_timeout_seconds'
    try:
        with urlopen(server.rstrip('/') + '/health', timeout=5) as response:
            health = json.load(response)
        value = health.get(key) if isinstance(health, dict) else None
        if isinstance(value, (int, float)) and 30 <= value <= 7200:
            return float(value)
    except (OSError, ValueError, URLError):
        pass
    return 450


def request(server, endpoint, images, context):
    payload = json.dumps({'images': images, 'context': context}, ensure_ascii=False).encode()
    if len(payload) > 18 * 1024 * 1024:
        raise ValueError('画像合計が18MiBを超えています。')
    timeout = recommended_timeout(server, endpoint)
    admission_attempts = []
    for attempt in range(3):
        req = Request(server.rstrip('/') + endpoint, data=payload, headers={'Content-Type': 'application/json'})
        status = 200
        try:
            with urlopen(req, timeout=timeout) as response:
                result = json.load(response)
        except HTTPError as exc:
            status = exc.code
            try:
                result = json.load(exc)
            except ValueError:
                raise ValueError(f'サーバーHTTP {exc.code}。自動再送しません。') from None
        except (URLError, TimeoutError, OSError, ValueError):
            raise ValueError('接続/待ち時間/JSONエラー。自動再送しません。サーバーを確認してください。') from None
        if not isinstance(result, dict):
            raise ValueError('サーバー応答はJSONオブジェクトが必要です。自動再送しません。')
        error = result.get('error', {})
        safe_retry = (status == 503 and result.get('ok') is False and isinstance(error, dict)
                      and error.get('code') in ('server_busy', 'queue_timeout')
                      and error.get('retryable') is True)
        if safe_retry:
            admission_attempts.append({'code': error['code'], 'request_id': result.get('request_id'), 'gemini_sent': False})
            if attempt < 2:
                time.sleep(2 * (attempt + 1))
                continue
        if admission_attempts:
            result['client_admission_attempts'] = admission_attempts
        return result


def resolve_exe(args):
    if getattr(args, 'exe', None) and getattr(args, 'snapshot_dir', None):
        raise ValueError('--exe と --snapshot-dir は片方だけ指定してください。')
    return (args.exe if getattr(args, 'exe', None) else
            args.snapshot_dir / 'metroplex.exe' if getattr(args, 'snapshot_dir', None) else DEFAULT_EXE).resolve()


def runtime_identity(exe):
    """Hash exe and packaged inputs, excluding writable profiles/logs and unrelated tests."""
    exe = Path(exe).resolve()
    if not exe.is_file():
        raise ValueError(f'ゲーム実行ファイルがありません: {exe}')
    root = exe.parent
    files = {exe, *root.glob('*.dll')}
    for directory in ('shaders', 'assets', 'web_ui'):
        path = root / directory
        if path.is_dir():
            files.update(p for p in path.rglob('*') if p.is_file())
    entries = {str(path.relative_to(root)).replace('\\', '/'): digest(path) for path in sorted(files)}
    fingerprint = hashlib.sha256(json.dumps(entries, sort_keys=True).encode()).hexdigest()
    return {'exe': str(exe), 'runtime_root': str(root), 'source_root': str(ROOT),
            'exe_sha256': entries[exe.name], 'files': entries, 'sha256': fingerprint}


def verify_runtime(identity):
    if runtime_identity(Path(identity['exe'])) != identity:
        raise ValueError('撮影対象のexe/shader/asset入力が変更されました。固定snapshotから再撮影してください。')


def fixed_inputs(state, require_target=True):
    if state.get('detail_profile') and digest(state['detail_profile']) != state['detail_profile_sha256']:
        raise ValueError('固定した部位比較profileが変更されました。')
    keys = ('before', 'target') if require_target else ('before',)
    for key in keys:
        if key not in state or digest(Path(state[key])) != state[key + '_sha256']:
            raise ValueError('固定入力が欠落/変更されています。新しいループを開始してください。')
    for key in ('input_source', 'reference_source'):
        source = state.get(key)
        if source and digest(Path(source['path'])) != source['sha256']:
            raise ValueError('初期画像/目標の元入力が変更されています。')
    if state.get('before_runtime'):
        verify_runtime(state['before_runtime'])


def verify_requested_detail_profile(state, profile_path):
    """An explicit detail request must never silently reuse a v4 evaluation."""
    if not profile_path:
        return
    if not state.get('detail_profile'):
        raise ValueError('指定した詳細profileは既存v4ループに適用できません。詳細審査の新しいrunを開始してください。')
    requested = detail.validate_profile(json.loads(Path(profile_path).read_text(encoding='utf-8')))
    saved = detail.validate_profile(json.loads(Path(state['detail_profile']).read_text(encoding='utf-8')))
    def content_digest(profile):
        return hashlib.sha256(json.dumps(profile, sort_keys=True, separators=(',', ':')).encode('utf-8')).hexdigest()
    if content_digest(requested) != content_digest(saved):
        raise ValueError('指定した詳細profileの内容がrunで固定したprofileと一致しません。')


def capture(run, slot, label, exe=None, appearance=None):
    exe = Path(exe or DEFAULT_EXE).resolve()
    with file_lock(CAPTURE_LOCK, wait_seconds=1800):
        identity = runtime_identity(exe)
        out = run / (label + '-' + uuid.uuid4().hex[:8])
        out.mkdir()
        command = [str(exe), f'--asset-utility-capture={out}', '--quality-kind=growable',
                   f'--quality-index={slot}', '--quality-building-reference',
                   '--time-of-day=12', '--cinematic']
        if appearance:
            command.append('--quality-appearance=' + appearance)
        with (out / 'process.log').open('w', encoding='utf-8') as log:
            startup = None
            if sys.platform == 'win32':
                startup = subprocess.STARTUPINFO()
                startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
                startup.wShowWindow = 0
            subprocess.run(command, cwd=exe.parent, stdout=log, stderr=log, check=True, timeout=180, startupinfo=startup)
        verify_runtime(identity)
        manifest = {}
        for line in (out / 'asset_utility_capture.txt').read_text(encoding='utf-8').splitlines():
            key, _, value = line.partition('=')
            manifest[key] = value
        if manifest.get('specimen_index') != str(slot) or manifest.get('asset_count') != '1':
            raise ValueError('撮影対象が一致しません。')
        if manifest.get('building_frame_complete') != '1':
            raise ValueError('建物がフレーム内に収まっていません。APIは呼びません。')
        image = (out / manifest['file']).resolve()
        if not image.is_relative_to(out.resolve()) or not image.is_file():
            raise ValueError('撮影画像がありません/出力先の外です。')
        encode(image, 'current')
        save(out / 'capture.json', {'command': command, 'manifest': manifest, 'sha256': digest(image),
                                   'exe_sha256': identity['exe_sha256'], 'runtime': identity, 'renderer': 'game DX12'})
        return image


def target_generation(args, state, run):
    state_path = run / 'state.json'
    fixed_inputs(state, require_target=bool(state.get('target')))
    target = Path(state['target']) if state.get('target') else None
    history = state.setdefault('target_attempts', [])
    number = len(history) + 1
    state.update(status='awaiting_target_api', advance=False)
    save(state_path, state)
    try:
        result = request(args.server, '/building/target', [encode(Path(state['before']), 'current')]
                         + ([encode(target, 'reference')] if target else []), state['context'])
    except ValueError as exc:
        result = {'ok': False, 'error': {'code': 'client_connection_error', 'message': str(exc)}}
    blob = result.pop('image', None)
    report = f'target-generation-{number:02}.json'
    save(run / report, result)
    history.append({'review': report, 'sha256': digest(run / report), 'ok': result.get('ok') is True})
    if result.get('ok') is not True or not isinstance(blob, dict):
        state.update(status='target_error', advance=False)
        save(state_path, state)
        return 3, result
    try:
        raw = base64.b64decode(blob['data'], validate=True)
        if hashlib.sha256(raw).hexdigest() != blob['sha256']:
            raise ValueError('生成画像hash不一致')
        extension = {'image/png': '.png', 'image/jpeg': '.jpg', 'image/webp': '.webp'}[blob['mime_type']]
        generated = run / ('gemini-target' + extension)
        if generated.exists():
            raise ValueError('生成済み目標は上書きしません。')
        generated.write_bytes(raw)
        if encode(generated, 'reference')['mime_type'] != blob['mime_type']:
            raise ValueError('生成画像形式不一致')
        fixed_inputs(state, require_target=bool(state.get('target')))
        state['generated_target'] = str(generated)
        state['generated_target_sha256'] = digest(generated)
        if target is None:
            target = generated
        state.update(target=str(target), target_sha256=digest(target), status='awaiting_model_edit')
        save(state_path, state)
        return 0, state
    except (ValueError, KeyError, TypeError) as exc:
        state.update(status='target_error', advance=False, target_error=str(exc))
        save(state_path, state)
        return 3, {'ok': False, 'error': {'code': 'invalid_target', 'message': str(exc)}}


def parser():
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument('action', choices=['init', 'resume-target', 'check', 'status', 'next', 'capture', 'calibrate'])
    result.add_argument('--run', type=Path, default=DEFAULT_RUN)
    result.add_argument('--server', default='http://127.0.0.1:8765')
    result.add_argument('--slot', type=int, default=45)
    result.add_argument('--exe', type=Path)
    result.add_argument('--snapshot-dir', type=Path)
    result.add_argument('--appearance', help='省略時は各assetのdeterministic既定配色を使う')
    result.add_argument('--input', type=Path)
    result.add_argument('--reference', type=Path)
    result.add_argument('--detail-profile', type=Path, help='新規runの固定した全体＋5部位の比較領域JSON')
    result.add_argument('--generate-target', action='store_true')
    result.add_argument('--context', default=CONTEXT)
    result.add_argument('--max-iterations', type=int, default=4)
    return result


def execute(args):
    run = args.run.resolve()
    run.mkdir(parents=True, exist_ok=True)
    with file_lock(run / 'run.lock'):
        return execute_locked(args, run)


def execute_locked(args, run):
    state_path = run / 'state.json'
    if args.action == 'calibrate':
        if not args.reference or not args.input:
            raise ValueError('calibrateには--referenceと--inputが必要です。')
        if digest(args.reference) == digest(args.input):
            raise ValueError('負例は目標と異なる未修正画像が必要です。')
        positive = request(args.server, '/building/evaluate', [encode(args.reference, 'current'), encode(args.reference, 'reference')], args.context)
        negative = request(args.server, '/building/evaluate', [encode(args.input, 'current'), encode(args.reference, 'reference')], args.context)
        valid = approved(positive) and negative.get('ok') is True and judge_matches(negative) and negative.get('gate', {}).get('passed') is False
        report = {'calibrated': valid, 'purpose': 'Evaluator control test; never a game acceptance',
                  'reference_sha256': digest(args.reference), 'negative_sha256': digest(args.input),
                  'positive': positive, 'negative': negative}
        path = run / ('calibration-' + uuid.uuid4().hex[:8] + '.json')
        save(path, report)
        return (0 if valid else 4), {'calibrated': valid, 'report': str(path)}
    if args.action == 'capture':
        image = capture(run, args.slot, 'preview', resolve_exe(args), args.appearance)
        return 0, {'image': str(image), 'sha256': digest(image)}
    if args.action == 'init':
        if state_path.exists():
            raise ValueError('既存ループを上書きしません。別の--runを指定してください。')
        if not 1 <= args.max_iterations <= 20:
            raise ValueError('max-iterationsは1〜20です。')
        current = args.input.resolve() if args.input else capture(run, args.slot, 'before', resolve_exe(args), args.appearance)
        encode(current, 'current')
        before = run / ('before' + current.suffix.lower())
        before.write_bytes(current.read_bytes())
        state = {'slot': args.slot, 'context': args.context, 'appearance': args.appearance,
                 'before': str(before), 'before_sha256': digest(before),
                 'max_iterations': args.max_iterations, 'iterations': [], 'status': 'initializing', 'advance': False,
                 'judge': JUDGE, 'created_at': datetime.now(timezone.utc).isoformat()}
        if getattr(args, 'detail_profile', None):
            profile = detail.validate_profile(json.loads(args.detail_profile.read_text(encoding='utf-8')))
            save(run / 'detail-profile.json', profile)
            state.update(detail_profile=str(run / 'detail-profile.json'),
                         detail_profile_sha256=digest(run / 'detail-profile.json'), judge=detail.JUDGE)
        if args.input:
            state['input_source'] = {'path': str(current), 'sha256': digest(current)}
        else:
            metadata = json.loads((current.parent / 'capture.json').read_text(encoding='utf-8'))
            if digest(before) != metadata['sha256']:
                raise ValueError('撮影後に修正前画像が変更されました。')
            state['before_runtime'] = metadata['runtime']
        if args.reference:
            reference = args.reference.resolve()
            encode(reference, 'reference')
            target = run / ('target' + reference.suffix.lower())
            target.write_bytes(reference.read_bytes())
            state.update(target=str(target), target_sha256=digest(target),
                         reference_source={'path': str(reference), 'sha256': digest(reference)})
        save(state_path, state)
        if 'target' not in state or args.generate_target:
            return target_generation(args, state, run)
        state['status'] = 'awaiting_model_edit'
        save(state_path, state)
        return 0, state
    state = json.loads(state_path.read_text(encoding='utf-8'))
    verify_requested_detail_profile(state, getattr(args, 'detail_profile', None))
    if args.action == 'status':
        return 0, state
    if state.get('judge') != (detail.JUDGE if state.get('detail_profile') else JUDGE):
        raise ValueError('旧審査ポリシーの履歴です。Flash HIGH v4の新しいrunで評価してください。')
    if args.action == 'resume-target':
        if state['status'] not in ('target_error', 'awaiting_target_api') or state.get('generated_target'):
            raise ValueError('未生成の目標エラー状態だけ明示再試行できます。固定目標は上書きしません。')
        return target_generation(args, state, run)
    if args.appearance and args.appearance != state.get('appearance'):
        raise ValueError('初回撮影とappearanceが異なります。配色はrun内で固定してください。')
    fixed_inputs(state)
    if args.action == 'next':
        if state['status'] != 'passed' or not state['advance']:
            raise ValueError('Gemini合格前には次へ進めません。')
        last = state['iterations'][-1]
        saved = json.loads((run / last['review']).read_text(encoding='utf-8'))
        if digest(run / last['review']) != last['review_sha256'] or digest(Path(last['current'])) != last['sha256'] or not state_approved(saved, state):
            raise ValueError('合格時の画像/固定審査員の判定を確認できません。')
        if state.get('detail_profile'):
            detail.verify_evidence(last['detail_evidence'], state['detail_profile'], digest,
                                   {'current': last['current'], 'reference': state['target']})
        if last.get('runtime'):
            verify_runtime(last['runtime'])
            if (args.exe or args.snapshot_dir) and resolve_exe(args) != Path(last['runtime']['exe']):
                raise ValueError('合格したsnapshotと指定exeが一致しません。')
        return 0, {'advance': True, 'completed_slot': state['slot'], 'next_action': '別runで次の建物を開始してください。'}
    if state['status'] == 'passed':
        raise ValueError('合格済みです。nextで確認してください。')
    if state['status'] in ('awaiting_api', 'awaiting_target_api'):
        raise ValueError('前回のAPI要求が未完了です。自動再送しません。')
    if len(state['iterations']) >= state['max_iterations']:
        raise ValueError('修正上限です。指摘と画像を確認してください。')
    number = len(state['iterations']) + 1
    current = args.input.resolve() if args.input else capture(run, state['slot'], f'capture-{number:02}', resolve_exe(args), state.get('appearance'))
    snapshot = run / (f'current-{number:02}' + current.suffix.lower())
    snapshot.write_bytes(current.read_bytes())
    current_hash = digest(snapshot)
    metadata = None if args.input else json.loads((current.parent / 'capture.json').read_text(encoding='utf-8'))
    identity = metadata['runtime'] if metadata else None
    if metadata and digest(snapshot) != metadata['sha256']:
        raise ValueError('撮影後に現在画像が変更されました。APIは呼びません。')
    if identity:
        verify_runtime(identity)
    fixed_inputs(state)
    images = [encode(snapshot, 'current'), encode(Path(state['target']), 'reference'), encode(Path(state['before']), 'before')]
    detail_evidence = None
    if state.get('detail_profile'):
        detail_evidence = detail.evidence(snapshot, state['target'], state['detail_profile'], run / f'detail-{number:02}', digest)
        save(run / f'detail-{number:02}' / 'evidence.json', detail_evidence)
        images = [encode(row['path'], row['role']) for row in detail_evidence['images']]
        detail.verify_evidence(detail_evidence, state['detail_profile'], digest,
                               {'current': snapshot, 'reference': state['target']})
    state.update(status='awaiting_api', advance=False)
    save(state_path, state)
    try:
        result = request(args.server, '/building/evaluate-detail' if detail_evidence else '/building/evaluate', images, state['context'])
    except ValueError as exc:
        result = {'ok': False, 'error': {'code': 'client_connection_error', 'message': str(exc)}}
    review = f'review-{number:02}.json'
    save(run / review, result)
    passed = state_approved(result, state)
    integrity_error = None
    try:
        fixed_inputs(state)
        if identity:
            verify_runtime(identity)
        if digest(snapshot) != current_hash:
            raise ValueError('API処理中に現在画像が変更されました。')
        if detail_evidence:
            detail.verify_evidence(detail_evidence, state['detail_profile'], digest,
                                   {'current': snapshot, 'reference': state['target']})
        elif digest(snapshot) != hashlib.sha256(base64.b64decode(images[0]['data'])).hexdigest():
            raise ValueError('API処理中に現在画像が変更されました。')
    except (ValueError, OSError) as exc:
        passed = False
        integrity_error = str(exc)
    entry = {'current': str(snapshot), 'sha256': current_hash,
             'review': review, 'review_sha256': digest(run / review), 'passed': passed}
    if detail_evidence:
        entry['detail_evidence'] = detail_evidence
    if identity:
        entry.update(runtime=identity, exe_sha256=identity['exe_sha256'])
    if integrity_error:
        entry['integrity_error'] = integrity_error
    state['iterations'].append(entry)
    state.update(advance=passed, status='integrity_error' if integrity_error else
                 'passed' if passed else 'needs_revision' if result.get('ok') else 'api_error')
    save(state_path, state)
    return (2 if integrity_error else 0 if passed else 4 if result.get('ok') else 3), result


def main(argv=None):
    code, result = execute(parser().parse_args(argv))
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return code


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(2)
