"""Collect only successful reports written after the currently built editor DLL."""
import datetime, hashlib, json
from pathlib import Path
root=Path(__file__).resolve().parents[2]
dll=root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
paths=[root/'Saved/CodexEnemy/energy-validation.json',
       *[root/f'Saved/CodexEnemy/boris-combo-deflection-{case}-60.json' for case in ('tap','precision','cancel')],
       root/'Saved/CodexEnemy/boris-balance-validation-60.json',
       root/'Saved/CodexEnemy/enemy-validation-60.json',root/'Saved/CodexCombat/guard-validation-60.json']
reports=[]
for path in paths:
    data=json.loads(path.read_text(encoding='utf-8-sig'))
    assert path.stat().st_mtime>dll.stat().st_mtime, f'Stale report: {path}'
    # The guard driver writes only at Finish and has no separate status field.
    guard_finished=path.name=='guard-validation-60.json' and len(data.get('checks',[]))>=115
    assert data.get('status')=='passed' or data.get('completed') or guard_finished, f'Incomplete: {path}'
    assert not data.get('error') and data.get('failures')==0, f'Failed: {path}'
    assert data['checks'] and all(c.get('passed',c.get('pass',False)) for c in data['checks'])
    reports.append(dict(path=str(path.relative_to(root)),checks=len(data['checks']),sha256=hashlib.sha256(path.read_bytes()).hexdigest()))
result=dict(created=datetime.datetime.now().isoformat(),status='passed',failures=0,
            checks=sum(r['checks'] for r in reports),dll_sha256=hashlib.sha256(dll.read_bytes()).hexdigest(),reports=reports)
out=root/'Saved/CodexEnemy/energy-feedback-summary.json'
out.write_text(json.dumps(result,indent=2),encoding='utf-8')
print(json.dumps(result,indent=2))
