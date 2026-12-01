"""Fresh-binary evidence for inertial guard framing and immediate aerial recovery."""
import hashlib
import json
from datetime import datetime, timezone
from pathlib import Path

root = Path(__file__).resolve().parents[2]
dll = root / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
paths = [
    'Saved/CodexEnemy/enemy-validation-60.json',
    'Saved/CodexCombat/guard-validation-60.json',
    *[f'Saved/CodexEnemy/guard-camera-recovery-{fps}.json' for fps in (30, 60, 120)],
]

def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()

def read(path):
    return json.loads(path.read_text(encoding='utf-8-sig'))

evidence = []
for relative in paths:
    path = root / relative
    assert path.stat().st_mtime >= dll.stat().st_mtime, f'Stale result: {relative}'
    report = read(path)
    assert report.get('completed', True) and report.get('status', 'passed') == 'passed', relative
    assert report['failures'] == 0 and not report.get('error'), relative
    assert report['checks'] and all(c.get('passed', c.get('pass', False)) for c in report['checks']), relative
    evidence.append(dict(file=relative, checks=len(report['checks']), sha256=digest(path)))

def motion_metrics(report, name):
    rows = next(c['rows'] for c in report['cases'] if c['case'] == name)
    return dict(peak_push_cm=max(r['guard_push'] for r in rows),
        peak_push_speed_cm_s=max(abs(b['guard_push']-a['guard_push'])/(b['time']-a['time']) for a,b in zip(rows,rows[1:])),
        max_sample_push_cm=max(abs(b['guard_push']-a['guard_push']) for a,b in zip(rows,rows[1:])))

baseline = read(root / 'Saved/CodexEnemy/guard-camera-before.json')
current = read(root / 'Saved/CodexEnemy/guard-camera-recovery-60.json')
air = next(c for c in current['cases'] if c['case'] == 'air_dodge')
audit = root / 'Saved/CodexEnemy/player-impact-asset-audit.json'
assert audit.stat().st_mtime >= dll.stat().st_mtime and read(audit)['status'] == 'passed'
summary = dict(status='passed', generated_utc=datetime.now(timezone.utc).isoformat(),
    checks=sum(r['checks'] for r in evidence), failures=0, reports=evidence,
    binary_sha256=digest(dll), asset_audit_sha256=digest(audit),
    old_guard=motion_metrics(baseline, 'block_move'), new_guard=motion_metrics(current, 'block_move'),
    aerial_dodge=dict(input_to_cancel_seconds=air['cancel_at']-air['requested_at'],
        height_cm=air['cancel_height'], pose_blend_seconds=air['recovery_blend']),
    scope='Development Editor, native 60Hz and rendered capped 30/60/120Hz PIE. Frame samples are not a hardware performance benchmark.')
out = root / 'Saved/CodexEnemy/guard-camera-recovery-summary.json'
out.write_text(json.dumps(summary, indent=2), encoding='utf-8')
print(f"Guard camera / aerial recovery: {summary['checks']} checks, 0 failures")
