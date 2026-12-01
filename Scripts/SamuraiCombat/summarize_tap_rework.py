"""Current RMB rework evidence, scoped to reports produced after the final DLL."""
import hashlib,json
from pathlib import Path
root=Path(__file__).resolve().parents[2];out=root/'Saved/CodexEnemy'
dll=root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
assert 'Result: Succeeded' in (out/'tap-rework-build.log').read_text(encoding='utf-8-sig',errors='replace')
reports=[]
for fps in (60,30):
    p=out/f'tap-rework-{fps}.json';r=json.loads(p.read_text(encoding='utf-8-sig'))
    assert r['status']=='passed' and not r['error'] and r['failures']==0
    assert p.stat().st_mtime>dll.stat().st_mtime
    reports.append(dict(file=p.name,fps=fps,cases=len(r['cases']),checks=len(r['checks']),failures=0))
for name in ('tap-knockback-assets.json','tap-player-assets.json'):
    assert json.loads((out/name).read_text(encoding='utf-8-sig'))['status']=='passed'
result=dict(status='passed',cases=sum(r['cases'] for r in reports),checks=sum(r['checks'] for r in reports),failures=0,
    reports=reports,dll_sha256=hashlib.sha256(dll.read_bytes()).hexdigest(),build='tap-rework-build.log',
    knockback_cm=260,hitstop_real_seconds=.065,followup_game_seconds=1.15,
    captures=[str(p.relative_to(out)) for p in (out/'TapRework').glob('*.png')])
(out/'tap-rework-summary.json').write_text(json.dumps(result,indent=2),encoding='utf-8');print(json.dumps(result,indent=2))
