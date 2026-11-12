"""Audit/migrate Light1-3 to matching project-owned animation Root Motion clips.

The default invocation is read-only for Unreal assets. Pass the explicit command
line switch -SamuraiApplyBasicRootMotion to save the migration after closing the
interactive editor. Existing montage phase markers, hit windows, segment trims,
rates and blend settings are preserved; vendor assets are never modified.
"""
import json
import math
import os
import traceback
import unreal

CONFIG_PATH = '/Game/SamuraiCombat/DA_SamuraiCombatConfig'
VENDOR = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/'
DESTINATION = '/Game/SamuraiCombat/Animations/'
APPLY = '-samuraiapplybasicrootmotion' in unreal.SystemLibrary.get_command_line().lower().split()
OUTPUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexCombat',
                      'basic-root-motion-assets.json' if APPLY else 'basic-root-motion-audit.json')
REPORT = {'status': 'started', 'apply_requested': APPLY, 'actions': []}
MAPPINGS = [
    (unreal.SamuraiActionId.LIGHT1, 'Light1', 'GhostSamurai_APose_Attack01_1_ALL'),
    (unreal.SamuraiActionId.LIGHT2, 'Light2', 'GhostSamurai_APose_Attack01_2'),
    (unreal.SamuraiActionId.LIGHT3, 'Light3', 'GhostSamurai_APose_Attack01_3'),
]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def asset_path(asset):
    return asset.get_path_name().split('.')[0] if asset else None


def notify_snapshot(montage):
    """Capture authored gameplay intervals without recreating or changing them."""
    result = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        notify = event.get_editor_property('notify')
        state = event.get_editor_property('notify_state_class')
        row = {
            'name': str(event.get_editor_property('notify_name')),
            'trigger_time': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
            'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event)),
            'notify_class': notify.get_class().get_name() if notify else None,
            'state_class': state.get_class().get_name() if state else None,
        }
        if row['notify_class'] == 'SamuraiActionPhaseNotify':
            row['phase'] = str(notify.get_editor_property('phase'))
        if row['state_class'] == 'SamuraiHitWindowNotifyState':
            row['hit_group'] = str(state.get_editor_property('hit_group'))
            row['damage_multiplier'] = float(state.get_editor_property('damage_multiplier'))
        result.append(row)
    return result


def segment_values(segment):
    return {name: segment.get_editor_property(name) for name in
            ['start_pos', 'anim_start_time', 'anim_end_time', 'anim_play_rate', 'looping_count']}


def root_audit(clip, segment, markers):
    duration = float(clip.get_editor_property('sequence_length'))
    values = segment_values(segment)
    start = float(values['anim_start_time'])
    end = float(values['anim_end_time'])
    rate = float(values['anim_play_rate'])
    times = {duration * index / 60.0 for index in range(61)}
    times.update([start, end])
    for marker in markers:
        montage_time = marker['trigger_time']
        sample_time = start + (montage_time - values['start_pos']) * rate
        if 0.0 <= sample_time <= duration:
            times.add(sample_time)
    samples = []
    for time in sorted(times):
        pose = unreal.AnimationLibrary.get_bone_pose_for_time(clip, 'root', time, False)
        p, q = pose.translation, pose.rotation
        samples.append({'time': time, 'local_translation_cm': [p.x, p.y, p.z],
                        'rotation_xyzw': [q.x, q.y, q.z, q.w]})
    first = samples[0]['local_translation_cm']
    last = samples[-1]['local_translation_cm']
    delta = [b-a for a, b in zip(first, last)]
    path = sum(math.dist(a['local_translation_cm'], b['local_translation_cm'])
               for a, b in zip(samples, samples[1:]))
    return {'length_seconds': duration, 'net_local_translation_cm': delta,
            'net_actor_xy_cm_at_mesh_yaw_minus_90': [delta[1], -delta[0]],
            'net_planar_cm': math.hypot(delta[0], delta[1]),
            'sampled_path_length_cm': path, 'samples': samples}


