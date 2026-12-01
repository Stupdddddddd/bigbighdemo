"""Explicit one-time Boris pelvis-trajectory root-motion migration.

Writes require -SamuraiApplyEnemyAssets -SamuraiApplyBorisRootMotion. Vendor clips
are only read/duplicated. Each move gets one flattened owned sequence, while its
original montage/notify timing and its place in Config.Moves remain unchanged.
Standard 120 fps frames sample the entire original timeline; the new single
segment rate compensates its rounded sequence length, preserving montage time.
Backups include every edited montage, move and config package.
"""
import datetime
import json
import math
import os
import shutil
import traceback
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
APPLY = '-samuraiapplyborisrootmotion' in FLAGS
ROOT = '/Game/SamuraiEnemy/Boris'
SEQUENCES = ROOT + '/RootMotion'
NEUTRAL_PATH = '/Game/ParagonBoris/Characters/Heroes/Boris/Animations/Idle'
TAG = 'SamuraiBorisRootMotionBake'
VERSION = 'pelvis_xy_neutral_120fps_compensated_v2'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
OUTPUT = os.path.join(DIRECTORY, 'boris-root-motion-assets.json')
BACKUP = os.path.join(DIRECTORY, 'RootMotionBackups', datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d-%H%M%S-%f'))
REPORT = {'status': 'starting', 'apply_requested': APPLY, 'moves': [], 'backups': [],
          'method': 'Per-move full timeline resampled to standard 120fps. Segment rate = baked sequence length / original montage length keeps montage and notify time unchanged. Root XY equals authored pelvis XY minus neutral Idle frame0. Every direct root child is compensated. Source vertical motion remains in the pose; no invented lunge.'}
RANGES = {
    'DA_Boris_Probe': (145., 195., 175.),
    'DA_Boris_DoubleClaw': (145., 185., 165.),
    'DA_Boris_HeavyClaw': (125., 175., 155.),
    'DA_Boris_LeapSlam': (125., 165., 150.),
    'DA_Boris_LowGrab': (125., 165., 150.)}


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def asset_path(asset):
    return asset.get_path_name() if asset else None


def backup(asset):
    package = asset_path(asset).split('.')[0]
    require(package.startswith(ROOT + '/'), 'Backup target is outside owned Boris assets')
    if package in REPORT['backups']:
        return
    source = os.path.join(unreal.Paths.project_content_dir(), package[len('/Game/'):]) + '.uasset'
    destination = os.path.join(BACKUP, package[len(ROOT)+1:]) + '.uasset'
    require(os.path.isfile(source), 'Saved package required before migration: ' + source)
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    shutil.copy2(source, destination)
    REPORT['backups'].append(package)


def save(asset):
    require(asset_path(asset).startswith(ROOT + '/'), 'Migration cannot save vendor assets')
    require(unreal.EditorAssetLibrary.save_loaded_asset(asset, False), 'Save failed: ' + asset_path(asset))


def segments(montage):
    tracks = list(montage.get_editor_property('slot_anim_tracks'))
    require(len(tracks) == 1 and str(tracks[0].get_editor_property('slot_name')) == 'FullBody', 'Expected one FullBody slot')
    return list(tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments'))


def notify_snapshot(montage):
    rows = []
    for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
        state = event.get_editor_property('notify_state_class')
        notify = state or event.get_editor_property('notify')
        row = {'class': notify.get_class().get_name() if notify else str(event.get_editor_property('notify_name')),
               'start': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
               'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))}
        if isinstance(state, unreal.SamuraiEnemyHitWindow):
            row.update(group=str(state.get_editor_property('hit_group')), socket=str(state.get_editor_property('socket_name')),
                       radius=float(state.get_editor_property('radius')), multiplier=float(state.get_editor_property('damage_multiplier')))
        rows.append(row)
    return sorted(rows, key=lambda r: (r['start'], r['class'], r.get('socket','')))


def ensure_notifies_unchanged(before, after):
    require(len(before) == len(after), 'Notify count changed during root bake')
    for a,b in zip(before,after):
        require(a.keys() == b.keys(), 'Notify schema changed during root bake')
        for key in a:
            require(abs(a[key]-b[key]) < .00002 if isinstance(a[key],float) else a[key] == b[key],
                    'Authored notify changed: ' + key)


def root_sample(sequence, seconds):
    pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(sequence, seconds, OPTIONS)
    transform = unreal.AnimPoseExtensions.get_bone_pose(pose, 'root', unreal.AnimPoseSpaces.LOCAL)
    v = transform.translation
    q = transform.rotation
    return {'time': seconds, 'mesh_cm': [float(v.x),float(v.y),float(v.z)],
            'actor_cm': [float(v.y),-float(v.x),float(v.z)],
            'rotation_xyzw': [float(q.x),float(q.y),float(q.z),float(q.w)]}


def audit_baked(sequence, first_hit, segment_rate):
    length = float(sequence.get_editor_property('sequence_length'))
    frames = int(unreal.AnimationLibrary.get_num_frames(sequence))
    times = [length*i/frames for i in range(frames+1)]
    samples = [root_sample(sequence,t) for t in times]
    for sample in samples:
        sample['montage_time'] = sample['time'] / segment_rate
    require(math.dist(samples[0]['mesh_cm'],[0.,0.,0.]) < .02, 'Baked root does not start neutral')
    require(max(abs(s['mesh_cm'][2]) for s in samples) < .001, 'Vertical body motion leaked into root')
    require(bool(sequence.get_editor_property('enable_root_motion')), 'Baked source must enable root motion')
    hit = root_sample(sequence,first_hit * segment_rate)
    hit['montage_time'] = first_hit
    curves = [str(n) for n in unreal.AnimationLibrary.get_animation_curve_names(sequence,unreal.RawCurveTrackTypes.RCT_FLOAT)]
    return {'sequence': asset_path(sequence), 'length': length, 'frames': frames, 'segment_rate': segment_rate,
            'root_motion_enabled': bool(sequence.get_editor_property('enable_root_motion')),
            'force_root_lock': bool(sequence.get_editor_property('force_root_lock')),
            'root_motion_root_lock': str(sequence.get_editor_property('root_motion_root_lock')),
            'root_samples': samples, 'float_curves_preserved': curves,
            'minimum_forward_cm': min(s['actor_cm'][0] for s in samples),
            'maximum_forward_cm': max(s['actor_cm'][0] for s in samples),
            'end_forward_cm': samples[-1]['actor_cm'][0],
            'first_hit_window_start': hit,
            'forward_at_first_hit_cm': hit['actor_cm'][0]}


try:
    config = unreal.load_asset(ROOT + '/DA_BorisEnemy')
    neutral = unreal.load_asset(NEUTRAL_PATH)
    mesh = unreal.load_asset('/Game/ParagonBoris/Characters/Heroes/Boris/Meshes/Boris')
    require(isinstance(config,unreal.SamuraiEnemyConfig) and isinstance(neutral,unreal.AnimSequence) and mesh,
            'Boris config, neutral Idle and mesh required')
    moves = list(config.get_editor_property('moves'))
    before_order = [asset_path(m) for m in moves]
    require(set(RANGES).issubset({m.get_name() for m in moves}), 'All five existing authored moves are required')
    REPORT['move_order_before'] = before_order
    OPTIONS = unreal.AnimPoseEvaluationOptions()
    OPTIONS.set_editor_property('optional_skeletal_mesh',mesh)
    OPTIONS.set_editor_property('evaluation_type',unreal.AnimDataEvalType.SOURCE)
    OPTIONS.set_editor_property('should_retarget',False)
    OPTIONS.set_editor_property('extract_root_motion',False)
    OPTIONS.set_editor_property('incorporate_root_motion_into_pose',True)
    neutral_pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(neutral,0.,OPTIONS)
    neutral_pelvis = unreal.AnimPoseExtensions.get_bone_pose(neutral_pose,'pelvis',unreal.AnimPoseSpaces.WORLD).translation
    REPORT['neutral_pelvis_mesh_cm'] = [float(neutral_pelvis.x),float(neutral_pelvis.y),float(neutral_pelvis.z)]
    if APPLY:
        require('-samuraiapplyenemyassets' in FLAGS, 'Native authoring also requires -SamuraiApplyEnemyAssets')
        # Backup all packages before any montage or data asset is touched.
        backup(config)
        for move in moves:
            if move.get_name() in RANGES:
                backup(move)
                backup(move.get_editor_property('montage'))
        unreal.EditorAssetLibrary.make_directory(SEQUENCES)
    for move in moves:
        name = move.get_name()
        if name not in RANGES:
            continue
        montage = move.get_editor_property('montage')
        before = notify_snapshot(montage)
        original_length = float(montage.get_editor_property('sequence_length'))
        parts = segments(montage)
        sequence_path = SEQUENCES + '/AS_Boris_' + name[len('DA_Boris_'):] + '_RM'
        row = {'move':asset_path(move),'montage':asset_path(montage),'sequence':sequence_path,
               'original_length':original_length,'notifies_before':before,
               'source_segments_before':[{'source':asset_path(p.get_editor_property('anim_reference')),
                   'start':float(p.get_editor_property('anim_start_time')),'end':float(p.get_editor_property('anim_end_time')),
                   'rate':float(p.get_editor_property('anim_play_rate')),'timeline_start':float(p.get_editor_property('start_pos'))} for p in parts]}
        REPORT['moves'].append(row)
        sequence = parts[0].get_editor_property('anim_reference') if len(parts)==1 else None
        already_baked = (sequence is not None and asset_path(sequence).split('.')[0] == sequence_path
            and unreal.EditorAssetLibrary.get_metadata_tag(sequence,TAG) == VERSION
            and unreal.EditorAssetLibrary.get_metadata_tag(montage,TAG) == VERSION)
        row['already_baked'] = already_baked
        if APPLY and not already_baked:
            require(not unreal.EditorAssetLibrary.does_asset_exist(sequence_path),
                    'Owned target already exists without matching migration tags; refusing overwrite: ' + sequence_path)
            sequence = unreal.EditorAssetLibrary.duplicate_asset(asset_path(parts[0].get_editor_property('anim_reference')).split('.')[0],sequence_path)
            require(isinstance(sequence,unreal.AnimSequence), 'Could not duplicate source to owned root-motion package')
            require(unreal.SamuraiEnemyAssetLibrary.bake_montage_root_motion(montage,sequence,neutral),
                    'Native full-timeline bake failed: ' + name)
            length = float(sequence.get_editor_property('sequence_length'))
            compensation_rate = length / original_length
            require(unreal.SamuraiEnemyAssetLibrary.configure_montage(montage,[sequence],[0.],[length],[compensation_rate]),
                    'Could not link baked source to existing montage')
            require(abs(float(montage.get_editor_property('sequence_length'))-original_length) < .00002,
                    'Compensated segment shifted the authored montage duration')
            montage.set_editor_property('blend_out_trigger_time',0.)
            unreal.EditorAssetLibrary.set_metadata_tag(sequence,TAG,VERSION)
            ensure_notifies_unchanged(before,notify_snapshot(montage))
            save(sequence)
            row['created'] = True
        if already_baked or APPLY:
            first_hit = min(r['start'] for r in before if r['class']=='SamuraiEnemyHitWindow')
            segment_rate = float(segments(montage)[0].get_editor_property('anim_play_rate'))
            audit = audit_baked(sequence,first_hit,segment_rate)
            row['bake_audit'] = audit
            if APPLY and not already_baked:
                minimum,maximum,preferred=RANGES[name]
                fields={'min_range':minimum,'max_range':maximum,'preferred_range':preferred}
                for prop,value in fields.items():
                    move.set_editor_property(prop,value)
                require(unreal.SamuraiEnemyAssetLibrary.measure_move_root_motion(move),
                        'Native final-montage root measurement failed: ' + name)
                save(move)
                # A montage's completion tag is committed only after its Move
                # metadata succeeds; a failed field write cannot become a silent
                # idempotent skip on the next explicit migration invocation.
                unreal.EditorAssetLibrary.set_metadata_tag(montage,TAG,VERSION)
                save(montage)
                row['applied_fields']=fields
            row['notifies_after']=notify_snapshot(montage)
            ensure_notifies_unchanged(before,row['notifies_after'])
            row['blend_out_trigger_time']=float(montage.get_editor_property('blend_out_trigger_time'))
    if APPLY:
        # Apply this migration's movement preset once, preserve later hand tuning.
        if unreal.EditorAssetLibrary.get_metadata_tag(config,TAG) != VERSION:
            REPORT['movement_before']={p:float(config.get_editor_property(p)) for p in ['chase_speed','approach_speed','strafe_speed','orbit_distance']}
            for prop,value in [('chase_speed',500.),('approach_speed',420.),('strafe_speed',320.),('orbit_distance',240.)]:
                config.set_editor_property(prop,value)
            unreal.EditorAssetLibrary.set_metadata_tag(config,TAG,VERSION)
            save(config)
        REPORT['movement_after']={p:float(config.get_editor_property(p)) for p in ['chase_speed','approach_speed','strafe_speed','orbit_distance']}
    REPORT['move_order_after']=[asset_path(m) for m in config.get_editor_property('moves')]
    require(REPORT['move_order_after']==before_order,'Move selection array order changed unexpectedly')
    REPORT['backup_directory']=os.path.abspath(BACKUP) if REPORT['backups'] else None
    REPORT['status']='complete' if APPLY else 'audit_complete'
    unreal.log('BORIS_ROOT_MOTION_ASSETS_'+REPORT['status'].upper())
except Exception:
    REPORT.update(status='failed',error=traceback.format_exc())
    raise
finally:
    os.makedirs(DIRECTORY,exist_ok=True)
    with open(OUTPUT,'w',encoding='utf-8') as stream:
        json.dump(REPORT,stream,ensure_ascii=False,indent=2)
