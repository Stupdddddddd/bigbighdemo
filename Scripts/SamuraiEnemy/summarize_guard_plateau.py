"""Fresh-binary evidence for stable guard framing, recoil buffers and player HUD."""
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

root = Path(__file__).resolve().parents[2]
dll = root / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
paths = ['Saved/CodexEnemy/enemy-validation-60.json', 'Saved/CodexCombat/guard-validation-60.json',
         'Saved/CodexEnemy/guard-plateau-60.json', 'Saved/CodexEnemy/guard-plateau-30.json',
         'Saved/CodexEnemy/boris-combo-deflection-tap-60.json',
         'Saved/CodexEnemy/boris-combo-deflection-precision-60.json']
def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))
def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()
evidence = []
for relative in paths:
    path = root / relative
    assert path.stat().st_mtime >= dll.stat().st_mtime, 'Stale report: '+relative
    report = read(path)
    assert report.get('completed', True) and report.get('status', 'passed') == 'passed', relative
    assert report['failures'] == 0 and not report.get('error'), relative
    assert report['checks'] and all(c.get('passed', c.get('pass', False)) for c in report['checks']), relative
    evidence.append(dict(file=relative, checks=len(report['checks']), sha256=digest(path)))
rendered = read(root / paths[2])
measures = []
for case in rendered['cases']:
    name = case['case']
    if name.startswith('air_'):
        measures.append(dict(case=name, request=case['requested_at'], landing=case['land_at'],
            recovery=case['cancel_at'], after_landing_seconds=case['cancel_at']-case['land_at']))
    elif 'recoil_' in name:
        measures.append(dict(case=name, retreat_cm=case.get('recoil_end_retreat'),
            request=case['requested_at'], recoil_end=case.get('recoil_end_at'), next_action=case.get('resumed_at')))
camera = [c for c in rendered['checks'] if 'spread_cm' in c or 'max_edge' in c]
audit = root / 'Saved/CodexEnemy/player-impact-asset-audit.json'
assert audit.stat().st_mtime >= dll.stat().st_mtime and read(audit)['status'] == 'passed'
result = dict(status='passed', generated_utc=datetime.now(timezone.utc).isoformat(),
    checks=sum(r['checks'] for r in evidence), failures=0, reports=evidence,
    binary_sha256=digest(dll), asset_audit_sha256=digest(audit), camera=camera, recovery=measures,
    scope='Development Editor native regression plus rendered 60Hz/30Hz PIE; real contacts and CMC movement. Strong-recoil fixture temporarily disables Slam knockdown, preserving its authored ground reaction; no fixture settings are saved.')
(root / 'Saved/CodexEnemy/guard-plateau-summary.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
print(f"Stable guard / recoil / HUD: {result['checks']} checks, 0 failures")