try:
    config = unreal.load_asset(CONFIG_PATH)
    require(config is not None, 'Existing combat config is required')
    actions = list(config.get_editor_property('actions'))
    pending = []
    # Preflight all three actions before any asset is created or modified.
    for action_id, label, stem in MAPPINGS:
        matching = [item for item in actions if item.get_editor_property('id') == action_id]
        require(len(matching) == 1, 'Expected exactly one config action for '+label)
        action = matching[0]
        source_path = VENDOR+'Root/'+stem+'_Root'
        inplace_path = VENDOR+'Inplace/'+stem+'_Inplace'
        copy_path = DESTINATION+'A_'+label+'_Root'
        source = unreal.load_asset(source_path)
        montage = action.get_editor_property('montage')
        require(isinstance(source, unreal.AnimSequence), 'Missing matching root source: '+source_path)
        require(isinstance(montage, unreal.AnimMontage), 'Existing saved montage is required for '+label)
        tracks = list(montage.get_editor_property('slot_anim_tracks'))
        require(len(tracks) == 1 and str(tracks[0].get_editor_property('slot_name')) == 'FullBody',
                label+' requires its existing single FullBody track')
        anim_track = tracks[0].get_editor_property('anim_track')
        segments = list(anim_track.get_editor_property('anim_segments'))
        require(len(segments) == 1, label+' requires one corresponding attack segment')
        previous = segments[0].get_editor_property('anim_reference')
        require(asset_path(previous) in [inplace_path, source_path, copy_path],
                label+' segment was replaced with another animation; review the matching Root clip manually')
        require(source.get_editor_property('skeleton') == montage.get_editor_property('skeleton'),
                label+' source skeleton does not match the existing montage')
        source_length = float(source.get_editor_property('sequence_length'))
        previous_length = float(previous.get_editor_property('sequence_length'))
        require(abs(source_length-previous_length) <= .001,
                label+' Root/Inplace lengths differ; authored timeline mapping needs review')
        require(abs(float(source.get_editor_property('rate_scale'))-float(previous.get_editor_property('rate_scale'))) <= .0001,
                label+' source RateScale differs and would change authored timing')
        values = segment_values(segments[0])
        require(values['looping_count'] == 1 and values['anim_play_rate'] > 0,
                label+' looped or reversed segment needs a separate migration review')
        require(0 <= values['anim_start_time'] < values['anim_end_time'] <= source_length+.001,
                label+' existing source trim exceeds the Root clip length')
        snapshot = notify_snapshot(montage)
        require(any(item['notify_class'] == 'SamuraiActionPhaseNotify' for item in snapshot),
                label+' existing phase markers are missing')
        require(any(item['state_class'] == 'SamuraiHitWindowNotifyState' for item in snapshot),
                label+' existing hit windows are missing; migrate them before enabling Root Motion')
        root_clip = unreal.load_asset(copy_path) if unreal.EditorAssetLibrary.does_asset_exist(copy_path) else None
        if root_clip:
            require(isinstance(root_clip, unreal.AnimSequence)
                    and root_clip.get_editor_property('skeleton') == source.get_editor_property('skeleton')
                    and abs(float(root_clip.get_editor_property('sequence_length'))-source_length) <= .001
                    and abs(float(root_clip.get_editor_property('rate_scale'))-float(source.get_editor_property('rate_scale'))) <= .0001,
                    label+' existing project Root copy is incompatible; review it instead of overwriting')
        row = {'action': label, 'montage': montage.get_path_name(),
               'previous_clip': previous.get_path_name(), 'root_source': source_path,
               'project_root_clip': copy_path, 'root_copy_exists': root_clip is not None,
               'old_clip_length_seconds': previous_length,
               'montage_length_seconds': float(montage.get_editor_property('sequence_length')),
               'source_skeleton': source.get_editor_property('skeleton').get_path_name(),
               'segment': values, 'notifies_before': snapshot,
               'root_motion_required_before': bool(action.get_editor_property('require_animation_root_motion')),
               'root_trajectory': root_audit(root_clip or source, segments[0], snapshot)}
        REPORT['actions'].append(row)
        pending.append((action, montage, source_path, copy_path, row))
    if APPLY:
        unreal.EditorAssetLibrary.make_directory(DESTINATION.rstrip('/'))
        config.modify()
        for action, montage, source_path, copy_path, row in pending:
            root_clip = unreal.load_asset(copy_path) if unreal.EditorAssetLibrary.does_asset_exist(copy_path) else None
            if not root_clip:
                root_clip = unreal.EditorAssetLibrary.duplicate_asset(source_path, copy_path)
            require(root_clip is not None, 'Could not create '+copy_path)
            root_clip.modify()
            root_clip.set_editor_property('enable_root_motion', True)
            root_clip.set_editor_property('root_motion_root_lock', unreal.RootMotionRootLock.ANIM_FIRST_FRAME)
            root_clip.set_editor_property('force_root_lock', False)
            require(unreal.EditorAssetLibrary.save_loaded_asset(root_clip, False), 'Root clip save failed: '+copy_path)
            montage.modify()
            tracks = list(montage.get_editor_property('slot_anim_tracks'))
            anim_track = tracks[0].get_editor_property('anim_track')
            segments = list(anim_track.get_editor_property('anim_segments'))
            segments[0].set_editor_property('anim_reference', root_clip)
            anim_track.set_editor_property('anim_segments', segments)
            tracks[0].set_editor_property('anim_track', anim_track)
            montage.set_editor_property('slot_anim_tracks', tracks)
            require(notify_snapshot(montage) == row['notifies_before'],
                    'Authored phase/window event changed unexpectedly: '+montage.get_path_name())
            require(segment_values(segments[0]) == row['segment'], 'Existing segment timing changed unexpectedly')
            require(abs(float(montage.get_editor_property('sequence_length'))-row['montage_length_seconds']) <= .001,
                    'Existing montage length changed unexpectedly')
            action.modify()
            action.set_editor_property('animation', root_clip)
            action.set_editor_property('require_animation_root_motion', True)
            require(unreal.EditorAssetLibrary.save_loaded_asset(montage, False), 'Montage save failed')
            row['migrated'] = True
            row['existing_phase_and_hit_windows_preserved'] = True
        require(unreal.EditorAssetLibrary.save_loaded_asset(config, False), 'Combat config save failed')
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('SAMURAI_BASIC_ROOT_MOTION_'+('APPLY_OK' if APPLY else 'AUDIT_OK'))
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    raise
finally:
    os.makedirs(os.path.dirname(OUTPUT), exist_ok=True)
    with open(OUTPUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
