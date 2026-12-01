"""Collect only current-build one-cell / finisher-armor validation reports."""
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SAVED = ROOT / 'Saved'
BUILD = SAVED / 'CodexCombat/just-finisher-armor-build.log'
DLL = ROOT / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
SPECS = {
    'just-finisher-launch-60.json': {'launch', 'cancel_after', 'lethal_replay'},
    'just-refinement-60.json': {'mid_idle_probe', 'high_slam_attack'},
    'just-finisher-armor-60.json': {'armor_windup_probe', 'armor_recovery_slam', 'armor_lethal_probe'},
}


def evidence(path):
    return dict(path=str(path.relative_to(ROOT)), sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
                modified_utc=datetime.fromtimestamp(path.stat().st_mtime, timezone.utc).isoformat())


assert 'Result: Succeeded' in BUILD.read_text(encoding='utf-8-sig')
assert BUILD.stat().st_mtime >= DLL.stat().st_mtime
migration_path = SAVED / 'CodexCombat/finisher-armor-energy.json'
migration = json.loads(migration_path.read_text(encoding='utf-8-sig'))
assert migration['status'] == 'passed' and abs(migration['after'] - migration['preserved']['maximum'] / 3.) < .0001
reports = []
for name, expected in SPECS.items():
    path = SAVED / 'CodexEnemy' / name
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    assert path.stat().st_mtime > BUILD.stat().st_mtime, name + ' predates the current build'
    assert data['status'] == 'passed' and not data.get('error') and data['failures'] == 0, name
    assert all(c['passed'] for c in data['checks'])
    names = [c['case'] for c in data['cases']]
    assert len(names) == len(set(names)) and set(names) == expected, name + ' unexpected coverage'
    reports.append(dict(evidence(path), cases=names, checks=len(data['checks']), failures=0))
result = dict(status='passed', created_utc=datetime.now(timezone.utc).isoformat(),
              build=evidence(BUILD), dll=evidence(DLL), migration=dict(evidence(migration_path), values=migration),
              energy_asset=evidence(ROOT / 'Content/SamuraiCombat/Energy/DA_SamuraiEnergy.uasset'),
              reports=reports, total_cases=sum(len(r['cases']) for r in reports),
              total_checks=sum(r['checks'] for r in reports), failures=0,
              scope='60 Hz focused changed-behavior checks; no previous full-suite or 30 Hz results are included.')
output = SAVED / 'CodexEnemy/just-finisher-armor-summary.json'
output.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding='utf-8')
print(json.dumps(dict(status=result['status'], cases=result['total_cases'], checks=result['total_checks'], file=str(output)), ensure_ascii=False))
