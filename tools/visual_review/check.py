#!/usr/bin/env python3
"""Advisory image review client; local validation never calls the reviewer."""
import argparse
import base64
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import socket
import sys
import uuid
from urllib.error import HTTPError, URLError
from urllib.parse import urlsplit
from urllib.request import Request, ProxyHandler, build_opener

MAX_BODY = 18 * 1024 * 1024
MAX_IMAGE_BYTES = 8 * 1024 * 1024
MAX_IMAGES = 12
ROOT = Path(__file__).resolve().parents[2]
OUTPUT_ROOT = ROOT / 'out' / 'visual_review'
PRESETS_FILE = Path(__file__).with_name('presets.json')

class ClientError(Exception):
    def __init__(self, code, message, exit_code=2, retryable=False, request_id=None, execution=None):
        self.code, self.message, self.exit_code, self.retryable = code, message, exit_code, retryable
        self.request_id = request_id
        self.execution = execution

class Parser(argparse.ArgumentParser):
    def error(self, message):
        raise ClientError('invalid_arguments', message)


def parser():
    p = Parser(description='ゲーム画像をローカルGeminiレビュアーへ送信。既定の出力はJSON。')
    p.add_argument('-i', '--input', '--images', dest='images', nargs='+', action='extend', default=[], metavar='IMAGE', help='current画像。複数指定・繰り返し可能。現在の作業フォルダ基準')
    p.add_argument('-t', '--preset', '--task', dest='task', default='general', help='評価プリセット名 (既定: general)。旧 --task も使用可能')
    p.add_argument('-b', '--before', nargs='+', action='extend', default=[], metavar='IMAGE', help='修正前の画像')
    p.add_argument('-r', '--reference', nargs='+', action='extend', default=[], metavar='IMAGE', help='目標の画像')
    p.add_argument('--presets-file', type=Path, default=PRESETS_FILE, help='ローカルpresetカタログのJSON')
    p.add_argument('--context', default='', help='目標、撮影条件、確認事項などの補足')
    p.add_argument('--context-file', type=Path, help='補足のUTF-8ファイル。--contextと併用可能')
    p.add_argument('--server', default=os.environ.get('REVIEW_SERVER_URL', 'http://127.0.0.1:8765'), help='ローカルサーバーURL')
    p.add_argument('--timeout', type=float, default=750, help='待ち時間(秒)。既定750秒: Flex 600秒＋Standard 120秒＋余裕30秒')
    fmt = p.add_mutually_exclusive_group()
    fmt.add_argument('--text', action='store_true', help='結果を日本語の文章で表示')
    fmt.add_argument('--json', action='store_true', help='JSON出力 (既定)')
    p.add_argument('--output', type=Path, help='out/visual_review内の保存先。相対パスはこの出力ディレクトリ基準。レビュー時は省略しても自動保存')
    p.add_argument('--fail-on-issues', action='store_true', help='手動用の互換オプション: needs_attentionなら終了4、inconclusiveなら終了5。CTestとは連携しない')
    modes = p.add_mutually_exclusive_group()
    modes.add_argument('--health', action='store_true', help='サーバーの接続とキー設定状態を取得 (Geminiは呼ばない)')
    modes.add_argument('--list-tasks', action='store_true', help='利用可能な評価プリセットを取得')
    modes.add_argument('--list-presets', action='store_true', help='ローカルpresetカタログを表示 (サーバー/API不要)')
    modes.add_argument('--validate-only', action='store_true', help='引数・preset・画像を検証 (サーバー/API不要)')
    return p


