"""Apply the explicitly requested Boris aggression preset without replacing hand edits.

Audit by default. Mutation needs both -SamuraiApplyBorisAggression and the existing
native montage-authoring permission -SamuraiApplyEnemyAssets. Only stock numeric
values and recognized stock montage tails are migrated. Hit/parry notifies and
anticipation segments retain their exact montage positions. Existing custom values
are reported and preserved. Original packages are backed up before the first edit.
"""
import datetime
import json
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborisaggression' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris/'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
OUT = os.path.join(DIRECTORY, 'boris-aggression.json')
BACKUP = os.path.join(DIRECTORY, 'AggressionBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'changes': [], 'montages': [], 'backups': []}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def near(a, b):
    return abs(float(a) - float(b)) < .0002


def load(name, cls):
    asset = unreal.load_asset(ROOT + name)
    require(isinstance(asset, cls), 'Missing/incompatible owned asset: ' + ROOT + name)
    return asset


def backup(asset):
    path = asset.get_path_name().split('.')[0]
    require(path.startswith(ROOT), 'Migration is restricted to Boris owned assets')
    if path in REPORT['backups']:
        return
    source = os.path.join(unreal.Paths.project_content_dir(), path[len('/Game/'):]) + '.uasset'
    target = os.path.join(BACKUP, path[len(ROOT):]) + '.uasset'
    require(os.path.isfile(source), 'Expected saved source package: ' + source)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copy2(source, target)
    REPORT['backups'].append(path)


def notifies(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        rows.append({'class': state.get_class().get_name() if state else '',
                     'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
                     'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))})
    return rows


def segment_values(montage):
    tracks = list(montage.get_editor_property('slot_anim_tracks'))
    if len(tracks) != 1 or str(tracks[0].get_editor_property('slot_name')) != 'FullBody':
        return []
    return [{'clip': s.get_editor_property('anim_reference'),
             'start': float(s.get_editor_property('anim_start_time')),
             'end': float(s.get_editor_property('anim_end_time')),
             'rate': float(s.get_editor_property('anim_play_rate'))}
            for s in tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments')]


def plan_tail(montage, expected, final_end):
    segments = segment_values(montage)
    before = notifies(montage)
    row = {'asset': montage.get_path_name(), 'length_before': float(montage.get_editor_property('sequence_length')),
           'notifies_before': before, 'status': 'preserved_custom_segments'}
    REPORT['montages'].append(row)
    if len(segments) != len(expected):
        return None
    for index, (segment, (name, start, end, rate)) in enumerate(zip(segments, expected)):
        if not segment['clip'] or segment['clip'].get_name() != name or not near(segment['start'], start) or not near(segment['rate'], rate):
            return None
        stock_end = float(segment['clip'].get_editor_property('sequence_length')) if end is None else end
        if not near(segment['end'], stock_end) and not (index == len(segments) - 1 and near(segment['end'], final_end)):
            return None
    if near(segments[-1]['end'], final_end):
        row['status'] = 'already_applied'
        return None
    proposed = [dict(s) for s in segments]
    proposed[-1]['end'] = final_end
    length = sum((s['end'] - s['start']) / s['rate'] for s in proposed)
    blend = float(montage.get_editor_property('blend_out').get_editor_property('blend_time'))
    # Protect even user-authored extra notify states from an early natural blend.
    if any(n['start'] + n['duration'] > length - blend - .005 for n in before):
        row['status'] = 'preserved_custom_late_notify'
        return None
    row.update(status='planned', length_after=length,
               source_tail_before=segments[-1]['end'], source_tail_after=final_end)
    return montage, proposed, before, row


def plan_values(asset, definitions):
    operations = []
    for name, stock, desired in definitions:
        value = asset.get_editor_property(name)
        status = 'already_applied' if near(value, desired) else ('planned' if any(near(value, v) for v in stock) else 'preserved_custom_value')
        row = {'asset': asset.get_path_name(), 'property': name, 'before': value, 'after': desired, 'status': status}
        REPORT['changes'].append(row)
        if status == 'planned':
            operations.append((asset, name, desired, row))
    return operations


try:
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS,
                'Native montage edits also require -SamuraiApplyEnemyAssets; no edits were made')
    config = load('DA_BorisEnemy', unreal.SamuraiEnemyConfig)
    specs = [
        ('DA_Boris_Probe', 'AM_Boris_Probe', 1.15, 1.6, .8, 3., 3.,
         [('Primary_A', 0., .12, .24), ('Primary_A', .12, None, 1.)], .56),
        ('DA_Boris_DoubleClaw', 'AM_Boris_DoubleClaw', 1.20, 4., 1.6, 1.5, 3.,
         [('Primary_A', 0., .12, .24), ('Primary_A', .12, .55, 1.),
          ('Primary_B', 0., .10, .30), ('Primary_B', .10, None, 1.)], .50),
        ('DA_Boris_HeavyClaw', 'AM_Boris_HeavyClaw', 1.10, 5., 4.5, 1., .55,
         [('Primary_C', 0., .10, .14), ('Primary_C', .10, .30, 1.), ('Primary_C', .30, None, .65)], .52)]
    values = plan_values(config, [('alert_seconds', [.65], .25), ('observe_seconds', [.65], .12),
                                  ('between_attacks', [.65, .7], .08), ('orbit_distance', [150.], 150.),
                                  ('tap_parry_recovery_seconds', [.22], .22), ('tap_parry_knockback_distance', [48.], 48.),
                                  ('tap_parry_knockback_duration', [.14], .14)])
    tails = []
    for move_name, montage_name, rate, old_cd, cooldown, old_weight, weight, expected, end in specs:
        move = load(move_name, unreal.SamuraiEnemyMove)
        montage = load('Montages/' + montage_name, unreal.AnimMontage)
        require(move.get_editor_property('montage') == montage, 'Move references a custom montage; refusing migration: ' + move_name)
        values += plan_values(move, [('play_rate', [1.], rate), ('cooldown', [old_cd], cooldown), ('weight', [old_weight], weight)])
        tail = plan_tail(montage, expected, end)
        if tail:
            tails.append(tail)
    # All paths, values and notify bounds are checked before changing any package.
    if APPLY:
        dirty = {}
        for asset, name, value, row in values:
            backup(asset)
            asset.set_editor_property(name, value)
            row['status'] = 'applied'
            dirty[asset.get_path_name()] = asset
        for montage, proposed, before, row in tails:
            backup(montage)
            require(unreal.SamuraiEnemyAssetLibrary.configure_montage(montage,
                    [s['clip'] for s in proposed], [s['start'] for s in proposed],
                    [s['end'] for s in proposed], [s['rate'] for s in proposed]), 'Native tail edit failed')
            after = notifies(montage)
            require(len(before) == len(after) and all(a['class'] == b['class'] and near(a['start'], b['start'])
                    and near(a['duration'], b['duration']) for a, b in zip(before, after)), 'Notify times changed unexpectedly')
            row.update(status='applied', notifies_after=after)
            dirty[montage.get_path_name()] = montage
        for asset in dirty.values():
            require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Failed to save ' + asset.get_path_name())
        REPORT['backup_directory'] = os.path.abspath(BACKUP) if REPORT['backups'] else None
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_BORIS_AGGRESSION_' + REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(DIRECTORY, exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
