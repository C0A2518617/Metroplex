#!/usr/bin/env python3
"""Compare actual CTest JUnit results and all-revision catalog hashes to baseline.

Usage: python3 compare_validation.py --baseline-dir DIR --junit FINAL.xml
       --hashes FINAL.json --output-dir DIR --ctest-exit 8
Does not change test assertions or interpret baseline failures as passes.
"""
import argparse
import json
import re
from pathlib import Path
import xml.etree.ElementTree as ET

p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--baseline-dir', type=Path, default=Path(__file__).parent)
p.add_argument('--junit', type=Path, required=True)
p.add_argument('--hashes', type=Path, required=True)
p.add_argument('--output-dir', type=Path, required=True)
p.add_argument('--ctest-exit', type=int, required=True)
a = p.parse_args()
a.output_dir.mkdir(parents=True, exist_ok=True)

def read(path):
    return json.loads(path.read_text())

def write(name, value):
    (a.output_dir / name).write_text(json.dumps(value, indent=2) + '\n')

cases = list(ET.parse(a.junit).getroot().iter('testcase'))
failures = []
for case in cases:
    failure, skipped = case.find('failure'), case.find('skipped')
    if failure is not None or skipped is not None:
        output = case.find('system-out')
        detail = failure if failure is not None else skipped
        failures.append({'name': case.get('name'),
                         'status': 'not_run' if skipped is not None else 'failed',
                         'reason': ((output.text if output is not None else detail.text) or '')})
summary = {'total': len(cases), 'passed': len(cases) - len(failures),
           'failed': sum(f['status'] == 'failed' for f in failures),
           'not_run': sum(f['status'] == 'not_run' for f in failures),
           'ctest_exit': a.ctest_exit}
write('final-summary.json', summary)
write('final-failures.json', failures)
baseline_failures = {(f['name'], f['status']) for f in read(a.baseline_dir / 'baseline-failures.json')}
final_failures = {(f['name'], f['status']) for f in failures}
write('test-comparison.json', {
    'baseline': read(a.baseline_dir / 'baseline-summary.json'), 'final': summary,
    'new_failures': sorted(final_failures - baseline_failures),
    'removed_failures': sorted(baseline_failures - final_failures),
    'same_failure_names_and_status': baseline_failures == final_failures})
baseline = {(r['slot'], r['revision']): r for r in read(a.baseline_dir / 'baseline-catalog-hashes.json')}
final = {(r['slot'], r['revision']): r for r in read(a.hashes)}
changed = [{'slot': key[0], 'revision': key[1], 'before': value, 'after': final[key]}
           for key, value in baseline.items() if key in final and value != final[key]]
missing = sorted(set(baseline) - set(final))
added = sorted(set(final) - set(baseline))
expected = sorted((slot, 2) for slot in [28, 29, 34, 35, 47, 48, 72, 77, 78, 79])
write('catalog-comparison.json', {
    'baseline_revisions': len(baseline), 'final_revisions': len(final),
    'baseline_ids': len({key[0] for key in baseline}), 'final_ids': len({key[0] for key in final}),
    'changed': changed, 'missing': missing, 'added': added,
    'expected_new_revisions': expected,
    'all_baseline_revisions_unchanged': not changed and not missing,
    'only_expected_revisions_added': added == expected})
print(json.dumps(summary))
print('new failures:', sorted(final_failures - baseline_failures))
print('catalog changed/missing/added:', len(changed), len(missing), len(added))

# Compare complete captured failure output, retaining assertions, numbers and order.
# Only host-specific checkout prefixes and timestamp prefixes are normalized.
def normalized_reason(text):
    text = text.replace('/workspace/Metroplex-baseline', '<WORKTREE>').replace('/workspace/Metroplex', '<WORKTREE>')
    return re.sub(r'\[\d{4}-\d\d-\d\d [\d:.]+\]', '[TIMESTAMP]', text)

baseline_by_name = {r['name']: r for r in read(a.baseline_dir / 'baseline-failures.json')}
reason_changes = []
for result in failures:
    before = baseline_by_name.get(result['name'])
    if before is not None and normalized_reason(before['reason']) != normalized_reason(result['reason']):
        reason_changes.append({'name': result['name'],
                               'baseline_normalized_reason': normalized_reason(before['reason']),
                               'final_normalized_reason': normalized_reason(result['reason'])})
write('failure-reason-comparison.json', {
    'normalization': ['absolute /workspace/Metroplex-baseline and /workspace/Metroplex checkout prefixes',
                      'bracketed YYYY-MM-DD HH:MM:SS.fraction timestamp prefixes'],
    'compared_common_failure_records': sum(r['name'] in baseline_by_name for r in failures),
    'changed_reasons': reason_changes,
    'all_common_failure_reasons_unchanged': not reason_changes})
print('changed normalized failure reasons:', len(reason_changes))
