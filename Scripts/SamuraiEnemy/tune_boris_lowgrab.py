"""Explicit LowGrab lunge asset migration; vendor assets are never modified.

Writes require -SamuraiApplyEnemyAssets -SamuraiApplyBorisLowGrab. The additional
100cm is a designed animation-root trajectory, not a claim of original mocap
travel. The immutable baseline and separate output prevent repeated addition.
Original montage length, move order, all other pose tracks and notifies remain.
"""
import datetime
import json
import math
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborislowgrab' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris'
SOURCE = ROOT + '/RootMotion/AS_Boris_LowGrab_RM'
BASELINE = ROOT + '/RootMotion/AS_Boris_LowGrab_LungeBaseline'
TARGET = ROOT + '/RootMotion/AS_Boris_LowGrab_Lunge_RM'
PLAYER = '/Game/GhostSamurai_Bundle/GhostSamurai'
PLAYER_HIT = PLAYER + '/Katana/Apose/Hit/Inplace/GhostSamurai_APose_Hit_Up_Inplace'
AIR_SEQUENCE = ROOT + '/Reactions/AS_Player_Boris_LowGrabAir'
TAG = 'SamuraiBorisLowGrabLunge'
VERSION = 'forward_100cm_018_048_v1'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
BACKUPS = os.path.join(OUT, 'LowGrabBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'backups': [],
    'method': 'Explicitly designed +100cm smooth root.Y curve during montage .18-.48s, held through the end. Immutable baseline; no runtime actor offset.'}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def path(asset):
    return asset.get_path_name() if asset else None


def package(asset):
    return path(asset).split('.')[0]


def save(asset):
    require(package(asset).startswith(ROOT + '/'), 'Cannot save outside owned Boris assets')
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + path(asset))


def backup(asset):
    name = package(asset)
    require(name.startswith(ROOT + '/'), 'Backup must refer to an owned Boris asset')
    if name in REPORT['backups']:
        return
    src = os.path.join(unreal.Paths.project_content_dir(), name[len('/Game/'):]) + '.uasset'
    dst = os.path.join(BACKUPS, name[len(ROOT)+1:]) + '.uasset'
    require(os.path.isfile(src), 'Saved package required: ' + src)
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    shutil.copy2(src, dst)
    REPORT['backups'].append(name)


