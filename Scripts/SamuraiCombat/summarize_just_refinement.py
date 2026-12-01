"""Collect only completed refinement/regression evidence for the current DLL.

Run after final 60/30 Hz refinement and 60 Hz Just regression processes exit.
Uses standard-library Python. The optional reference JSON is explicitly read-only;
the only output is this project's Saved/CodexEnemy/just-refinement-summary.json.
"""
import ast
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / 'Saved/CodexEnemy/just-refinement-summary.json'
REFERENCE = Path('D:/UNREAL PROJECT/GrandBlueFantasyDemo/Config/SGCombat.json')
SCRIPTS = ROOT / 'Scripts/SamuraiCombat'


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def evidence(path):
    path = Path(path).resolve()
    digest = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    stat = path.stat()
    label = str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path)
    return {'file': label, 'bytes': stat.st_size, 'sha256': digest.hexdigest(),
            'modified_utc': datetime.fromtimestamp(stat.st_mtime, timezone.utc).isoformat()}


def default_cases(script, refinement):
    """Read the fixture's literal case names without executing Unreal/test code."""
    tree = ast.parse(script.read_text(encoding='utf-8-sig'))
    variable = 'SPECS' if refinement else 'CASES'
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == variable for t in node.targets):
            if refinement and isinstance(node.value, ast.Dict):
                return {ast.literal_eval(key) for key in node.value.keys}
            if not refinement and isinstance(node.value, ast.Call) and len(node.value.args) == 2:
                return set(ast.literal_eval(node.value.args[1]))
    raise RuntimeError('Cannot identify default case coverage: ' + str(script))


def passed_report(path):
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    require(data.get('status') == 'passed' and not data.get('error'), 'Unfinished/failed report: ' + str(path))
    return data


def collect_validation(kind, fps, minimum_time):
    refinement = kind == 'just-refinement'
    path = ROOT / f'Saved/CodexEnemy/{kind}-{fps}.json'
    script = SCRIPTS / ('validate_just_refinement.py' if refinement else 'validate_just_combat.py')
    data = passed_report(path)
    require(path.stat().st_mtime > minimum_time, 'Stale report: current DLL/build is newer than ' + str(path))
    # Fixture-only scheduling changes do not invalidate evidence for the same
    # runtime DLL. Record the current file separately; its hash is not proof of
    # which source bytes executed in an earlier validation process.
    source_modified_after_report = script.stat().st_mtime > path.stat().st_mtime
    checks, cases = data.get('checks', []), data.get('cases', [])
    require(data.get('fps') == fps and cases and checks, 'Missing FPS, cases or assertions: ' + str(path))
    require(data.get('failures') == 0 and all(check.get('passed') is True for check in checks),
            'Failed assertion in ' + str(path))
    names = [case['case'] for case in cases]
    expected = default_cases(script, refinement)
    require(len(names) == len(set(names)), 'Duplicate case names in ' + str(path))
    require(set(names).issubset(expected), 'Unknown case names in ' + str(path))
    require(all(any(check.get('case') == name for check in checks) for name in names),
            'A completed case has no assertions: ' + str(path))
    # Final 60 Hz reports must contain full suites. A 30 Hz targeted follow-up
    # reports its exact coverage and missing cases instead of implying a full run.
    missing = sorted(expected - set(names))
    require(fps != 60 or not missing, 'Incomplete final 60 Hz suite: ' + ', '.join(missing))
    return dict(evidence(path), kind=kind, fps=fps, checks=len(checks), failures=0,
                cases=names, case_count=len(names), complete_default_suite=not missing,
                untested_default_cases=missing,
                current_fixture_source=dict(evidence(script), modified_after_report=source_modified_after_report,
                                            execution_hash_verified=False),
                coverage_basis='Recorded report case names compared with current fixture defaults; current source hash is not an execution snapshot.',
                method=data.get('method'), captures=data.get('captures', []))


