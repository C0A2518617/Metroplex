#!/usr/bin/env python3
"""Run independent commercial building loops; serialize GPU capture and parallelize Gemini."""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
from datetime import datetime, timezone
import html
import json
from pathlib import Path
import subprocess
import sys
import uuid
import building_loop as loop


def load_inventory(path):
    document = json.loads(path.read_text(encoding='utf-8-sig'))
    rows = document if isinstance(document, list) else document.get('buildings', document.get('items')) if isinstance(document, dict) else None
    if not isinstance(rows, list) or not rows:
        raise ValueError('inventoryは建物行の配列、またはbuildings/items配列が必要です。')
    slots, runs = set(), set()
    for row in rows:
        if not isinstance(row, dict) or not {'slot', 'name', 'density', 'context', 'run'} <= set(row):
            raise ValueError('inventory各行にslot/name/density/context/runが必要です。')
        if type(row['slot']) is not int or row['slot'] < 0:
            raise ValueError('slotは非負の整数が必要です。')
        if not all(isinstance(row[key], str) and row[key].strip() for key in ('name', 'density', 'context', 'run')):
            raise ValueError('name/density/context/runは空でない文字列が必要です。')
        run = Path(row['run'])
        if not run.is_absolute():
            raise ValueError('inventory.runは絶対パスが必要です。')
        resolved = str(run.resolve()).casefold()
        if row['slot'] in slots or resolved in runs:
            raise ValueError('inventoryのslot/runは一意でなければなりません。')
        slots.add(row['slot'])
        runs.add(resolved)
    return rows


def selected_rows(rows, slots):
    if not slots:
        return rows
    selected = {int(part) for text in slots for part in text.split(',') if part}
    unknown = selected - {row['slot'] for row in rows}
    if unknown:
        raise ValueError('inventoryにないslotが指定されました: ' + str(sorted(unknown)))
    return [row for row in rows if row['slot'] in selected]


def options(args, row, action):
    return argparse.Namespace(action=action, run=Path(row['run']), server=args.server, slot=row['slot'],
                              exe=args.exe, snapshot_dir=args.snapshot_dir, input=None, reference=None,
                              appearance=row.get('appearance', args.appearance),
                              generate_target=False, context=row['context'], max_iterations=args.max_iterations,
                              detail_profile=Path(row['detail_profile']) if row.get('detail_profile') else None)


def inspect_run(row):
    run = Path(row['run'])
    if not (run / 'state.json').exists():
        return {'status': 'unprepared', 'advance': False, 'iterations': []}
    with loop.file_lock(run / 'run.lock'):
        state = json.loads((run / 'state.json').read_text(encoding='utf-8'))
        loop.verify_requested_detail_profile(state, row.get('detail_profile'))
        if state.get('slot') != row['slot'] or state.get('context') != row['context']:
            raise ValueError('inventoryとrunのslot/contextが一致しません。')
        if state.get('judge') != (loop.detail.JUDGE if state.get('detail_profile') else loop.JUDGE):
            raise ValueError('このrunのFlash HIGH審査ポリシーが一致しません。')
        loop.fixed_inputs(state, require_target=bool(state.get('target')))
        return state


def run_one(args, row):
    item = {key: row[key] for key in ('slot', 'name', 'density', 'run')}
    try:
        state = inspect_run(row)
        action = args.action
        passed_result = None
        if state['status'] == 'passed':
            saved = options(args, row, 'next')
            saved.exe = saved.snapshot_dir = None
            _, passed_result = loop.execute(saved)
        if action == 'prepare':
            if state['status'] == 'unprepared':
                code, result = loop.execute(options(args, row, 'init'))
            elif state.get('target') and state['status'] not in ('target_error', 'awaiting_target_api'):
                code, result = 0, {'skipped': 'fixed_target_exists'}
            else:
                code, result = 3, {'error': {'code': 'target_resume_required', 'message': 'resume-targetを明示して同じbeforeから再試行してください。'}}
        elif action == 'resume-target':
            code, result = loop.execute(options(args, row, 'resume-target'))
        elif action == 'check':
            code, result = (0, passed_result) if passed_result else loop.execute(options(args, row, 'check'))
        elif state['status'] == 'passed':
            code, result = 0, passed_result
        else:
            code, result = 0, {}
        state = inspect_run(row)
        item.update(code=code, status=state['status'], advance=state.get('advance') is True,
                    target=state.get('target'), before=state.get('before'), iterations=len(state.get('iterations', [])),
                    result=result, judge=state.get('judge'))
        if state.get('iterations'):
            last = state['iterations'][-1]
            item.update(current=last['current'], review=str(Path(row['run']) / last['review']))
            evaluation = json.loads(Path(item['review']).read_text(encoding='utf-8')).get('evaluation', {})
            item['criteria'] = evaluation.get('criteria', [])
            item['regions'] = evaluation.get('regions', [])
        return item
    except (ValueError, OSError, subprocess.SubprocessError) as exc:
        return dict(item, code=2, status='error', advance=False, error=str(exc))


