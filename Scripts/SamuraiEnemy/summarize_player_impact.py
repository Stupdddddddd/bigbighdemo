"""Collect fresh final-binary regression evidence for player reactions and slam tracking."""
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

root = Path(__file__).resolve().parents[2]
dll = root / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
reports = [
    'Saved/CodexEnemy/enemy-validation-60.json',
    'Saved/CodexCombat/guard-validation-60.json',
    'Saved/CodexEnemy/player-impact-validation.json',
    'Saved/CodexEnemy/boris-combo-deflection-tap-60.json',
    'Saved/CodexEnemy/boris-combo-deflection-precision-60.json',
    'Saved/CodexEnemy/boris-exchange-slam-block.json',
    'Saved/CodexEnemy/boris-exchange-slam-tap.json',
    'Saved/CodexEnemy/boris-exchange-slam-precision.json',
]

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

evidence = []
for relative in reports:
    path = root / relative
    assert path.stat().st_mtime >= dll.stat().st_mtime, f'Stale report: {relative}'
    report = json.loads(path.read_text(encoding='utf-8-sig'))
    assert report.get('completed', True) and report.get('status', 'passed') == 'passed', relative
    assert report.get('failures') == 0 and not report.get('error'), relative
    checks = report['checks']
    assert checks and all(c.get('passed', c.get('pass', False)) for c in checks), relative
    evidence.append(dict(file=relative, checks=len(checks), sha256=digest(path)))

audit_path = root / 'Saved/CodexEnemy/player-impact-asset-audit.json'
assert audit_path.stat().st_mtime >= dll.stat().st_mtime
audit = json.loads(audit_path.read_text(encoding='utf-8-sig'))
assert audit['status'] == 'passed'
impact = json.loads((root / reports[2]).read_text(encoding='utf-8-sig'))
measurements = []
for case in impact['cases']:
    name = case['case']
    result = dict(case=name)
    if name.startswith('ground_'):
        result['land_to_cancel_seconds'] = case['cancel_at'] - case['land_at']
    if name.startswith('block_'):
        result['retreat_cm'] = case['recoil_end_retreat']
        result['camera_push_cm'] = max(row['guard_push'] for row in case['rows'])
    if len(result) > 1:
        measurements.append(result)

assets = [root / 'Content/SamuraiCombat/DA_SamuraiCombatConfig.uasset']
assets += sorted((root / 'Content/SamuraiEnemy/Boris').glob('DA_*.uasset'))
assets += [root / 'Content/SamuraiEnemy/Boris/Montages/AM_Player_BorisLightHit.uasset']
summary = dict(
    status='passed', generated_utc=datetime.now(timezone.utc).isoformat(),
    checks=sum(item['checks'] for item in evidence), failures=0,
    binary_sha256=digest(dll), reports=evidence, measurements=measurements,
    saved_asset_audit=audit, assets={str(path.relative_to(root)): digest(path) for path in assets},
    scope='Development Editor; 60Hz native regression and rendered PIE; not a performance benchmark.',
)
out = root / 'Saved/CodexEnemy/player-impact-summary.json'
out.write_text(json.dumps(summary, indent=2, ensure_ascii=False), encoding='utf-8')
print(f"Player impact final verification: {summary['checks']} checks, 0 failures")
