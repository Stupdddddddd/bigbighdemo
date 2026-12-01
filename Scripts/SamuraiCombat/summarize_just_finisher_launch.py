"""Collect current-build Light4 launch validation without stale stun reports.

Run only after the 60/30 Hz fixture processes have finished. This script neither
launches Unreal nor changes assets. Current source hashes are provenance only.
"""
import ast
from datetime import datetime, timezone
import hashlib
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SAVED = ROOT / 'Saved/CodexEnemy'
OUT = SAVED / 'just-finisher-launch-summary.json'
SCRIPT = ROOT / 'Scripts/SamuraiCombat/validate_just_finisher_launch.py'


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
    return dict(file=str(path.relative_to(ROOT)) if path.is_relative_to(ROOT) else str(path),
                bytes=stat.st_size, sha256=digest.hexdigest(),
                modified_utc=datetime.fromtimestamp(stat.st_mtime, timezone.utc).isoformat())


def default_cases():
    tree = ast.parse(SCRIPT.read_text(encoding='utf-8-sig'))
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'CASES' for t in node.targets):
            if isinstance(node.value, ast.Call) and len(node.value.args) == 2:
                return set(ast.literal_eval(node.value.args[1]))
    raise RuntimeError('Cannot identify literal launch fixture case list')


def case_metrics(case):
    rows = case.get('rows', [])
    fourth = [r for r in rows if r.get('action') == 'LIGHT4']
    stopped = [r for r in fourth if r.get('hitpause')]
    finite_values = lambda key: [float(r[key]) for r in rows if isinstance(r.get(key), (float, int))]
    return dict(case=case['case'], sampled_rows=len(rows),
                contact_actions=[r.get('action') for r in case.get('hits', [])],
                maximum_horizontal_travel_cm=max(finite_values('travel'), default=0.),
                maximum_height_cm=max(finite_values('height'), default=0.),
                maximum_spend_count=max(finite_values('spend_count'), default=0),
                maximum_total_energy_spent=max(finite_values('spent'), default=0.),
                fourth_start=case.get('fourth_started'),
                fourth_pause_seconds=sorted({float(r['pause_seconds']) for r in stopped if 'pause_seconds' in r}),
                observed_reactions=sorted({r['reaction'] for r in rows if r.get('reaction')}),
                loaded_config=case.get('loaded_config', case.get('config')))


def collect_report(fps, minimum_time):
    path = SAVED / f'just-finisher-launch-{fps}.json'
    data = json.loads(path.read_text(encoding='utf-8-sig'))
    require(data.get('status') == 'passed' and not data.get('error'), 'Incomplete or failed report: ' + str(path))
    require(path.stat().st_mtime > minimum_time, 'Report predates current DLL/build: ' + str(path))
    require(data.get('fps') == fps, 'Unexpected report frame-rate label')
    cases, checks = data.get('cases', []), data.get('checks', [])
    require(cases and checks and data.get('failures') == 0, 'No completed assertions: ' + str(path))
    require(all(c.get('passed') is True for c in checks), 'Failed assertion: ' + str(path))
    names = [c['case'] for c in cases]
    expected = default_cases()
    require(len(names) == len(set(names)) and set(names).issubset(expected), 'Duplicate or unknown cases')
    require(all(any(c.get('case') == name for c in checks) for name in names), 'Case without assertions')
    missing = sorted(expected - set(names))
    require(fps != 60 or not missing, '60 Hz launch suite is incomplete: ' + ', '.join(missing))
    return dict(evidence(path), fps=fps, checks=len(checks), failures=0, cases=names,
                case_count=len(names), complete_default_suite=not missing, untested_default_cases=missing,
                method=data.get('method'), captures=data.get('captures', []), loaded_config=data.get('loaded_config'),
                current_fixture_source=dict(evidence(SCRIPT), execution_hash_verified=False,
                                            modified_after_report=SCRIPT.stat().st_mtime > path.stat().st_mtime),
                coverage_basis='Recorded cases compared with current literal defaults; current fixture hash is not an execution snapshot.',
                metrics=[case_metrics(c) for c in cases])


def collect_asset_provenance(reports):
    # Existing data and observed reactions only: there is no launch migration.
    candidates = {ROOT / 'Content/SamuraiEnemy/Boris/DA_BorisEnemy.uasset',
                  ROOT / 'Content/ParagonBoris/Characters/Heroes/Boris/Animations/Knockback_Bwd.uasset'}
    for report in reports:
        for case in report['metrics']:
            for package in case['observed_reactions']:
                package = package.split('.')[0]
                if package.startswith('/Game/'):
                    target = (ROOT / 'Content' / (package.removeprefix('/Game/') + '.uasset')).resolve()
                    require(target.is_relative_to(ROOT / 'Content'), 'Reaction path escapes project Content')
                    candidates.add(target)
    return dict(mode='read_only_existing_assets_and_runtime_default_fields',
                migration_performed=False,
                packages=[evidence(p) for p in sorted(candidates) if p.is_file()],
                unavailable_packages=[str(p.relative_to(ROOT)) for p in sorted(candidates) if not p.is_file()],
                limitation='Current package hashes are provenance, not proof of which serialized values an earlier process loaded; fixture assertions report runtime values.')


def main():
    result = dict(created_utc=datetime.now(timezone.utc).isoformat(), status='failed', reports=[], warnings=[],
                  evidence_limit='Fresh reports, current DLL hash and successful build log; no recorded loaded-module or executed-fixture hash.',
                  omitted_legacy_evidence='No old Light4 stun reports or previous full-combat suite are included.')
    try:
        dll = ROOT / 'Binaries/Win64/UnrealEditor-bigbighdemo.dll'
        build = ROOT / 'Saved/CodexCombat/just-finisher-launch-build.log'
        result['dll'] = evidence(dll)
        build_text = build.read_text(encoding='utf-8-sig', errors='replace')
        outcomes = [line.strip() for line in build_text.splitlines() if line.strip().startswith('Result:')]
        require(outcomes and outcomes[-1] == 'Result: Succeeded', 'Latest launch build was not successful')
        require(build.stat().st_mtime >= dll.stat().st_mtime, 'Build log predates current DLL')
        result['build'] = dict(evidence(build), result=outcomes[-1])
        minimum_time = max(dll.stat().st_mtime, build.stat().st_mtime)
        result['reports'] = [collect_report(fps, minimum_time) for fps in (60, 30)]
        result['assets'] = collect_asset_provenance(result['reports'])
        for report in result['reports']:
            if report['current_fixture_source']['modified_after_report']:
                result['warnings'].append(f"{report['fps']} Hz predates a fixture-source edit; current source hash does not identify the earlier execution.")
            if not report['complete_default_suite']:
                result['warnings'].append(f"{report['fps']} Hz covers only the named subset; see untested_default_cases.")
        result.update(status='passed', failures=0,
                      total_checks=sum(r['checks'] for r in result['reports']),
                      total_case_runs=sum(r['case_count'] for r in result['reports']))
    except (OSError, ValueError, KeyError, TypeError, RuntimeError, SyntaxError) as error:
        result.update(error=str(error), failures=1)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False), encoding='utf-8')
    print(json.dumps(dict(status=result['status'], file=str(OUT), checks=result.get('total_checks', 0),
                         case_runs=result.get('total_case_runs', 0), error=result.get('error')), ensure_ascii=False))
    return 0 if result['status'] == 'passed' else 1


if __name__ == '__main__':
    raise SystemExit(main())