def overview(report, path):
    def image(path_value, title):
        if not path_value:
            return '<span>未作成</span>'
        return f'<a href="{html.escape(Path(path_value).as_uri(), quote=True)}"><img alt="{title}" src="{html.escape(Path(path_value).as_uri(), quote=True)}"></a>'
    cards = []
    for row in report['buildings']:
        findings = '<br>'.join(html.escape(str(criterion.get('id', ''))) + ': ' + html.escape(str(criterion.get('status', '')))
                               + ' ' + html.escape(str(criterion.get('change', ''))) for criterion in row.get('criteria', []) + row.get('regions', []))
        cards.append('<article><h2>' + html.escape(f"{row['slot']} · {row['name']} · {row['density']}") + '</h2>'
                     + '<p>' + html.escape(row['status']) + f" · 評価 {row.get('iterations', 0)}回</p>"
                     + '<div class="images"><figure><figcaption>修正前</figcaption>' + image(row.get('before'), '修正前')
                     + '</figure><figure><figcaption>固定目標</figcaption>' + image(row.get('target'), '固定目標')
                     + '</figure><figure><figcaption>現在</figcaption>' + image(row.get('current'), '現在') + '</figure></div>'
                     + '<p>' + findings + '</p><p>' + html.escape(row.get('error', '')) + '</p></article>')
    document = '<!doctype html><html lang="ja"><meta charset="utf-8"><title>商業建物 Flash HIGH 開発ループ</title><style>body{font:16px system-ui;margin:24px;background:#182026;color:#eee}article{background:#26323a;padding:16px;margin:16px 0;border-radius:8px}.images{display:flex;gap:12px}figure{margin:0;width:33%}img{width:100%;height:250px;object-fit:contain;background:#151b20}h2{font-size:20px}</style><h1>商業建物 Flash HIGH 開発ループ</h1><p>' + html.escape(report['created_at']) + ' · ' + html.escape(json.dumps(report['summary'], ensure_ascii=False)) + '</p>' + ''.join(cards) + '</html>'
    temporary = path.with_name(path.name + '.' + uuid.uuid4().hex + '.tmp')
    temporary.write_text(document, encoding='utf-8')
    temporary.replace(path)


def parser():
    result = argparse.ArgumentParser(description=__doc__)
    result.add_argument('action', choices=['prepare', 'resume-target', 'check', 'status', 'overview'])
    result.add_argument('--inventory', type=Path, required=True)
    result.add_argument('--slots', nargs='+')
    result.add_argument('--exe', type=Path)
    result.add_argument('--snapshot-dir', type=Path)
    result.add_argument('--appearance', help='省略時はasset既定配色。必要なら各inventory行でも指定可能')
    result.add_argument('--server', default='http://127.0.0.1:8765')
    result.add_argument('--workers', type=int, default=4)
    result.add_argument('--max-iterations', type=int, default=4)
    result.add_argument('--output', type=Path)
    result.add_argument('--overview-output', type=Path)
    return result


def execute(args):
    if not 1 <= args.workers <= 4:
        raise ValueError('workersは1〜4です。')
    if args.action in ('prepare', 'check') and not (args.exe or args.snapshot_dir):
        raise ValueError('prepare/checkには固定snapshotの--exeまたは--snapshot-dirが必要です。buildは行いません。')
    if args.exe and args.snapshot_dir:
        raise ValueError('--exe と --snapshot-dir は片方だけ指定してください。')
    inventory = args.inventory.resolve()
    rows = selected_rows(load_inventory(inventory), args.slots)
    initial_hash = loop.digest(inventory)
    results = []
    with ThreadPoolExecutor(max_workers=args.workers) as workers:
        jobs = {workers.submit(run_one, args, row): row for row in rows}
        for job in as_completed(jobs):
            results.append(job.result())
    results.sort(key=lambda row: row['slot'])
    summary = {'total': len(results), 'passed': sum(row['status'] == 'passed' and row['code'] == 0 for row in results),
               'needs_revision': sum(row['status'] == 'needs_revision' for row in results),
               'errors': sum(row['code'] in (2, 3) for row in results),
               'prepared': sum(bool(row.get('target')) for row in results)}
    policies = {json.dumps(row['judge'], sort_keys=True) for row in results if row.get('judge')}
    report = {'action': args.action, 'created_at': datetime.now(timezone.utc).isoformat(),
              'judge': json.loads(next(iter(policies))) if len(policies) == 1 else None,
              'inventory': str(inventory), 'inventory_sha256': initial_hash, 'workers': args.workers,
              'summary': summary, 'buildings': results}
    if loop.digest(inventory) != initial_hash:
        report['inventory_changed'] = True
        summary['errors'] += 1
    stamp = datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')
    output = (args.output or inventory.parent / f'batch-{args.action}-{stamp}-{uuid.uuid4().hex[:6]}.json').resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    loop.save(output, report)
    page = (args.overview_output or inventory.parent / 'overview.html').resolve()
    page.parent.mkdir(parents=True, exist_ok=True)
    overview(report, page)
    code = 3 if summary['errors'] else 4 if any(row['code'] == 4 for row in results) else 0
    return code, {'report': str(output), 'overview': str(page), 'summary': summary}


def main(argv=None):
    code, result = execute(parser().parse_args(argv))
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return code


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except (ValueError, OSError) as exc:
        print(str(exc), file=sys.stderr)
        raise SystemExit(2)
