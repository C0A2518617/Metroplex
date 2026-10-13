"""Compare every old revision by exact doc/mesh hashes, never update the baseline."""
import json,hashlib
from pathlib import Path
p=Path(__file__).resolve().parent
def rows(name):
 return {tuple(map(int,(r:=l.split())[:4])):r[4:] for l in (p/name).read_text().splitlines()}
a,b=rows('baseline-all-layers.txt'),rows('current-all-layers.txt')
changed=[k for k,v in a.items() if b.get(k)!=v]
extra=sorted(set(b)-set(a));expected={(s,r,l,c) for s,r in [(33,2),(45,2),(32,3)] for l in range(3) for c in range(3)}
lowmid={8,9,10,56,59,66,67,82,91,92,93,11,12,39,41,49,50,53,58,68,73,75}
report={'baseline_rows':len(a),'baseline_revisions':len({k[:2] for k in a}),'unchanged_rows':len(a)-len(changed),'changed_or_missing':changed,'new_rows':extra,'new_rows_match_three_successors':set(extra)==expected,'low_medium_protected_rows':sum(k[0] in lowmid for k in a),'published_eight_rev2_protected_rows':sum(k[0] in {14,32,60,13,46,76,69,74} and k[1]==2 for k in a),'baseline_sha256':hashlib.sha256((p/'baseline-all-layers.txt').read_bytes()).hexdigest(),'current_sha256':hashlib.sha256((p/'current-all-layers.txt').read_bytes()).hexdigest()}
(p/'preservation-verification.json').write_text(json.dumps(report,indent=2)+'\n')
assert not changed, changed
assert set(extra)==expected, extra
print('PASS',len(a),'existing doc/mesh/LOD/palette rows unchanged;',len(extra),'new rows')
