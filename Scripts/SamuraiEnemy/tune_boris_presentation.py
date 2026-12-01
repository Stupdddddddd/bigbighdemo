"""Versioned Boris presentation migration; no vendor animation is modified.

Writes require -SamuraiApplyEnemyAssets -SamuraiApplyBorisPresentation. A new
Pounce uses the full RMB source, a longer naturally animated airborne interval,
and an explicitly authored horizontal root curve on an immutable owned copy.
All timing below is montage time; 120 Hz resampling compensates segment rate.
Source-pose audits screen geometry; they do not claim a real gameplay contact.
"""
import datetime
import hashlib
import json
import math
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborispresentation' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris'
VENDOR = '/Game/ParagonBoris/Characters/Heroes/Boris'
TAG = 'SamuraiBorisPresentation'
VERSION = 'full_heavy_leap_pounce_450_impact_orbit_v1'
PRESENTATION_READY = True
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
BACKUP = os.path.join(OUT, 'PresentationBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'version': VERSION,
          'assets': [], 'backups': [], 'notify_time_tolerance_seconds': .000001,
          'scope': 'Owned animation authoring and raw-pose geometry; gameplay must be validated separately.'}
POUNCE_PARTS = [(0., .08, .20), (.08, .30, .40), (.30, None, 1.)]
POUNCE_HIT = (.99, 1.15)
POUNCE_PRECISION = (.985, 1.08)
POUNCE_CURVE_TIMES = [0., .40, .99, 1.10]
POUNCE_CURVE_CM = [0., 0., 400., 450.]
FULL_MOVES = {
    'HeavyClaw': ('Primary_C', [(0., .10, .14), (.10, .30, 1.), (.30, .52, .65), (.52, None, 1.)], '右爪下砸'),
    'LeapSlam': ('RMB', [(0., .08, .25), (.08, None, 1.)], '跃起落劈')}
IMPACT_FIELDS = {'Probe': (.045, .18, .85), 'DoubleClaw': (.055, .14, 1.),
    'HeavyClaw': (.10, .10, 1.5), 'LeapSlam': (.11, .10, 1.8), 'Pounce': (.10, .10, 1.65)}
ORBIT_FIELDS = {'orbit_minimum_seconds': .8, 'strafe_seconds_min': 1.4,
                'strafe_seconds_max': 2.2, 'orbit_distance': 320., 'orbit_segment_angle': 35.}
MOVE_PROTECTED = ['damage', 'play_rate', 'min_range', 'max_range', 'preferred_range', 'weight', 'cooldown',
    'tracking_end_time', 'post_attack_recovery_seconds', 'block_recoil_distance', 'block_recoil_seconds',
    'impact_reaction_seconds', 'impact_knockback_distance', 'impact_knockback_seconds', 'knocks_player_down',
    'knockdown_horizontal_speed', 'knockdown_vertical_speed', 'knockdown_ground_hold_seconds', 'knockdown_get_up_play_rate',
    'signature_move', 'max_ready_move_skips', 'prefer_orbit_after_finish', 'follow_up_weight_multiplier',
    'scale_root_motion_to_target', 'root_motion_target_stand_off', 'root_motion_scale_min', 'root_motion_scale_max']
TOOLS = unreal.AssetToolsHelpers.get_asset_tools()
OPTIONS = None


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def path(asset):
    return asset.get_path_name() if asset else None


def package(asset):
    return path(asset).split('.')[0]


def load(name, cls=None):
    asset = unreal.load_asset(name)
    require(asset is not None and (cls is None or isinstance(asset, cls)), 'Missing or incompatible asset: ' + name)
    return asset


def save(asset, version=VERSION):
    require(package(asset).startswith(ROOT + '/'), 'Writes are restricted to owned Boris packages')
    unreal.EditorAssetLibrary.set_metadata_tag(asset, TAG, version)
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Could not save: ' + path(asset))


def existing(name, version=VERSION):
    if not unreal.EditorAssetLibrary.does_asset_exist(name):
        return None
    asset = load(name)
    require(unreal.EditorAssetLibrary.get_metadata_tag(asset, TAG) == version,
            'Unrecognized existing output; refusing to overwrite: ' + name)
    return asset


def backup(asset):
    name = package(asset)
    require(name.startswith(ROOT + '/'), 'Backup outside owned Boris packages')
    if name in REPORT['backups']:
        return
    source = os.path.join(unreal.Paths.project_content_dir(), name[len('/Game/'):]) + '.uasset'
    target = os.path.join(BACKUP, name[len(ROOT)+1:]) + '.uasset'
    require(os.path.isfile(source), 'Existing saved asset required before migration: ' + source)
    os.makedirs(os.path.dirname(target), exist_ok=True)
    shutil.copy2(source, target)
    REPORT['backups'].append(name)