def load_presets(path):
    try:
        presets = json.loads(path.read_text(encoding='utf-8-sig'))
    except (OSError, ValueError):
        raise ClientError('presets_read_error', f'presetカタログを読み込めません: {path}') from None
    if not isinstance(presets, dict) or not presets:
        raise ClientError('invalid_presets', 'presetカタログは空でないJSONオブジェクトにしてください。')
    for name, preset in presets.items():
        if (not isinstance(name, str) or not name or not isinstance(preset, dict) or
                not isinstance(preset.get('description'), str) or
                not isinstance(preset.get('criteria'), list) or
                not preset['criteria'] or not all(isinstance(c, str) and c for c in preset['criteria']) or
                not isinstance(preset.get('task', name), str) or not preset.get('task', name)):
            raise ClientError('invalid_presets', f'presetの形式が不正です: {name}')
    return presets


def output_path(path=None):
    folder = OUTPUT_ROOT.resolve()
    if path is None:
        stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
        path = Path(f'review-{stamp}-{uuid.uuid4().hex[:8]}.json')
    target = (folder / path).resolve()
    if not target.is_relative_to(folder) or target == folder:
        raise ClientError('invalid_output', '保存先はout/visual_review内にしてください。')
    return target


def read_image(filename, role):
    path = Path(filename)
    try:
        with path.open('rb') as f:
            raw = f.read(MAX_IMAGE_BYTES + 1)
    except OSError:
        raise ClientError('image_read_error', f'画像を読み込めません: {filename}') from None
    if len(raw) > MAX_IMAGE_BYTES:
        raise ClientError('image_too_large', f'画像は1枚8MiB以内です: {filename}')
    if raw.startswith(b'\x89PNG\r\n\x1a\n'):
        mime = 'image/png'
    elif raw.startswith(b'\xff\xd8\xff'):
        mime = 'image/jpeg'
    elif len(raw) >= 12 and raw[:4] == b'RIFF' and raw[8:12] == b'WEBP':
        mime = 'image/webp'
    else:
        raise ClientError('invalid_image', f'PNG / JPEG / WebP を指定してください: {filename}')
    return {'name': path.name, 'role': role, 'mime_type': mime,
            'data': base64.b64encode(raw).decode('ascii')}


def prepare_request(args, presets):
    url = urlsplit(args.server)
    try:
        port = url.port
    except ValueError:
        raise ClientError('invalid_server', 'サーバーのポートが不正です。') from None
    if (url.scheme != 'http' or url.hostname not in ('127.0.0.1', 'localhost') or
            url.username or url.password or url.path not in ('', '/') or url.query or url.fragment):
        raise ClientError('invalid_server', 'サーバーは http://127.0.0.1:ポート または http://localhost:ポート を指定してください。')
    if not math.isfinite(args.timeout) or not 1 <= args.timeout <= 7200:
        raise ClientError('invalid_timeout', '待ち時間は1〜7200秒にしてください。')
    body = None
    if args.health or args.list_tasks or args.list_presets:
        if args.images or args.before or args.reference:
            raise ClientError('invalid_arguments', '接続確認・プリセット一覧と画像レビューは別々に実行してください。')
        endpoint = '/health' if args.health else '/tasks'
    else:
        if not args.images:
            raise ClientError('missing_images', '-i で評価対象の画像を指定してください。')
        if len(args.images) + len(args.before) + len(args.reference) > MAX_IMAGES:
            raise ClientError('too_many_images', f'画像は修正前・目標を含め合計{MAX_IMAGES}枚以内です。')
        context = args.context
        if args.context_file:
            try:
                with args.context_file.open('r', encoding='utf-8-sig') as f:
                    text = f.read(12001)
                context += '\n' + text
            except (OSError, UnicodeError):
                raise ClientError('context_read_error', '補足ファイルをUTF-8で読み込めません。') from None
        if len(context) > 12000:
            raise ClientError('context_too_large', '補足は合計12000文字以内です。')
        preset = presets.get(args.task)
        # The server owns its task registry. Preserve server-only custom tasks.
        task = preset.get('task', args.task) if preset else args.task
        if preset:
            context += '\n\nローカルpresetの確認観点:\n' + '\n'.join(preset['criteria'])
        if len(context) > 12000:
            raise ClientError('context_too_large', 'presetの確認観点を含め、補足は合計12000文字以内です。')
        images = [read_image(path, role) for role, paths in
                  [('current', args.images), ('before', args.before), ('reference', args.reference)] for path in paths]
        body = json.dumps({'task': task, 'context': context, 'images': images}, ensure_ascii=False).encode('utf-8')
        if len(body) > MAX_BODY:
            raise ClientError('request_too_large', 'Base64変換後のリクエストが18MiBを超えています。画像の枚数やサイズを減らしてください。')
        endpoint = '/review'
    return endpoint, body


