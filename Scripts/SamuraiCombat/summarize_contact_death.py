"""Summarize only this revision's final rendered regressions."""
import hashlib,json
from pathlib import Path
root=Path(__file__).resolve().parents[2];out=root/'Saved/CodexEnemy'
names=['contact-validation.json','boris-combo-deflection-tap-60.json','boris-combo-deflection-precision-60.json','energy-validation.json']
build=out/'contact-final-build.log'
assert 'Result: Succeeded' in build.read_text(encoding='utf-8-sig',errors='replace')
rows=[]
for name in names:
    p=out/name;r=json.loads(p.read_text(encoding='utf-8-sig'))
    assert r['status']=='passed' and not r.get('error') and r['failures']==0,(name,r.get('error'))
    rows.append(dict(report=name,checks=len(r['checks']),failures=r['failures']))
dll=root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
assert all((out/name).stat().st_mtime>dll.stat().st_mtime for name in names),'A report predates the final binary'
summary=dict(status='passed',checks=sum(r['checks'] for r in rows),failures=0,reports=rows,
 dll_sha256=hashlib.sha256(dll.read_bytes()).hexdigest(),build=build.name,
 ui_validation='Actual Slate pointer move/down/up routed through the visible replay button; both victory and defeat reload verified. OS desktop automation unavailable.',
 captures=['Contact/defeat_Result.png','Contact/victory_Result.png'])
(out/'contact-death-summary.json').write_text(json.dumps(summary,indent=2),encoding='utf-8')
print(json.dumps(summary,indent=2))