def file_hash(name):
    filename = os.path.join(unreal.Paths.project_content_dir(), name[len('/Game/'):]) + '.uasset'
    with open(filename, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def notifies(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        row = {'class': state.get_class().get_name() if state else str(event.get_editor_property('notify_name')),
            'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
            'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if isinstance(state, unreal.SamuraiEnemyHitWindow):
            row.update(group=str(state.get_editor_property('hit_group')), socket=str(state.get_editor_property('socket_name')),
                offset=xyz(state.get_editor_property('socket_offset')), radius=float(state.get_editor_property('radius')),
                multiplier=float(state.get_editor_property('damage_multiplier')))
        if state and state.get_class().get_name() == 'AnimNotifyState_Trail':
            row.update(template=path(state.get_editor_property('ps_template')),
                first_socket=str(state.get_editor_property('first_socket_name')),
                second_socket=str(state.get_editor_property('second_socket_name')))
        rows.append(row)
    return sorted(rows, key=lambda r: (r['start'], r['class'], r.get('socket', '')))


def montage_snapshot(montage):
    tracks = list(montage.get_editor_property('slot_anim_tracks'))
    return {'path': path(montage), 'length': float(montage.get_editor_property('sequence_length')),
        'segments': [{'source': path(s.get_editor_property('anim_reference')),
            **{p: float(s.get_editor_property(p)) for p in ['start_pos', 'anim_start_time', 'anim_end_time', 'anim_play_rate']}}
            for tr in tracks for s in tr.get_editor_property('anim_track').get_editor_property('anim_segments')],
        'notifies': notifies(montage), 'blend_out_trigger_time': float(montage.get_editor_property('blend_out_trigger_time'))}


def same_notifies(before, after):
    # UE reconstructs duration as EndLink.GetTime()-GetTime(). The measured
    # Leap relink differs by one float ULP (2.98e-8 s). Only timeline numbers
    # receive a 1-microsecond serialization tolerance; geometry/identity stay exact.
    if len(before) != len(after):
        return False
    for a, b in zip(before, after):
        if a.keys() != b.keys():
            return False
        for key in a:
            if key in ('start', 'duration'):
                if abs(a[key]-b[key]) > .000001:
                    return False
            elif a[key] != b[key]:
                return False
    return True


def protected_move(move):
    result = {p: move.get_editor_property(p) for p in MOVE_PROTECTED}
    result['role'] = str(move.get_editor_property('role'))
    result['follow_up_moves'] = [path(m) for m in move.get_editor_property('follow_up_moves')]
    for p in ['impact_reaction_montage', 'knockdown_air_montage', 'knockdown_land_montage', 'knockdown_get_up_montage']:
        result[p] = path(move.get_editor_property(p))
    return result


def source_time_for_montage(t, parts):
    cursor = 0.
    for start, end, rate in parts:
        seconds = (end-start)/rate
        if t <= cursor+seconds+.000001:
            return min(end, start+max(0., t-cursor)*rate)
        cursor += seconds
    return parts[-1][1]


def audit_complete_source(sequence, source, parts, duration):
    length = float(sequence.get_editor_property('sequence_length'))
    ratio = length/duration
    source_length = float(source.get_editor_property('sequence_length'))
    count = int(unreal.AnimationLibrary.get_num_frames(sequence))
    errors, roots = [], []
    for i in range(count+1):
        t = duration*i/count
        original_time = source_time_for_montage(t, parts)
        original, baked = pose(source, original_time), pose(sequence, length*i/count)
        root = xyz(bone(baked, 'root', True).translation)
        roots.append(root)
        if t >= .08+.0001:  # The explicitly authored initial neutral blend is intentional.
            for name in ['pelvis', 'head', 'hand_l', 'hand_r', 'foot_l', 'foot_r']:
                errors.append((bone(original, name).translation-bone(baked, name).translation).length())
    require(abs(source_time_for_montage(duration, parts)-source_length) < .00002, 'Full source endpoint was not reached')
    require(max(errors) < .08, 'Full-source root bake altered authored body poses')
    require(max(abs(v[2]) for v in roots) < .001, 'Full-source root bake added vertical root travel')
    return {'source': path(source), 'source_end': source_time_for_montage(duration, parts), 'source_length': source_length,
        'sequence': path(sequence), 'sequence_length': length, 'montage_length': duration, 'segment_rate': ratio,
        'maximum_source_pose_error_cm': max(errors), 'root_first': roots[0], 'root_last': roots[-1],
        'full_source_endpoint_preserved': True}


def restore_complete_move(name):
    move = load(ROOT+'/DA_Boris_'+name, unreal.SamuraiEnemyMove)
    old = move.get_editor_property('montage')
    old_state = montage_snapshot(old)
    before = protected_move(move)
    clip_name, raw_parts, label = FULL_MOVES[name]
    clip = load(VENDOR+'/Animations/'+clip_name, unreal.AnimSequence)
    clip_length = float(clip.get_editor_property('sequence_length'))
    parts = [(start, clip_length if end is None else end, rate) for start, end, rate in raw_parts]
    duration = sum((end-start)/rate for start, end, rate in parts)
    already = unreal.EditorAssetLibrary.get_metadata_tag(move, TAG+'FullSource') == VERSION
    source = make_montage('AM_Boris_'+name+'_Full_Source', [clip]*len(parts),
        [p[0] for p in parts], [p[1] for p in parts], [p[2] for p in parts], True)
    sequence_path = ROOT+'/RootMotion/AS_Boris_'+name+'_Full_RM'
    sequence = existing(sequence_path)
    if sequence is None:
        sequence = unreal.EditorAssetLibrary.duplicate_asset(package(clip), sequence_path)
        require(sequence and unreal.SamuraiEnemyAssetLibrary.bake_montage_root_motion(source, sequence,
            load(VENDOR+'/Animations/Idle', unreal.AnimSequence)), 'Full-source bake failed: '+name)
        save(sequence)
    montage_path = ROOT+'/Montages/AM_Boris_'+name+'_Full'
    montage = existing(montage_path)
    if montage is None:
        # Duplicate the actual current montage, preserving every designer notify,
        # its properties and track placement. Only its source timeline changes.
        montage = unreal.EditorAssetLibrary.duplicate_asset(package(old), montage_path)
        sequence_length = float(sequence.get_editor_property('sequence_length'))
        require(montage and unreal.SamuraiEnemyAssetLibrary.configure_montage(montage,
            [sequence], [0.], [sequence_length], [sequence_length/duration]), 'Full montage relink failed: '+name)
        montage.set_editor_property('blend_out_trigger_time', 0.)
        REPORT.setdefault('notify_relink_audits', []).append({'move': name,
            'before': old_state['notifies'], 'after': notifies(montage)})
        require(same_notifies(old_state['notifies'], notifies(montage)), 'Full montage changed hit/parry windows: '+name)
        save(montage)
    if not already:
        require(package(old) == ROOT+'/Montages/AM_Boris_'+name, 'Custom move montage; refusing replacement: '+name)
        backup(move)
        backup(old)
        move.set_editor_property('montage', montage)
        move.set_editor_property('display_name', label)
        previous_notes = str(move.get_editor_property('design_notes'))
        move.set_editor_property('design_notes', previous_notes+'\n完整源收身：'+clip_name+' 0–'+str(round(clip_length,6))+'秒；保留原起手分段、命中和弹反轨，完整收招后才释放。')
        require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(move), 'Could not measure restored full move: '+name)
        unreal.EditorAssetLibrary.set_metadata_tag(move, TAG+'FullSource', VERSION)
        save(move)
    require(protected_move(move) == before, 'Full-source repair changed protected combat tuning: '+name)
    require(same_notifies(old_state['notifies'], notifies(move.get_editor_property('montage'))), 'Move notify data changed: '+name)
    row = {'move': path(move), 'already_applied': already, 'before': old_state,
        'after': montage_snapshot(move.get_editor_property('montage')), 'protected_before': before,
        'protected_after': protected_move(move), 'full_source_audit': audit_complete_source(sequence, clip, parts, duration)}
    REPORT.setdefault('restored_full_moves', []).append(row)


def make_montage(name, clips, starts, ends, rates, source=False):
    destination = ROOT + '/Montages/' + name
    asset = existing(destination, VERSION + '_source' if source else VERSION)
    if asset:
        return asset
    factory = unreal.AnimMontageFactory()
    factory.set_editor_property('source_animation', clips[0])
    factory.set_editor_property('target_skeleton', clips[0].get_editor_property('skeleton'))
    asset = TOOLS.create_asset(name, ROOT + '/Montages', unreal.AnimMontage, factory)
    require(asset is not None, 'Could not create montage: ' + name)
    require(unreal.SamuraiEnemyAssetLibrary.configure_montage(asset, clips, starts, ends, rates), 'Could not configure: ' + name)
    asset.set_editor_property('enable_auto_blend_out', True)
    asset.set_editor_property('blend_out_trigger_time', 0.)
    for prop, seconds in [('blend_in', .08), ('blend_out', .12)]:
        blend = asset.get_editor_property(prop)
        blend.set_editor_property('blend_time', seconds)
        asset.set_editor_property(prop, blend)
    if source:
        save(asset, VERSION + '_source')
    return asset


def add_pounce_notifies(montage):
    require(not notifies(montage), 'New Pounce montage unexpectedly has authored notify events')
    for label, color in [('01 Hit - Palm', unreal.LinearColor(1., .25, .1, 1.)),
                         ('02 Hit - Claw', unreal.LinearColor(1., .5, .15, 1.)),
                         ('03 Precision Parry', unreal.LinearColor(.15, .9, 1., 1.))]:
        unreal.AnimationLibrary.add_animation_notify_track(montage, label, color)
    for track, socket, radius in [('01 Hit - Palm', 'hand_l', 18.), ('02 Hit - Claw', 'FX_Trail_L_02', 10.)]:
        state = unreal.AnimationLibrary.add_animation_notify_state_event(montage, track,
            POUNCE_HIT[0], POUNCE_HIT[1]-POUNCE_HIT[0], unreal.SamuraiEnemyHitWindow)
        require(state is not None, 'Could not author Pounce hit window')
        for prop, value in [('hit_group', 'PounceLeft'), ('socket_name', socket), ('radius', radius), ('damage_multiplier', 1.)]:
            state.set_editor_property(prop, value)
    require(unreal.AnimationLibrary.add_animation_notify_state_event(montage, '03 Precision Parry',
        POUNCE_PRECISION[0], POUNCE_PRECISION[1]-POUNCE_PRECISION[0], unreal.SamuraiEnemyPrecisionParryWindow) is not None,
        'Could not author Pounce precision window')


def smooth_offset(time_value, times, values):
    for i in range(len(times)-1):
        if time_value <= times[i+1]:
            alpha = max(0., min(1., (time_value-times[i])/(times[i+1]-times[i])))
            return values[i] + (values[i+1]-values[i])*alpha*alpha*(3.-2.*alpha)
    return values[-1]


def bone(pose, name, local=False):
    return unreal.AnimPoseExtensions.get_bone_pose(pose, name,
        unreal.AnimPoseSpaces.LOCAL if local else unreal.AnimPoseSpaces.WORLD)


def pose(sequence, time_value):
    return unreal.AnimPoseExtensions.get_anim_pose_at_time(sequence, time_value, OPTIONS)


def audit_pounce(baseline, target, duration, move):
    length = float(target.get_editor_property('sequence_length'))
    require(abs(length-float(baseline.get_editor_property('sequence_length'))) < .00001, 'Root curve changed sequence length')
    rate = length/duration
    frames = int(unreal.AnimationLibrary.get_num_frames(target))
    times = POUNCE_CURVE_TIMES + [duration]
    values = POUNCE_CURVE_CM + [450.]
    errors, source_pose_errors, roots, probes = [], [], [], []
    contact_positions = []
    key_bones = ['pelvis', 'head', 'hand_l', 'hand_r', 'foot_l', 'foot_r']
    for i in range(frames+1):
        sequence_time = length*i/frames
        t = sequence_time/rate
        before, after = pose(baseline, sequence_time), pose(target, sequence_time)
        original_root = xyz(bone(before, 'root', True).translation)
        root = xyz(bone(after, 'root', True).translation)
        expected = smooth_offset(t, times, values)
        errors.append(max(abs(root[0]-original_root[0]), abs(root[1]-original_root[1]-expected), abs(root[2]-original_root[2])))
        for name in key_bones:
            original, actual = bone(before, name), bone(after, name)
            delta = xyz(actual.translation-original.translation)
            source_pose_errors.append(max(abs(delta[0]), abs(delta[1]-expected), abs(delta[2])))
        roots.append({'montage_time': t, 'sequence_time': sequence_time, 'actor_root_cm': [root[1], -root[0], root[2]], 'extra_forward_cm': root[1]-original_root[1]})
        if POUNCE_HIT[0] <= t <= POUNCE_HIT[1]:
            palm = xyz(bone(after, 'hand_l').translation)
            claw = xyz(unreal.AnimPoseExtensions.get_socket_pose(after, 'FX_Trail_L_02', unreal.AnimPoseSpaces.WORLD).translation)
            contact_positions.append({'time': t, 'root_mesh': root, 'palm_mesh': palm, 'claw_mesh': claw})
    require(max(errors) < .03 and max(source_pose_errors) < .05, 'Designed root offset changed body animation or accumulated a second lunge')
    require(max(abs(r['actor_root_cm'][2]) for r in roots) < .001, 'Vertical source body travel leaked into root')
    require(abs(roots[-1]['extra_forward_cm']-450.) < .03, 'Pounce did not receive exactly one 450cm curve')
    require(bool(target.get_editor_property('enable_root_motion')), 'Pounce root motion is not enabled')
    first_root = xyz(bone(pose(target, POUNCE_HIT[0]*rate), 'root', True).translation)[1]
    for distance in [480., 520., 565., 610., 650.]:
        scale = max(float(move.root_motion_scale_min), min(float(move.root_motion_scale_max),
            (distance-float(move.root_motion_target_stand_off))/first_root))
        hits = []
        for row in contact_positions:
            rx, ry, _ = row['root_mesh']
            for name, radius in [('palm_mesh', 18.), ('claw_mesh', 10.)]:
                x, y, z = row[name]
                x += (scale-1.)*rx
                y += (scale-1.)*ry
                gap = math.sqrt((y-distance)**2+x*x+(z-max(34., min(150., z)))**2)-(34.+radius)
                if gap <= 0.:
                    hits.append({'time': row['time'], 'volume': name, 'overlap_cm': -gap})
        probes.append({'distance': distance, 'committed_scale': scale, 'first_static_overlap': hits[0] if hits else None,
            'last_static_overlap': hits[-1] if hits else None})
    return {'sequence': path(target), 'immutable_baseline': path(baseline), 'length': length, 'montage_length': duration,
        'segment_rate': rate, 'frames': frames, 'root_at_first_hit_cm': first_root,
        'maximum_root_curve_error_cm': max(errors), 'maximum_translated_pose_error_cm': max(source_pose_errors),
        'root_samples': roots, 'static_capsule_screening': probes,
        'scope': 'Static player capsule34x92 and final authored root/hand poses. No runtime collision, wall, dodge, parry or hit assertion.'}


def create_pounce(config, old_moves):
    rmb = load(VENDOR + '/Animations/RMB', unreal.AnimSequence)
    neutral = load(VENDOR + '/Animations/Idle', unreal.AnimSequence)
    source_length = float(rmb.get_editor_property('sequence_length'))
    parts = [(start, source_length if end is None else end, rate) for start, end, rate in POUNCE_PARTS]
    duration = sum((end-start)/rate for start, end, rate in parts)
    source = make_montage('AM_Boris_Pounce_Source', [rmb]*len(parts),
        [p[0] for p in parts], [p[1] for p in parts], [p[2] for p in parts], True)
    baseline_path = ROOT + '/RootMotion/AS_Boris_Pounce_Baseline'
    baseline = existing(baseline_path, VERSION + '_baseline')
    if baseline is None:
        baseline = unreal.EditorAssetLibrary.duplicate_asset(package(rmb), baseline_path)
        require(baseline and unreal.SamuraiEnemyAssetLibrary.bake_montage_root_motion(source, baseline, neutral), 'Pounce baseline bake failed')
        save(baseline, VERSION + '_baseline')
    target_path = ROOT + '/RootMotion/AS_Boris_Pounce_RM'
    target = existing(target_path)
    if target is None:
        target = unreal.EditorAssetLibrary.duplicate_asset(baseline_path, target_path)
        length = float(baseline.get_editor_property('sequence_length'))
        ratio = length/duration
        require(target and unreal.SamuraiEnemyAssetLibrary.apply_attack_root_translation_curve(baseline, target,
            [t*ratio for t in POUNCE_CURVE_TIMES] + [length], POUNCE_CURVE_CM + [450.]), 'Pounce root-only curve bake failed')
        save(target)
    length = float(target.get_editor_property('sequence_length'))
    montage_path = ROOT + '/Montages/AM_Boris_Pounce'
    montage_existed = unreal.EditorAssetLibrary.does_asset_exist(montage_path)
    montage = make_montage('AM_Boris_Pounce', [target], [0.], [length], [length/duration])
    if not montage_existed:
        add_pounce_notifies(montage)
        save(montage)
    require(abs(float(montage.get_editor_property('sequence_length'))-duration) < .00002, 'Resampling changed Pounce montage clock')
    move_path = ROOT + '/DA_Boris_Pounce'
    move = existing(move_path)
    if move is None:
        factory = unreal.DataAssetFactory()
        factory.set_editor_property('data_asset_class', unreal.SamuraiEnemyMove)
        move = TOOLS.create_asset('DA_Boris_Pounce', ROOT, unreal.SamuraiEnemyMove, factory)
        require(move is not None, 'Could not create Pounce move')
        low = load(ROOT + '/DA_Boris_LowGrab', unreal.SamuraiEnemyMove)
        values = {'display_name': '飞扑重爪', 'montage': montage, 'damage': 30., 'play_rate': 1.,
            'min_range': 480., 'max_range': 650., 'preferred_range': 565., 'weight': 1.2, 'cooldown': 6.,
            'role': unreal.SamuraiEnemyMoveRole.GAP_CLOSER, 'tracking_end_time': .36,
            'follow_up_moves': [load(ROOT+'/DA_Boris_Probe'), load(ROOT+'/DA_Boris_DoubleClaw')],
            'follow_up_weight_multiplier': 2., 'post_attack_recovery_seconds': .10, 'prefer_orbit_after_finish': False,
            'scale_root_motion_to_target': True, 'root_motion_target_stand_off': 130.,
            'root_motion_scale_min': .8, 'root_motion_scale_max': 1.25,
            'knocks_player_down': True, 'knockdown_horizontal_speed': 450., 'knockdown_vertical_speed': 650.,
            'knockdown_ground_hold_seconds': .25, 'knockdown_get_up_play_rate': 1.25,
            'block_recoil_distance': 200., 'block_recoil_seconds': .35,
            'impact_hit_pause_seconds': .10, 'impact_hit_pause_multiplier': .10, 'impact_camera_strength': 1.65,
            'design_notes': '完整RMB源动作，延长原有腾空段；独立450cm动画root前冲，起招按目标距离锁定缩放。左掌/爪同组扫掠；.99–1.15命中窗及独立精防窗均可编辑。仅真实未防御命中才击飞倒地，真实格挡200cm退步，弹反取消后停止root。'}
        for prop in ['knockdown_air_montage', 'knockdown_land_montage', 'knockdown_get_up_montage']:
            values[prop] = low.get_editor_property(prop)
            require(values[prop] is not None, 'Audited player knockdown montage required: ' + prop)
        for prop, value in values.items():
            move.set_editor_property(prop, value)
        require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(move), 'Could not measure final Pounce root metadata')
        save(move)
    REPORT['pounce'] = {'move': path(move), 'source_montage': montage_snapshot(source), 'montage': montage_snapshot(montage),
        'full_source_audit': audit_complete_source(baseline, rmb, parts, duration),
        'root_audit': audit_pounce(baseline, target, duration, move),
        'fields': {p: move.get_editor_property(p) for p in ['damage', 'min_range', 'max_range', 'preferred_range', 'cooldown',
            'scale_root_motion_to_target', 'root_motion_target_stand_off', 'root_motion_scale_min', 'root_motion_scale_max',
            'root_motion_forward_at_first_hit', 'root_motion_end_forward', 'knockdown_horizontal_speed', 'knockdown_vertical_speed',
            'block_recoil_distance', 'block_recoil_seconds']}}
    if unreal.EditorAssetLibrary.get_metadata_tag(config, TAG) != VERSION:
        require(move not in old_moves, 'Pounce already present without the migration tag; preserve and inspect manually')
        config.set_editor_property('moves', old_moves + [move])
        save(config)
    return move


def apply_feedback_and_orbit(config):
    REPORT['impact_changes'] = []
    for name, values in IMPACT_FIELDS.items():
        move = load(ROOT+'/DA_Boris_'+name, unreal.SamuraiEnemyMove)
        fields = dict(zip(['impact_hit_pause_seconds', 'impact_hit_pause_multiplier', 'impact_camera_strength'], values))
        before = {p: float(move.get_editor_property(p)) for p in fields}
        already = unreal.EditorAssetLibrary.get_metadata_tag(move, TAG+'Impact') == VERSION
        if not already:
            backup(move)
            for prop, value in fields.items():
                move.set_editor_property(prop, value)
            unreal.EditorAssetLibrary.set_metadata_tag(move, TAG+'Impact', VERSION)
            save(move)
        REPORT['impact_changes'].append({'move': path(move), 'already_applied': already, 'before': before,
            'after': {p: float(move.get_editor_property(p)) for p in fields}})
    before = {p: float(config.get_editor_property(p)) for p in ORBIT_FIELDS}
    already = unreal.EditorAssetLibrary.get_metadata_tag(config, TAG+'Orbit') == VERSION
    if not already:
        backup(config)
        for prop, value in ORBIT_FIELDS.items():
            config.set_editor_property(prop, value)
        unreal.EditorAssetLibrary.set_metadata_tag(config, TAG+'Orbit', VERSION)
        save(config)
    REPORT['orbit_changes'] = {'already_applied': already, 'before': before,
        'after': {p: float(config.get_editor_property(p)) for p in ORBIT_FIELDS}}
    REPORT['player_response_values_preserved'] = {p: float(config.get_editor_property(p)) for p in [
        'player_response_delay_min', 'player_response_delay_max', 'player_cue_lifetime_seconds', 'player_cue_cooldown_seconds',
        'guard_observe_seconds', 'retreat_observe_seconds', 'retreat_observe_speed', 'guard_finisher_weight',
        'recovery_pressure_weight', 'retreat_gap_closer_weight', 'repeated_tap_finisher_weight']}


def audit_trail_template():
    source_assets = [VENDOR+'/Animations/'+n for n in ['Primary_A_Montage', 'Primary_B_Montage', 'Primary_C_Montage',
        'Primary_D_Montage', 'Primary_A', 'Primary_B', 'Primary_C', 'RMB', 'E_Forage_Ability']]
    native = []
    for name in source_assets:
        asset = load(name)
        native.append({'asset': path(asset), 'notifies': notifies(asset)})
    candidates = ['/Game/ParagonBoris/FX/Particles/Boris/Abilities/Primary/FX/'+n
        for n in ['P_Boris_PrimaryTrail', 'P_Boris_PrimaryTrail1']]
    used = [r['template'].split('.')[0] for a in native for r in a['notifies']
        if r['class'] == 'AnimNotifyState_Trail' and r.get('template')]
    candidates = list(dict.fromkeys([n for n in used if n in candidates]+candidates))
    REPORT['vendor_notify_audit'] = native
    REPORT['trail_template_audit'] = []
    selected = None
    for name in candidates:
        particle = unreal.load_asset(name)
        if not particle:
            continue
        row = {'asset': path(particle), 'class': particle.get_class().get_name(), 'lod_type_data': []}
        if isinstance(particle, unreal.ParticleSystem):
            native_audit = json.loads(unreal.SamuraiEnemyAssetLibrary.audit_particle_trail_template(particle))
            require('error' not in native_audit, 'Native particle audit rejected: '+str(native_audit))
            row['lod_type_data'] = native_audit['lods']
            row['native_enabled_anim_trail_lods'] = native_audit['enabled_anim_trail_lods']
        row['has_enabled_anim_trail'] = any(l['enabled'] and l['class'] == 'ParticleModuleTypeDataAnimTrail' for l in row['lod_type_data'])
        REPORT['trail_template_audit'].append(row)
        if selected is None and row['has_enabled_anim_trail']:
            selected = particle
    require(selected is not None, 'No audited enabled AnimTrail emitter is available; do not add a particle notify by name alone')
    require(hasattr(unreal, 'AnimNotifyState_Trail'), 'Native AnimNotifyState_Trail is not exposed to Python')
    return selected


def add_attack_trails(move, template):
    montage = move.get_editor_property('montage')
    before = notifies(montage)
    gameplay_before = [r for r in before if r['class'] != 'AnimNotifyState_Trail']
    already = unreal.EditorAssetLibrary.get_metadata_tag(montage, TAG+'Trail') == VERSION
    groups = {}
    for row in before:
        if row['class'] != 'SamuraiEnemyHitWindow':
            continue
        side = 'L' if ('_l' in row['socket'].lower()) else 'R'
        group = groups.setdefault(row['group'], {'start': row['start'], 'end': row['start']+row['duration'], 'side': side})
        require(group['side'] == side, 'A shared hit group spans both hands; author its trail explicitly')
        group['start'] = min(group['start'], row['start'])
        group['end'] = max(group['end'], row['start']+row['duration'])
    if not already:
        require(not any(r['class'] == 'AnimNotifyState_Trail' for r in before), 'Existing custom trail must be inspected before adding another')
        backup(montage)
        track = '04 Visual Trail (Presentation v1)'
        unreal.AnimationLibrary.add_animation_notify_track(montage, track, unreal.LinearColor(.5, .75, 1., 1.))
        length = float(montage.get_editor_property('sequence_length'))
        for group in groups.values():
            start, end = max(0., group['start']-.08), min(length, group['end']+.04)
            state = unreal.AnimationLibrary.add_animation_notify_state_event(montage, track, start, end-start, unreal.AnimNotifyState_Trail)
            require(state is not None, 'Could not create native claw trail notify')
            for prop, value in [('ps_template', template), ('first_socket_name', 'FX_Trail_'+group['side']+'_01'),
                                ('second_socket_name', 'FX_Trail_'+group['side']+'_02')]:
                state.set_editor_property(prop, value)
        require(same_notifies(gameplay_before, [r for r in notifies(montage) if r['class'] != 'AnimNotifyState_Trail']),
                'Adding a cosmetic trail changed gameplay notifies')
        unreal.EditorAssetLibrary.set_metadata_tag(montage, TAG+'Trail', VERSION)
        save(montage)
    REPORT.setdefault('visual_trails', []).append({'move': path(move), 'montage': path(montage), 'already_applied': already,
        'groups': groups, 'trails': [r for r in notifies(montage) if r['class'] == 'AnimNotifyState_Trail'],
        'gameplay_notifies_unchanged': same_notifies(gameplay_before, [r for r in notifies(montage) if r['class'] != 'AnimNotifyState_Trail'])})


try:
    config = load(ROOT + '/DA_BorisEnemy', unreal.SamuraiEnemyConfig)
    old_moves = list(config.get_editor_property('moves'))
    REPORT['move_order_before'] = [path(m) for m in old_moves]
    old_montages = {path(m): montage_snapshot(m.get_editor_property('montage')) for m in old_moves}
    old_protected = {path(m): protected_move(m) for m in old_moves}
    vendors = [VENDOR + '/Animations/RMB', VENDOR + '/Animations/Idle', VENDOR + '/Animations/Primary_C']
    REPORT['vendor_hashes_before'] = {name: file_hash(name) for name in vendors}
    REPORT['pounce_plan'] = {'source': vendors[0], 'parts': POUNCE_PARTS, 'hit': POUNCE_HIT,
        'precision': POUNCE_PRECISION, 'extra_forward_times': POUNCE_CURVE_TIMES, 'extra_forward_cm': POUNCE_CURVE_CM,
        'range_cm': [480.,650.], 'full_source_recovery': True}
    OPTIONS = unreal.AnimPoseEvaluationOptions()
    OPTIONS.set_editor_property('optional_skeletal_mesh', load(VENDOR + '/Meshes/Boris'))
    OPTIONS.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
    OPTIONS.set_editor_property('should_retarget', False)
    OPTIONS.set_editor_property('extract_root_motion', False)
    OPTIONS.set_editor_property('incorporate_root_motion_into_pose', True)
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS, 'Explicit -SamuraiApplyEnemyAssets also required')
        require(PRESENTATION_READY, 'Presentation migration is not yet frozen for execution')
        trail = audit_trail_template()  # Verify native emitter type/API before mutating anything.
        vendors.append(package(trail))
        REPORT['vendor_hashes_before'][package(trail)] = file_hash(package(trail))
        if unreal.EditorAssetLibrary.get_metadata_tag(config, TAG) != VERSION:
            backup(config)
        for name in FULL_MOVES:
            restore_complete_move(name)
        create_pounce(config, old_moves)
        apply_feedback_and_orbit(config)
        for move in config.get_editor_property('moves'):
            if move.get_name() in ['DA_Boris_'+n for n in ['Probe', 'DoubleClaw', 'HeavyClaw', 'LeapSlam', 'LowGrab', 'Pounce']]:
                add_attack_trails(move, trail)
    REPORT['existing_montages_after'] = {path(m): montage_snapshot(m.get_editor_property('montage')) for m in old_moves}
    for move in old_moves:
        before, after = old_montages[path(move)], REPORT['existing_montages_after'][path(move)]
        before_gameplay = [r for r in before['notifies'] if r['class'] != 'AnimNotifyState_Trail']
        after_gameplay = [r for r in after['notifies'] if r['class'] != 'AnimNotifyState_Trail']
        require(same_notifies(before_gameplay, after_gameplay), 'Existing hit/parry/other gameplay notify changed: '+path(move))
        require(protected_move(move) == old_protected[path(move)], 'Unrequested move tuning changed: '+path(move))
        if move.get_name() not in ['DA_Boris_'+n for n in FULL_MOVES]:
            require({k:v for k,v in before.items() if k != 'notifies'} == {k:v for k,v in after.items() if k != 'notifies'},
                    'An unrelated existing montage source or duration changed: '+path(move))
    REPORT['move_order_after'] = [path(m) for m in config.get_editor_property('moves')]
    require(REPORT['move_order_after'][:len(old_moves)] == REPORT['move_order_before'], 'Existing move order changed')
    REPORT['vendor_hashes_after'] = {name: file_hash(name) for name in vendors}
    require(REPORT['vendor_hashes_before'] == REPORT['vendor_hashes_after'], 'Vendor package changed')
    REPORT['status'] = 'complete' if APPLY else 'audit_complete'
    REPORT['backup_directory'] = os.path.abspath(BACKUP) if REPORT['backups'] else None
    unreal.log('BORIS_PRESENTATION_' + REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'boris-presentation-assets.json'), 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
