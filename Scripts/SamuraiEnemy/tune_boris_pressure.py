"""Explicit Boris distance-band/continuous-pressure migration.

Pass -SamuraiApplyBorisPressure after compiling the native module. Without it this
is a read-only audit. Only known prior preset values are migrated; custom values
remain authoritative. No montage, attack window, source asset or map is changed.
"""
import datetime
import json
import os
import shutil
import traceback
import unreal

APPLY = '-samuraiapplyborispressure' in unreal.SystemLibrary.get_command_line().lower().split()
ROOT = '/Game/SamuraiEnemy/Boris/'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
OUTPUT = os.path.join(DIRECTORY, 'boris-pressure.json')
BACKUP = os.path.join(DIRECTORY, 'PressureBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
report = {'status': 'starting', 'apply_requested': APPLY, 'changes': [], 'backups': []}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def near(a, b):
    return abs(float(a) - float(b)) < .0002


def load(name, cls):
    asset = unreal.load_asset(ROOT + name)
    require(isinstance(asset, cls), 'Missing or incompatible owned asset: ' + ROOT + name)
    return asset


def plan(asset, name, old_values, desired):
    old = asset.get_editor_property(name)
    status = 'already_applied' if near(old, desired) else ('planned' if any(near(old, v) for v in old_values) else 'preserved_custom_value')
    row = {'asset': asset.get_path_name(), 'property': name, 'before': old, 'after': desired, 'status': status}
    report['changes'].append(row)
    return (asset, name, desired, row) if status == 'planned' else None


def backup(asset):
    path = asset.get_path_name().split('.')[0]
    require(path.startswith(ROOT), 'Migration is restricted to Boris owned assets')
    if path in report['backups']:
        return
    source = os.path.join(unreal.Paths.project_content_dir(), path[len('/Game/'):]) + '.uasset'
    destination = os.path.join(BACKUP, path[len(ROOT):]) + '.uasset'
    require(os.path.isfile(source), 'Expected saved package: ' + source)
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    shutil.copy2(source, destination)
    report['backups'].append(path)


try:
    config = load('DA_BorisEnemy', unreal.SamuraiEnemyConfig)
    probe = load('DA_Boris_Probe', unreal.SamuraiEnemyMove)
    definitions = [
        ('approach_distance', [650.], 650.), ('approach_speed', [220.], 220.),
        ('melee_enter_distance', [180.], 180.), ('melee_exit_distance', [200.], 200.),
        ('melee_stand_off_distance', [150.], 150.), ('chase_speed', [330.], 330.),
        ('path_refresh_seconds', [.25], .25),
        ('observe_seconds', [.65, .12], 0.), ('between_attacks', [.65, .7, .08], 0.),
        ('light_hit_reaction_degrees', [3.2], 8.), ('light_hit_reaction_seconds', [.16], .24)]
    operations = [plan(config, name, old, desired) for name, old, desired in definitions]
    operations.append(plan(probe, 'cooldown', [1.6, .8], 0.))
    operations = [op for op in operations if op]
    if APPLY:
        dirty = {}
        for asset, name, desired, row in operations:
            backup(asset)
            asset.set_editor_property(name, desired)
            row['status'] = 'applied'
            dirty[asset.get_path_name()] = asset
        for asset in dirty.values():
            require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + asset.get_path_name())
        report['backup_directory'] = os.path.abspath(BACKUP) if report['backups'] else None
    report['resulting_config'] = {name: config.get_editor_property(name) for name, _, _ in definitions}
    report['resulting_probe_cooldown'] = probe.get_editor_property('cooldown')
    report['policy'] = 'Choose a ready legal move after authored recovery; never bypass any explicit per-move cooldown.'
    report['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_BORIS_PRESSURE_' + report['status'].upper())
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(DIRECTORY, exist_ok=True)
    with open(OUTPUT, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
