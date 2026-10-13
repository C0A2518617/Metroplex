"""Compare failure output lines, not claimed test case counts."""
from pathlib import Path
from collections import Counter
import hashlib,json,re
p=Path(__file__).resolve().parent
pairs=[('aggregate','baseline-tests.txt','delivery-tests.txt'),('asset_preview','baseline-asset_preview_tests.txt','current-asset_preview.txt'),('asset_command','baseline-asset_command_tests.txt','current-asset_command.txt'),('core_simulation','baseline-core_simulation_tests.txt','current-core_simulation.txt')]
report=[]
for name,a,b in pairs:
 def failures(f):return [re.sub(r'at line \d+:', 'at line <source>:',x) for x in (p/f).read_text().splitlines() if x.startswith('FAIL:') or 'check failed' in x.lower()]
 old,new=failures(a),failures(b)
 more=list((Counter(new)-Counter(old)).elements());less=list((Counter(old)-Counter(new)).elements())
 row=dict(target=name,baseline_fail_lines=len(old),current_fail_lines=len(new),baseline_unique_expressions=len(set(old)),current_unique_expressions=len(set(new)),ordered_failure_lines_equal=old==new,new_failures=more,removed_failures=less,current_ordered_sha256=hashlib.sha256('\n'.join(new).encode()).hexdigest())
 report.append(row)
(p/'failure-comparison.json').write_text(json.dumps(report,indent=2)+'\n')
assert all(not r['new_failures'] for r in report),report
print('PASS no new FAIL expressions or counts; see failure-comparison.json')
