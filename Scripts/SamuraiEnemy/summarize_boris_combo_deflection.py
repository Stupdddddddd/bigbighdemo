"""Collect only results newer than the final DLL; keep prior exchange evidence separate."""
import hashlib, json, shutil
from pathlib import Path
project=Path(__file__).resolve().parents[2];out=project/'Saved/CodexEnemy'
dll=project/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
reports=[f'boris-combo-deflection-tap-{fps}.json' for fps in [30,60,120]]
reports+=['boris-combo-deflection-precision-60.json','boris-combo-deflection-cancel-60.json','boris-moving-combo.json','enemy-validation-60.json']
summary={'status':'passed','dll_sha256':sha(dll),'checks':0,'failures':0,'reports':[],'tap_metrics':[]}
for name in reports:
    p=out/name;r=json.loads(p.read_text(encoding='utf-8'))
    assert p.stat().st_mtime>=dll.stat().st_mtime, 'stale report '+name
    checks=r['checks'];failures=sum(not c.get('passed',c.get('pass',False)) for c in checks)
    assert checks and failures==0 and not r.get('error') and r.get('status','passed')=='passed' and r.get('completed',True), name
    summary['checks']+=len(checks)
    summary['reports'].append(dict(file=str(p),checks=len(checks),sha256=sha(p)))
    if name.startswith('boris-combo-deflection-tap-'):
        assert len(r['taps'])==10 and len(r['rows'])>10
        summary['tap_metrics'].append(dict(fps=r['fps'],taps=10,
            recoil_cm=[min(t['retreat'] for t in r['taps']),max(t['retreat'] for t in r['taps'])],
            pause_seconds=[min(t['duration'] for t in r['taps']),max(t['duration'] for t in r['taps'])],
            peak_lean=max(x['lean'] for x in r['rows'])))
audit=out/'boris-exchange-asset-audit.json'
assert audit.stat().st_mtime>=dll.stat().st_mtime and json.loads(audit.read_text(encoding='utf-8'))['status']=='passed'
summary['asset_audit_sha256']=sha(audit)
for label in ['BackLean','RepeatedDeflect']:
    shutil.copy2(out/'ComboDeflection-tap-60'/(label+'.png'),project/'Docs/Screenshots'/('BorisComboDeflection_'+label+'.png'))
(out/'boris-combo-deflection-summary.json').write_text(json.dumps(summary,indent=2),encoding='utf-8')
print(json.dumps({'status':summary['status'],'checks':summary['checks'],'failures':0,'tap_metrics':summary['tap_metrics']},ensure_ascii=False))