def collect_assets():
    path = ROOT / 'Saved/CodexCombat/just-refinement-assets.json'
    data = passed_report(path)
    require(data.get('apply_requested') is True and data.get('version') == 'sg_full_stop_ground_slam_armor_v1',
            'Asset report is not the applied refinement migration')
    energy = data['energy']
    require(energy.get('medium_unchanged') is True, 'Migration did not preserve medium tier')
    expected = {'high_first_hit_stop_seconds': .2, 'high_ordinary_hit_stop_seconds': .15,
                'high_just_hit_stop_seconds': .25, 'high_finisher_hit_stop_seconds': .38}
    require(all(abs(energy['after'][key] - value) < .00001 for key, value in expected.items()),
            'Applied high-energy stop durations differ from reference mapping')
    moves = data['moves']
    require(len(moves) == 7 and len({row['path'] for row in moves}) == 7, 'Incomplete Boris move audit')
    for row in moves:
        require(row['breaks_high_energy_armor'] is row['path'].endswith('/DA_Boris_LeapSlam'),
                'Unexpected armor-breaking move: ' + row['path'])
    packages = []
    for package in [energy['path'], *[row['path'] for row in moves]]:
        require(package.startswith(('/Game/SamuraiCombat/', '/Game/SamuraiEnemy/')), 'Unowned migrated package')
        file = (ROOT / 'Content' / (package.removeprefix('/Game/') + '.uasset')).resolve()
        require(file.is_relative_to(ROOT / 'Content'), 'Migrated package escapes Content')
        require(file.stat().st_mtime <= path.stat().st_mtime + 1., 'Asset changed after migration evidence: ' + package)
        packages.append(evidence(file))
    return dict(evidence(path), report=data, current_packages=packages)


def main():
    result = {'created_utc': datetime.now(timezone.utc).isoformat(), 'status': 'failed',
              'reports': [], 'warnings': [],
              'evidence_limit': 'Report freshness, current DLL SHA-256 and successful build log; not a recorded loaded-module or executed-fixture hash.'}
    try:
        dll = ROOT / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
        build = ROOT / 'Saved/CodexCombat/just-refinement-build.log'
        result['dll'] = evidence(dll)
        text = build.read_text(encoding='utf-8-sig', errors='replace')
        outcomes = [line.strip() for line in text.splitlines() if line.strip().startswith('Result:')]
        require(outcomes and outcomes[-1] == 'Result: Succeeded', 'Refinement build did not succeed')
        require(build.stat().st_mtime >= dll.stat().st_mtime, 'Build log predates current DLL')
        result['build'] = dict(evidence(build), result=outcomes[-1])
        minimum_time = max(dll.stat().st_mtime, build.stat().st_mtime)
        for kind, fps in (('just-refinement', 60), ('just-refinement', 30), ('just-combat', 60)):
            result['reports'].append(collect_validation(kind, fps, minimum_time))
        result['assets'] = collect_assets()
        for row in result['reports']:
            if row['current_fixture_source']['modified_after_report']:
                result['warnings'].append(
                    f"{row['kind']} {row['fps']} Hz predates a fixture-source edit. Recorded results still belong to the current DLL/build; current fixture hash does not describe that earlier execution.")
            if not row['complete_default_suite']:
                result['warnings'].append(f"{row['kind']} {row['fps']} Hz covers {row['case_count']} selected cases; see untested_default_cases.")
        if REFERENCE.is_file():
            require(not REFERENCE.resolve().is_relative_to(ROOT), 'Reference must be the separate read-only project')
            result['reference'] = dict(evidence(REFERENCE), access='read_only', optional=True)
        else:
            result['reference'] = {'file': str(REFERENCE), 'available': False, 'optional': True}
            result['warnings'].append('Optional source SGCombat.json is unavailable; no reference hash was inferred.')
        result.update(status='passed', failures=0,
                      total_checks=sum(row['checks'] for row in result['reports']),
                      total_case_runs=sum(row['case_count'] for row in result['reports']))
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, SyntaxError) as error:
        result.update(error=str(error), failures=1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False), encoding='utf-8')
    print(json.dumps({'status': result['status'], 'file': str(OUT), 'checks': result.get('total_checks', 0),
                      'case_runs': result.get('total_case_runs', 0), 'error': result.get('error')}, ensure_ascii=False))
    return 0 if result['status'] == 'passed' else 1


if __name__ == '__main__':
    raise SystemExit(main())
