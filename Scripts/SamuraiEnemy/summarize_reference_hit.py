"""Collect fresh-binary evidence for the video-reference incoming-hit revision."""
import hashlib, json
from datetime import datetime, timezone
from pathlib import Path

root = Path(__file__).resolve().parents[2]
dll = root/'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
def read(path): return json.loads(path.read_text(encoding='utf-8-sig'))
def digest(path): return hashlib.sha256(path.read_bytes()).hexdigest()
paths = ['Saved/CodexEnemy/enemy-validation-60.json', 'Saved/CodexCombat/guard-validation-60.json',
         'Saved/CodexEnemy/reference-hit-60.json', 'Saved/CodexEnemy/reference-hit-30.json',
         'Saved/CodexEnemy/reference-hit-reach.json', 'Saved/CodexEnemy/boris-combo-deflection-tap-60.json',
         'Saved/CodexEnemy/boris-combo-deflection-precision-60.json']
evidence = []
for relative in paths:
    path = root/relative
    assert path.stat().st_mtime >= dll.stat().st_mtime, 'Stale report: '+relative
    report = read(path)
    assert report.get('completed',True) and report.get('status','passed') == 'passed', relative
    assert report['failures'] == 0 and not report.get('error'), relative
    assert report['checks'] and all(c.get('passed',c.get('pass',False)) for c in report['checks']), relative
    evidence.append(dict(file=relative, checks=len(report['checks']), sha256=digest(path)))

reach = read(root/paths[4])
pairs = {}
for case in reach['cases']:
    parts = case['case'].split('_')
    if len(parts)==3 and parts[1].isdigit():
        pairs.setdefault(int(parts[1]),{})[parts[2]] = case['contacts']
improved = [d for d,pair in pairs.items() if pair.get('base')==0 and pair.get('wide',0)>0]
assert improved, 'Expanded geometry must rescue a real miss at an identical starting separation'
assert all(pair['wide'] >= pair['base'] for pair in pairs.values()), 'Padding must not lose baseline contacts'

rendered = read(root/paths[2])
reaction = []
for case in rendered['cases']:
    if not case['case'].startswith('light_'): continue
    reaction.append(dict(case=case['case'], retreat_cm=case.get('light_retreat'),
        input_at=case.get('requested_at'), recoil_end=case.get('light_recoil_end'), action_at=case.get('cancel_at'),
        peak_camera_cm=max(r['shake_cm'] for r in case['rows']), audio_observed=any(r['audio'] for r in case['rows']),
        minimum_health=min(r['health'] for r in case['rows'])))
audit = root/'Saved/CodexEnemy/player-impact-asset-audit.json'
assert audit.stat().st_mtime >= dll.stat().st_mtime and read(audit)['status']=='passed'
result = dict(status='passed', generated_utc=datetime.now(timezone.utc).isoformat(),
    checks=sum(r['checks'] for r in evidence), failures=0, reports=evidence, reaction=reaction,
    binary_sha256=digest(dll), asset_audit_sha256=digest(audit),
    rescued_separations_cm=improved, contact_pairs=pairs,
    scope='Development Editor native regression plus rendered PIE with real audio, confirmed damage, montage rates, collision-swept recoil, input buffering and bone projection. Timing tested under 60/30 FPS limits; not a performance benchmark.')
(root/'Saved/CodexEnemy/reference-hit-summary.json').write_text(json.dumps(result,indent=2),encoding='utf-8')
print(f"Reference hit feedback: {result['checks']} checks, 0 failures; rescued distances: {improved}")