def exchange_flask(args, body, opener):
    """UI reviewer compatibility: /api/config + multipart /api/evaluate.

    Only used after a /review 404, so a timeout never causes duplicate billing.
    Keep the Markdown response verbatim; it has no machine-readable verdict.
    """
    try:
        with opener.open(args.server.rstrip('/') + '/api/config', timeout=args.timeout) as response:
            config = json.loads(response.read(65536))
        source = json.loads(body)
        modes = {mode['id'] for mode in config['modes']}
        # Legacy presets may map to general for the JSON API, while the UI
        # server exposes that preset as its own native mode.
        mode = args.task if args.task in modes else source['task']
        if mode == 'general':
            mode = 'comprehensive'
        if mode not in modes:
            raise ClientError('unsupported_server_preset', f'Flaskレビュアーにpresetがありません: {mode}', 3)
        boundary = 'metroplex-' + uuid.uuid4().hex
        parts, images = [], []
        comparison = any(img['role'] == 'before' for img in source['images'])
        for index, img in enumerate(source['images']):
            field = f'img{index}'
            role = {'current': 'after' if comparison else 'screenshot',
                    'before': 'before', 'reference': 'reference'}[img['role']]
            images.append({'field': field, 'role': role, 'label': img['name']})
            extension = {'image/png': 'png', 'image/jpeg': 'jpg', 'image/webp': 'webp'}[img['mime_type']]
            parts.append((f'--{boundary}\r\nContent-Disposition: form-data; name="{field}"; '
                          f'filename="image-{index}.{extension}"\r\nContent-Type: {img["mime_type"]}\r\n\r\n').encode()
                         + base64.b64decode(img['data']) + b'\r\n')
        payload = dict(kind='compare' if comparison else 'evaluate', mode=mode,
            options=[option['id'] for option in config.get('options', []) if option.get('default')],
            context=source['context'], extra='', model=config['default_model'],
            thinking=config.get('default_thinking', 'low'), images=images)
        parts.append(f'--{boundary}\r\nContent-Disposition: form-data; name="payload"\r\n\r\n'.encode()
                     + json.dumps(payload, ensure_ascii=False).encode('utf-8') + b'\r\n')
        parts.append(f'--{boundary}--\r\n'.encode())
        request = Request(args.server.rstrip('/') + '/api/evaluate', data=b''.join(parts),
            headers={'Content-Type': f'multipart/form-data; boundary={boundary}'}, method='POST')
        with opener.open(request, timeout=args.timeout) as response:
            result = json.loads(response.read(2 * 1024 * 1024 + 1))
        if not isinstance(result.get('result'), str) or not result['result'].strip():
            raise ValueError('missing markdown review')
        return dict(ok=True, advisory=True, api_version=3, backend='flask-ui',
            preset=args.task, server_mode=mode,
            request_id=str(result.get('id', uuid.uuid4().hex)),
            model=result.get('model', payload['model']), elapsed_seconds=result.get('elapsed_sec'),
            markdown_review=result['result'], raw_response=result,
            images=[dict(id=f'image_{i+1}', name=img['name'], role=img['role'])
                    for i,img in enumerate(source['images'])])
    except HTTPError as exc:
        raise ClientError('server_http_error', f'FlaskレビュアーがHTTP {exc.code}を返しました。', 3) from None
    except (ValueError, KeyError, TypeError):
        raise ClientError('invalid_server_response', 'Flaskレビュアーの応答形式が不正です。', 3) from None
    except (TimeoutError, socket.timeout):
        raise ClientError('server_timeout', 'Flaskレビュアーがタイムアウトしました。自動再送しません。', 3, True) from None
    except URLError:
        raise ClientError('server_unavailable', 'Flaskレビュアーに接続できません。', 3, True) from None


