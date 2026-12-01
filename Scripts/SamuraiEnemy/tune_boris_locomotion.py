"""Versioned, backed-up migration of owned Boris tactical movement tuning.

Requires both -SamuraiApplyEnemyAssets and -SamuraiApplyBorisLocomotion to write.
Re-running an applied version preserves subsequent designer changes.
"""
import datetime
import json
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyenemyassets' in FLAGS and '-samuraiapplyborislocomotion' in FLAGS
ASSET = '/Game/SamuraiEnemy/Boris/DA_BorisEnemy'
TAG = 'SamuraiBorisLocomotion'
VERSION = 'persistent_chase_long_orbit_gait_v2'
PREVIOUS_VERSIONS = ('persistent_chase_long_orbit_gait_v1',)
FIELDS = {
    'strafe_seconds_min': 5., 'strafe_seconds_max': 7.,
    'orbit_minimum_seconds': 2.5, 'strafe_speed': 220.,
    'orbit_distance': 360., 'orbit_segment_angle': 25., 'orbit_radial_step': 60.,
    'engagement_hysteresis': 35., 'facing_assess_seconds': .18,
    'position_goal_update_distance': 40., 'reposition_minimum_seconds': .2,
    'guard_press_seconds': .8,
}
ROOT = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy'))
REPORT = {'status': 'starting', 'version': VERSION, 'apply_requested': APPLY,
          'asset': ASSET, 'scope': 'Owned config only; attacks, vendor sources and maps unchanged.'}

try:
    config = unreal.load_asset(ASSET)
    if not isinstance(config, unreal.SamuraiEnemyConfig):
        raise RuntimeError('Missing Boris config')
    previous = unreal.EditorAssetLibrary.get_metadata_tag(config, TAG)
    REPORT['previous_version'] = previous
    REPORT['before'] = {name: float(config.get_editor_property(name)) for name in FIELDS}
    if APPLY and previous != VERSION:
        if previous and previous not in PREVIOUS_VERSIONS:
            raise RuntimeError('Unknown previous migration version: ' + previous)
        stamp = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f')
        source = os.path.join(unreal.Paths.project_content_dir(), ASSET[len('/Game/'):]) + '.uasset'
        backup = os.path.join(ROOT, 'LocomotionBackups', stamp, 'DA_BorisEnemy.uasset')
        os.makedirs(os.path.dirname(backup), exist_ok=True)
        shutil.copy2(source, backup)
        REPORT['backup'] = backup
        for name, value in FIELDS.items():
            config.set_editor_property(name, value)
        unreal.EditorAssetLibrary.set_metadata_tag(config, TAG, VERSION)
        if not unreal.EditorAssetLibrary.save_loaded_asset(config, False):
            raise RuntimeError('Could not save Boris locomotion tuning')
        REPORT['applied'] = True
    else:
        REPORT['applied'] = False
        REPORT['reason'] = 'preserve subsequent tuning' if previous == VERSION else 'read-only audit'
    REPORT['after'] = {name: float(config.get_editor_property(name)) for name in FIELDS}
    REPORT['status'] = 'complete'
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    unreal.log_error(REPORT['error'])
finally:
    os.makedirs(ROOT, exist_ok=True)
    with open(os.path.join(ROOT, 'boris-locomotion-tuning.json'), 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
if REPORT['status'] != 'complete':
    raise RuntimeError(REPORT.get('error', 'Boris locomotion migration failed'))