def segment(montage):
    tracks = list(montage.get_editor_property('slot_anim_tracks'))
    require(len(tracks) == 1 and str(tracks[0].get_editor_property('slot_name')) == 'FullBody', 'Expected one FullBody slot')
    parts = list(tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments'))
    require(len(parts) == 1, 'Existing root-motion move must have one segment')
    return parts[0]


def notifies(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        row = {'class': state.get_class().get_name() if state else str(event.get_editor_property('notify_name')),
            'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
            'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if isinstance(state, unreal.SamuraiEnemyHitWindow):
            offset = state.get_editor_property('socket_offset')
            row.update(group=str(state.get_editor_property('hit_group')), socket=str(state.get_editor_property('socket_name')),
                offset=[float(offset.x), float(offset.y), float(offset.z)], radius=float(state.get_editor_property('radius')),
                multiplier=float(state.get_editor_property('damage_multiplier')))
        rows.append(row)
    return rows


def root_xyz(sequence, seconds):
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(sequence, seconds, OPTIONS)
    value = unreal.AnimPoseExtensions.get_bone_pose(pose, 'root', unreal.AnimPoseSpaces.LOCAL).translation
    return [float(value.x), float(value.y), float(value.z)]


def audit_curve(baseline, target, montage_length, strict):
    length = float(target.get_editor_property('sequence_length'))
    count = int(unreal.AnimationLibrary.get_num_frames(target))
    rows = []
    for frame in range(count + 1):
        seconds = length * frame / count
        montage_time = montage_length * frame / count
        original, edited = root_xyz(baseline, seconds), root_xyz(target, seconds)
        alpha = max(0., min(1., (montage_time - .18) / .30))
        expected = 100. * alpha * alpha * (3. - 2. * alpha)
        delta = [edited[i] - original[i] for i in range(3)]
        if strict:
            require(abs(delta[0]) < .001 and abs(delta[2]) < .001 and abs(delta[1] - expected) < .015,
                    'Root curve differs from authored monotone 100cm lunge')
        rows.append({'sequence_time': seconds, 'montage_time': montage_time,
                     'baseline_mesh_cm': original, 'root_mesh_cm': edited, 'added_forward_cm': delta[1]})
    curve_names = lambda clip: [str(n) for n in unreal.AnimationLibrary.get_animation_curve_names(clip, unreal.RawCurveTrackTypes.RCT_FLOAT)]
    require(curve_names(baseline) == curve_names(target), 'Float curve names changed')
    require(bool(target.get_editor_property('enable_root_motion')), 'Lunge must use real animation root motion')
    return {'samples': rows, 'root_motion_enabled': bool(target.get_editor_property('enable_root_motion')),
            'force_root_lock': bool(target.get_editor_property('force_root_lock')),
            'curves': curve_names(target), 'length': length,
            'end_forward_cm': rows[-1]['root_mesh_cm'][1], 'added_end_forward_cm': rows[-1]['added_forward_cm']}


def create_knockdown_reactions():
    """Use the matching real launch -> supine landing -> get-up source chain."""
    source = unreal.load_asset(PLAYER_HIT)
    get_up = unreal.load_asset(PLAYER + '/Katana/Apose/Hit/Inplace/GhostSamurai_APose_Hit_Up_GetUP_Inplace')
    require(isinstance(source, unreal.AnimSequence) and isinstance(get_up, unreal.AnimSequence), 'Missing audited player reaction clips')
    if unreal.EditorAssetLibrary.does_asset_exist(AIR_SEQUENCE):
        air = unreal.load_asset(AIR_SEQUENCE)
        require(unreal.EditorAssetLibrary.get_metadata_tag(air, TAG) == VERSION + '_air', 'Unrecognized air output; refusing overwrite')
    else:
        unreal.EditorAssetLibrary.make_directory(ROOT + '/Reactions')
        air = unreal.EditorAssetLibrary.duplicate_asset(PLAYER_HIT, AIR_SEQUENCE)
        require(unreal.SamuraiEnemyAssetLibrary.prepare_low_grab_air_pose(source, air), 'Could not remove source flight trajectory from owned air pose')
        unreal.EditorAssetLibrary.set_metadata_tag(air, TAG, VERSION + '_air')
        save(air)
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('optional_skeletal_mesh', unreal.load_asset(PLAYER + '/Character/Mesh/SK_GhostSamurai'))
    options.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
    options.set_editor_property('should_retarget', False)
    options.set_editor_property('extract_root_motion', False)
    options.set_editor_property('incorporate_root_motion_into_pose', True)
    length = float(air.get_editor_property('sequence_length'))
    frame_count = int(unreal.AnimationLibrary.get_num_frames(air))
    samples = []
    for frame in range(frame_count + 1):
        seconds = length * frame / frame_count
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(air, seconds, options)
        pelvis = unreal.AnimPoseExtensions.get_bone_pose(pose, 'Pelvis', unreal.AnimPoseSpaces.LOCAL).translation
        samples.append({'time': seconds, 'pelvis': [float(pelvis.x), float(pelvis.y), float(pelvis.z)]})
    require(max(math.dist(s['pelvis'], samples[0]['pelvis']) for s in samples) < .002, 'Air copy still contains a body flight trajectory')
    REPORT['air_normalization'] = {'sequence': path(air), 'samples': samples, 'root_motion_enabled': bool(air.get_editor_property('enable_root_motion'))}
    require(not REPORT['air_normalization']['root_motion_enabled'], 'Actual CMC launch owns player translation')
    tools = unreal.AssetToolsHelpers.get_asset_tools()
    result = {}
    specs = [('air', air, 0., .60, .8, False, .04),
             ('land', source, .60, float(source.get_editor_property('sequence_length')), 1.5, False, .05),
             ('get_up', get_up, 0., float(get_up.get_editor_property('sequence_length')), 1., True, .08)]
    for label, clip, start, end, rate, auto_out, blend_in in specs:
        name = 'AM_Player_Boris_LowGrab' + {'air': 'Air', 'land': 'Land', 'get_up': 'GetUp'}[label]
        destination = ROOT + '/Montages/' + name
        if unreal.EditorAssetLibrary.does_asset_exist(destination):
            asset = unreal.load_asset(destination)
            require(unreal.EditorAssetLibrary.get_metadata_tag(asset, TAG) == VERSION + '_reaction', 'Unrecognized reaction montage; refusing overwrite')
        else:
            require(not clip.get_editor_property('enable_root_motion'), 'Reaction clips must not drive a second movement source')
            factory = unreal.AnimMontageFactory()
            factory.set_editor_property('source_animation', clip)
            factory.set_editor_property('target_skeleton', clip.get_editor_property('skeleton'))
            asset = tools.create_asset(name, ROOT + '/Montages', unreal.AnimMontage, factory)
            require(asset and unreal.SamuraiEnemyAssetLibrary.configure_montage(asset, [clip], [start], [end], [rate]), 'Reaction montage authoring failed: ' + name)
            asset.set_editor_property('enable_auto_blend_out', auto_out)
            asset.set_editor_property('blend_out_trigger_time', 0.)
            for prop, seconds in [('blend_in', blend_in), ('blend_out', .08)]:
                blend = asset.get_editor_property(prop)
                blend.set_editor_property('blend_time', seconds)
                asset.set_editor_property(prop, blend)
            unreal.EditorAssetLibrary.set_metadata_tag(asset, TAG, VERSION + '_reaction')
            save(asset)
        result[label] = asset
        REPORT.setdefault('reaction_montages', []).append({'stage': label, 'montage': path(asset),
            'source': path(clip), 'source_start': start, 'source_end': end, 'segment_rate': rate,
            'length': float(asset.get_editor_property('sequence_length')), 'auto_blend_out': bool(asset.get_editor_property('enable_auto_blend_out'))})
    return result


try:
    config = unreal.load_asset(ROOT + '/DA_BorisEnemy')
    low = unreal.load_asset(ROOT + '/DA_Boris_LowGrab')
    leap = unreal.load_asset(ROOT + '/DA_Boris_LeapSlam')
    original = unreal.load_asset(SOURCE)
    require(config and low and leap and isinstance(original, unreal.AnimSequence), 'Existing five-move root-motion assets required')
    montage = low.get_editor_property('montage')
    order = [path(m) for m in config.get_editor_property('moves')]
    before_notify = notifies(montage)
    duration = float(montage.get_editor_property('sequence_length'))
    current = segment(montage)
    current_clip = current.get_editor_property('anim_reference')
    already = (unreal.EditorAssetLibrary.get_metadata_tag(low, TAG) == VERSION
        and unreal.EditorAssetLibrary.get_metadata_tag(montage, TAG) == VERSION and package(current_clip) == TARGET)
    require(already or package(current_clip) in [SOURCE, TARGET], 'LowGrab source was hand-replaced; migration cannot infer a baseline')
    require(abs(float(current.get_editor_property('anim_start_time'))) < .00001, 'Expected entire sequence from frame zero')
    REPORT.update(already_applied=already, montage=path(montage), source=SOURCE,
                  notifies_before=before_notify, original_duration=duration, move_order_before=order)
    mesh = unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Meshes/Boris')
    OPTIONS = unreal.AnimPoseEvaluationOptions()
    OPTIONS.set_editor_property('optional_skeletal_mesh', mesh)
    OPTIONS.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
    OPTIONS.set_editor_property('should_retarget', False)
    OPTIONS.set_editor_property('extract_root_motion', False)
    OPTIONS.set_editor_property('incorporate_root_motion_into_pose', True)
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS, 'Native authoring also requires -SamuraiApplyEnemyAssets')
        for asset in [low, leap, montage, original]:
            backup(asset)
        if not already:
            # The immutable baseline is always copied from the original owned RM
            # clip, never from the current (possibly already migrated) montage.
            if unreal.EditorAssetLibrary.does_asset_exist(BASELINE):
                baseline = unreal.load_asset(BASELINE)
                require(unreal.EditorAssetLibrary.get_metadata_tag(baseline, TAG) == VERSION + '_baseline', 'Unrecognized baseline; refusing overwrite')
            else:
                baseline = unreal.EditorAssetLibrary.duplicate_asset(SOURCE, BASELINE)
                require(isinstance(baseline, unreal.AnimSequence), 'Could not duplicate immutable baseline')
                unreal.EditorAssetLibrary.set_metadata_tag(baseline, TAG, VERSION + '_baseline')
                save(baseline)
            if unreal.EditorAssetLibrary.does_asset_exist(TARGET):
                target = unreal.load_asset(TARGET)
                require(unreal.EditorAssetLibrary.get_metadata_tag(target, TAG) == VERSION, 'Unrecognized output; refusing overwrite')
            else:
                target = unreal.EditorAssetLibrary.duplicate_asset(BASELINE, TARGET)
                require(isinstance(target, unreal.AnimSequence), 'Could not create lunge output')
                sequence_length = float(baseline.get_editor_property('sequence_length'))
                rate = sequence_length / duration
                require(unreal.SamuraiEnemyAssetLibrary.apply_low_grab_root_translation_curve(
                    baseline, target, [0., .18 * rate, .48 * rate, sequence_length], [0., 0., 100., 100.]),
                    'Native root-only authoring failed')
                REPORT['curve_audit'] = audit_curve(baseline, target, duration, True)
                unreal.EditorAssetLibrary.set_metadata_tag(target, TAG, VERSION)
                save(target)
            length = float(target.get_editor_property('sequence_length'))
            require(unreal.SamuraiEnemyAssetLibrary.configure_montage(montage, [target], [0.], [length], [length / duration]),
                    'Could not link the new root sequence')
            require(abs(float(montage.get_editor_property('sequence_length')) - duration) < .00002, 'Montage timing changed')
            require(notifies(montage) == before_notify, 'Notify positions or strike geometry changed')
            montage.set_editor_property('blend_out_trigger_time', 0.)
            for prop, value in [('min_range', 225.), ('max_range', 265.), ('preferred_range', 250.)]:
                low.set_editor_property(prop, value)
            require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(low), 'Root selection diagnostics could not be measured')
            reactions = create_knockdown_reactions()
            impact = {'knocks_player_down': True, 'knockdown_air_montage': reactions['air'],
                'knockdown_land_montage': reactions['land'], 'knockdown_get_up_montage': reactions['get_up'],
                'knockdown_horizontal_speed': 350., 'knockdown_vertical_speed': 620.,
                'knockdown_ground_hold_seconds': .25, 'knockdown_get_up_play_rate': 1.25,
                'block_recoil_distance': 200., 'block_recoil_seconds': .35}
            for prop, value in impact.items():
                low.set_editor_property(prop, value)
            REPORT['applied_impact_fields'] = {p: path(v) if isinstance(v, unreal.Object) else v for p, v in impact.items()}
            unreal.EditorAssetLibrary.set_metadata_tag(montage, TAG, VERSION)
            save(montage)
            unreal.EditorAssetLibrary.set_metadata_tag(low, TAG, VERSION)
            save(low)
        if unreal.EditorAssetLibrary.get_metadata_tag(leap, TAG) != VERSION:
            leap.set_editor_property('signature_move', True)
            leap.set_editor_property('max_ready_move_skips', 2)
            unreal.EditorAssetLibrary.set_metadata_tag(leap, TAG, VERSION)
            save(leap)
    if already or APPLY:
        baseline, target = unreal.load_asset(BASELINE), unreal.load_asset(TARGET)
        REPORT['curve_audit'] = audit_curve(baseline, target, duration, not already)
    REPORT['ranges_after'] = {p: float(low.get_editor_property(p)) for p in ['min_range', 'max_range', 'preferred_range']}
    REPORT['root_metadata_after'] = {p: float(low.get_editor_property(p)) for p in ['root_motion_min_forward', 'root_motion_max_forward', 'root_motion_end_forward', 'root_motion_forward_at_first_hit']}
    REPORT['notifies_after'] = notifies(montage)
    require(REPORT['notifies_after'] == before_notify, 'Notify data changed')
    REPORT['move_order_after'] = [path(m) for m in config.get_editor_property('moves')]
    require(REPORT['move_order_after'] == order, 'Move order changed')
    REPORT['backup_directory'] = os.path.abspath(BACKUPS) if REPORT['backups'] else None
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    unreal.log('BORIS_LOWGRAB_MIGRATION_' + REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'boris-lowgrab-assets.json'), 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