def exchange(args, endpoint, body):
    request = Request(args.server.rstrip('/') + endpoint, data=body,
                      headers={'Content-Type': 'application/json'} if body else {},
                      method='POST' if body else 'GET')
    # Local requests never use HTTP_PROXY/HTTPS_PROXY.
    opener = build_opener(ProxyHandler({}))
    try:
        with opener.open(request, timeout=args.timeout) as response:
            raw = response.read(2 * 1024 * 1024 + 1)
    except HTTPError as exc:
        if endpoint == '/review' and exc.code == 404:
            return exchange_flask(args, body, opener)
        try:
            result = json.loads(exc.read(65536))
            error = result['error']
            raise ClientError(error['code'], error['message'], 3, error.get('retryable', False), result.get('request_id'), result.get('execution'))
        except (ValueError, KeyError, TypeError):
            raise ClientError('server_http_error', f'サーバーがHTTP {exc.code}を返しました。', 3) from None
    except (TimeoutError, socket.timeout):
        raise ClientError('server_timeout', 'サーバー応答がタイムアウトしました。処理が続いている可能性があります。', 3, True) from None
    except URLError:
        raise ClientError('server_unavailable', 'サーバーに接続できません。boot.bat / boot.shで起動してください。', 3, True) from None
    try:
        result = json.loads(raw)
        if endpoint == '/health' and isinstance(result, dict) and result.get('status') == 'ok':
            result = dict(ok=True, backend='flask-ui', status='ok', model=result.get('model'))
        if not isinstance(result, dict) or result.get('ok') is not True:
            raise ValueError('invalid result')
        if endpoint == '/review' and result['review']['verdict'] not in ('pass', 'needs_attention', 'inconclusive'):
            raise ValueError('invalid verdict')
    except (ValueError, KeyError, TypeError):
        raise ClientError('invalid_server_response', 'サーバーの応答形式が不正です。', 3) from None
    return result


def render_text(result):
    if not result['ok']:
        return f"エラー [{result['error']['code']}]: {result['error']['message']}"
    if 'markdown_review' in result:
        return result['markdown_review'] + f'\n\nモデル: {result["model"]}\n機械判定: 未提供（評価本文を確認してください）'
    if 'review' not in result:
        return json.dumps(result, ensure_ascii=False, indent=2)
    r = result['review']
    visual_review = result.get('api_version', 1) >= 2
    labels = {'pass': '気になる箇所なし', 'needs_attention': '気になる箇所あり', 'inconclusive': '判断材料不足'} if visual_review else {'pass': '問題なし', 'needs_attention': '要確認', 'inconclusive': '判定不能'}
    verdict = labels[r['verdict']]
    names = {image['id']: f"{image['id']} ({image['name']}, {image['role']})" for image in result['images']}
    lines = [f'判定: {verdict}', r['summary']]
    for i, f in enumerate(r['findings'], 1):
        salience = f['visual_salience'] if visual_review else f['severity']
        lines += ['', f"{i}. [{salience}] {f['observation']}",
                  '   対象: ' + ', '.join(names[id_] for id_ in f['image_ids']),
                  f"   位置: {f['location']}", f"   根拠: {f['evidence']}"]
        if visual_review:
            lines.append(f"   違和感の理由: {f['discomfort_reason']}")
            if f['alternative_interpretation']:
                lines.append(f"   別の解釈: {f['alternative_interpretation']}")
            lines += [f"   確認候補: {f['check_suggestion']}",
                      f"   観察の確かさ: {f['observation_confidence']}"]
        else:
            # Continue displaying results from a server that has not been upgraded yet.
            if f['hypothesis']:
                lines.append(f"   仮説: {f['hypothesis']}")
            lines += [f"   修正候補: {f['suggested_action']}", f"   確かさ: {f['certainty']}"]
    for key, label in [('improved', '改善'), ('regressed', '悪化'), ('unchanged', '変化なし'), ('limitations', '比較の制約')]:
        if r['comparison'][key]:
            lines += ['', label + ':'] + ['- ' + x for x in r['comparison'][key]]
    for key, label in [('limitations', '判断の制約'), ('next_checks', '次に確認すること')]:
        if r[key]:
            lines += ['', label + ':'] + ['- ' + x for x in r[key]]
    lines += ['', f"request_id: {result['request_id']}"]
    if 'execution' in result:
        execution = result['execution']
        actual = execution['service_tier'] or 'APIから未報告'
        lines.append(f"処理枠: {actual}")
        if execution['fallback_used']:
            lines.append(f"Standardへの自動切替: {execution['fallback_reason']}")
    return '\n'.join(lines)


