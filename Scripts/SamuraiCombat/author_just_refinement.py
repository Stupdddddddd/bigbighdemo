"""Migrate high-energy stop durations and Boris's one armor-breaking move.

Run in the compiled destination project with -SamuraiApplyJustRefinement.
Without that flag, inspect only. Existing medium-tier tuning, move timelines,
vendor animations and the reference project are never changed by this script.
"""
from datetime import datetime, timezone
import hashlib
import json
import math
from pathlib import Path
import shutil
import traceback
import unreal

VERSION = 'sg_full_stop_ground_slam_armor_v1'
TAG = 'SamuraiJustRefinement'
APPLY = '-samuraiapplyjustrefinement' in unreal.SystemLibrary.get_command_line().lower().split()
PROJECT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())).resolve()
CONTENT = PROJECT / 'Content'
OUT = PROJECT / 'Saved/CodexCombat'
BACKUPS = OUT / 'JustRefinementBackups' / datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%S%fZ')
ENERGY = '/Game/SamuraiCombat/Energy/DA_SamuraiEnergy'
BORIS = '/Game/SamuraiEnemy/Boris'
# Matches the existing roster in tune_boris_balance.py and author_tap_knockback.py.
NAMES = ('Probe', 'DoubleClaw', 'MarchingFlurry', 'HeavyClaw', 'LowGrab', 'Pounce', 'LeapSlam')
VALUES = {'high_first_hit_stop_seconds': .20, 'high_ordinary_hit_stop_seconds': .15,
          'high_just_hit_stop_seconds': .25, 'high_finisher_hit_stop_seconds': .38}
MEDIUM = ('just_hit_pause_seconds', 'just_hit_pause_rate', 'just_light_hit_gain_multiplier')
LIB = unreal.EditorAssetLibrary
REPORT = {'status': 'started', 'version': VERSION, 'apply_requested': APPLY,
          'backups': [], 'changed': [], 'moves': []}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def package_path(obj):
    return obj.get_path_name().split('.')[0] if obj else None


def owned_file(package):
    require(package == ENERGY or package in {BORIS + '/DA_Boris_' + name for name in NAMES},
            'Refusing unrelated asset write: ' + str(package))
    result = (CONTENT / (package.removeprefix('/Game/') + '.uasset')).resolve()
    require(result.is_relative_to(CONTENT), 'Package escapes destination Content')
    return result


def backup(obj):
    source = owned_file(package_path(obj))
    require(source.is_file(), 'Expected existing package before backup: ' + str(source))
    for suffix in ('.uasset', '.uexp', '.ubulk'):
        file = source.with_suffix(suffix)
        if file.is_file():
            target = BACKUPS / file.relative_to(CONTENT)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(file, target)
            digest = hashlib.sha256(file.read_bytes()).hexdigest()
            require(hashlib.sha256(target.read_bytes()).hexdigest() == digest, 'Backup hash mismatch')
            REPORT['backups'].append({'file': str(target), 'source_sha256': digest})


def migrate(obj, values):
    needs_migration = LIB.get_metadata_tag(obj, TAG) != VERSION
    if not APPLY:
        return 'would_migrate' if needs_migration else 'already_versioned'
    if not needs_migration:
        # Re-running an old migration must not silently overwrite later tuning.
        return 'already_versioned'
    backup(obj)
    obj.modify()
    for key, value in values.items():
        obj.set_editor_property(key, value)
    LIB.set_metadata_tag(obj, TAG, VERSION)
    require(LIB.save_loaded_asset(obj, only_if_is_dirty=False), 'Save failed: ' + package_path(obj))
    REPORT['changed'].append(package_path(obj))
    return 'migrated'


def main():
    require((PROJECT / 'bigbighdemo.uproject').is_file(), 'Run in bigbighdemo only')
    energy = unreal.load_asset(ENERGY)
    require(isinstance(energy, unreal.SamuraiEnergyConfig), 'Missing compiled energy asset/type')
    medium_before = {key: float(energy.get_editor_property(key)) for key in MEDIUM}
    # Read every reflected field before any write, so stale DLLs fail safely.
    energy_before = {key: float(energy.get_editor_property(key)) for key in VALUES}
    moves = {}
    for name in NAMES:
        move = unreal.load_asset(BORIS + '/DA_Boris_' + name)
        require(isinstance(move, unreal.SamuraiEnemyMove), 'Missing compiled enemy move: ' + name)
        bool(move.get_editor_property('breaks_high_energy_armor'))
        moves[name] = move
    slam_montage = moves['LeapSlam'].get_editor_property('montage')
    require(package_path(slam_montage) == BORIS + '/Montages/AM_Boris_UltimateSlam',
            'LeapSlam no longer uses the authored Ultimate_LSA ground slam; inspect before migration')
    clips = [package_path(segment.get_editor_property('anim_reference'))
             for slot in slam_montage.get_editor_property('slot_anim_tracks')
             for segment in slot.get_editor_property('anim_track').get_editor_property('anim_segments')]
    require(BORIS + '/RootMotion/AS_Boris_Ultimate_RM' in clips,
            'Ultimate ground-slam montage no longer references its owned root-motion clip')
    REPORT['slam_source'] = {'montage': package_path(slam_montage), 'clips': clips,
                            'vendor_origin': '/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Ultimate_LSA'}

    action = migrate(energy, VALUES)
    after = {key: float(energy.get_editor_property(key)) for key in VALUES}
    medium_after = {key: float(energy.get_editor_property(key)) for key in MEDIUM}
    require(medium_before == medium_after, 'Medium-tier values changed unexpectedly')
    require(all(math.isfinite(value) and 0. <= value <= .5 for value in after.values()),
            'High-energy stop duration is outside its supported range')
    REPORT['energy'] = {'path': ENERGY, 'action': action, 'before': energy_before,
                        'after': after, 'reference_defaults': VALUES,
                        'medium_preserved': medium_after, 'medium_unchanged': True}
    if action == 'migrated':
        require(all(abs(after[key] - value) < .00001 for key, value in VALUES.items()), 'Energy post-read mismatch')
    for name, move in moves.items():
        expected = name == 'LeapSlam'
        before = bool(move.get_editor_property('breaks_high_energy_armor'))
        action = migrate(move, {'breaks_high_energy_armor': expected})
        actual = bool(move.get_editor_property('breaks_high_energy_armor'))
        REPORT['moves'].append({'path': package_path(move), 'action': action,
                                'before': before, 'breaks_high_energy_armor': actual, 'expected': expected})
        if APPLY:
            require(actual == expected, 'Armor exception was customized or did not save: ' + name)
    if APPLY:
        require(sum(row['breaks_high_energy_armor'] for row in REPORT['moves']) == 1,
                'Exactly the existing Ultimate ground slam must break high-energy armor')
        for obj in (energy, *moves.values()):
            require(LIB.get_metadata_tag(obj, TAG) == VERSION, 'Version metadata post-read mismatch')
    REPORT['status'] = 'passed' if APPLY else 'inspected'


try:
    main()
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    unreal.log_error(REPORT['error'])
    raise
finally:
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / 'just-refinement-assets.json').write_text(json.dumps(REPORT, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('Just refinement assets: ' + str(OUT / 'just-refinement-assets.json'))