def main(argv=None):
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, 'reconfigure'):
            stream.reconfigure(encoding='utf-8')
    args = None
    destination = None
    exit_code = 0
    try:
        args = parser().parse_args(argv)
        if args.output:
            destination = output_path(args.output)
        if args.list_presets or not (args.health or args.list_tasks):
            presets = load_presets(args.presets_file)
        else:
            presets = {}
        endpoint, body = prepare_request(args, presets)
        if args.list_presets:
            result = {'ok': True, 'presets_file': str(args.presets_file.resolve()), 'presets': presets}
        elif args.validate_only:
            request = json.loads(body)
            result = {'ok': True, 'advisory': True, 'validated_only': True,
                      'preset': args.task, 'task': request['task'],
                      'local_preset': args.task in presets,
                      'server_registration_checked': False,
                      'context': request['context'],
                      'images': [{'name': item['name'], 'role': item['role'],
                                  'mime_type': item['mime_type'],
                                  'sha256': hashlib.sha256(base64.b64decode(item['data'])).hexdigest()}
                                 for item in request['images']]}
        else:
            if endpoint == '/review' and destination is None:
                destination = output_path()
                if args.text:
                    destination = destination.with_suffix('.txt')
            result = exchange(args, endpoint, body)
            if endpoint == '/review':
                result['advisory'] = True
        if args.fail_on_issues and 'review' in result:
            exit_code = {'pass': 0, 'needs_attention': 4, 'inconclusive': 5}[result['review']['verdict']]
    except ClientError as exc:
        result = {'ok': False, 'error': {'code': exc.code, 'message': exc.message, 'retryable': exc.retryable}}
        if exc.request_id:
            result['request_id'] = exc.request_id
        if exc.execution:
            result['execution'] = exc.execution
        exit_code = exc.exit_code
    text_mode = args.text if args else '--text' in (argv if argv is not None else sys.argv[1:])
    if destination:
        result['output_file'] = str(destination)
    output = render_text(result) if text_mode else json.dumps(result, ensure_ascii=False, indent=2)
    if text_mode and destination:
        output += f'\n保存先: {destination}'
    if destination:
        try:
            destination.parent.mkdir(parents=True, exist_ok=True)
            saved_output = json.dumps(result, ensure_ascii=False, indent=2) if text_mode and destination.suffix.lower() == '.json' else output
            destination.write_text(saved_output + '\n', encoding='utf-8')
        except OSError:
            result = {'ok': False, 'error': {'code': 'output_write_error', 'message': '結果ファイルを書き込めません。', 'retryable': False}}
            output = render_text(result) if text_mode else json.dumps(result, ensure_ascii=False, indent=2)
            exit_code = 2
    print(output)
    return exit_code

if __name__ == '__main__':
    raise SystemExit(main())
