"""Read-only 60Hz source/root and authored move-range audit. Never saves assets.

AnimPose Source evaluation + incorporate_root_motion_into_pose=True ignores root
lock without changing source flags (UE5.8 AnimPose.cpp sets bIgnoreRootLock).
Range envelopes are geometric screening only, not gameplay/contact assertions.
"""
import json
import math
import os
import traceback
import unreal

ROOT = '/Game/ParagonBoris/Characters/Heroes/Boris'
OWN = '/Game/SamuraiEnemy/Boris'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'boris-root-motion-audit.json')
REPORT = {'status': 'starting', 'sequences': [], 'moves': [], 'sample_rate': 60,
          'coordinates': 'Boris mesh +Y forward; actor-space delta=(meshY,-meshX,meshZ), yaw=-90, scale=1. Heights relative to source feet origin.',
          'method': 'SOURCE original data, retarget=false, extract_root_motion=false, incorporate_root_motion_into_pose=true (ignores root lock). No writes or temporary flag changes.'}


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def actor(v):
    return [float(v[1]), -float(v[0]), float(v[2])]


def transform(t):
    return {'translation_mesh': xyz(t.translation), 'translation_actor': actor(xyz(t.translation)),
            'rotation_xyzw': [float(t.rotation.x), float(t.rotation.y), float(t.rotation.z), float(t.rotation.w)]}


def pose(clip, time):
    return unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, float(time), options)


def bone(p, name):
    return unreal.AnimPoseExtensions.get_bone_pose(p, name, unreal.AnimPoseSpaces.WORLD)


def root_at(clip, time):
    return transform(bone(pose(clip, time), 'root'))


def body_at(clip, time):
    p = pose(clip, time)
    pelvis = transform(bone(p, 'pelvis'))
    pelvis['local_translation'] = xyz(unreal.AnimPoseExtensions.get_bone_pose(p, 'pelvis', unreal.AnimPoseSpaces.LOCAL).translation)
    left, right = xyz(bone(p,'foot_l').translation), xyz(bone(p,'foot_r').translation)
    return {'root': transform(bone(p, 'root')), 'pelvis': pelvis,
            'foot_midpoint_actor': actor([(a+b)*.5 for a,b in zip(left,right)])}


def audit_sequence(clip):
    length = float(clip.get_editor_property('sequence_length'))
    times = [min(length, i / 60.) for i in range(int(math.ceil(length * 60)) + 1)]
    samples = [{'time': t, **body_at(clip,t)} for t in times]
    for sample in samples:
        sample.update(sample['root'])
    first, last = samples[0]['translation_mesh'], samples[-1]['translation_mesh']
    q0 = samples[0]['rotation_xyzw']
    row = {'path': clip.get_path_name(), 'length': length,
           'enable_root_motion': bool(clip.get_editor_property('enable_root_motion')),
           'force_root_lock': bool(clip.get_editor_property('force_root_lock')),
           'root_motion_root_lock': str(clip.get_editor_property('root_motion_root_lock')),
           'rate_scale': float(clip.get_editor_property('rate_scale')),
           'sample_count': len(samples), 'first': samples[0], 'last': samples[-1],
           'net_mesh_cm': [b-a for a, b in zip(first, last)],
           'extents_mesh_cm': [[min(s['translation_mesh'][axis] for s in samples), max(s['translation_mesh'][axis] for s in samples)] for axis in range(3)],
           'max_displacement_from_first_cm': max(math.dist(s['translation_mesh'], first) for s in samples),
           'max_rotation_from_first_degrees': max(math.degrees(2.*math.acos(min(1., abs(sum(a*b for a,b in zip(q0,s['rotation_xyzw'])))))) for s in samples),
           'root_samples': samples}
    row['pelvis_actor_extents_cm'] = [[min(s['pelvis']['translation_actor'][axis] for s in samples),max(s['pelvis']['translation_actor'][axis] for s in samples)] for axis in range(3)]
    row['pelvis_net_actor_cm'] = [b-a for a,b in zip(samples[0]['pelvis']['translation_actor'],samples[-1]['pelvis']['translation_actor'])]
    row['net_actor_cm'] = actor(row['net_mesh_cm'])
    REPORT['sequences'].append(row)
    unreal.log('BORIS_ROOT_AUDIT ' + clip.get_name() + ' delta=' + str(row['net_actor_cm']))


def segment_source(segments, t):
    selected = segments[-1]
    for s in segments:
        if t < s['montage_end'] - 1e-7:
            selected = s
            break
    source_time = min(selected['source_end'], selected['source_start'] + max(0., t-selected['montage_start'])*selected['rate'])
    return clips[selected['source']], source_time


try:
    mesh = unreal.load_asset(ROOT + '/Meshes/Boris')
    config = unreal.load_asset(OWN + '/DA_BorisEnemy')
    if not mesh or not config:
        raise RuntimeError('Boris source mesh and authored config required')
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('optional_skeletal_mesh', mesh)
    options.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
    options.set_editor_property('should_retarget', False)
    options.set_editor_property('extract_root_motion', False)
    options.set_editor_property('incorporate_root_motion_into_pose', True)
    temp_component = unreal.new_object(unreal.SkeletalMeshComponent)
    temp_component.set_skeletal_mesh_asset(mesh)
    chain = ['pelvis']
    while str(temp_component.get_parent_bone(chain[-1])) not in ['', 'None']:
        chain.append(str(temp_component.get_parent_bone(chain[-1])))
        if len(chain)>20:
            raise RuntimeError('Unexpected skeleton hierarchy')
    REPORT['pelvis_parent_chain']=chain
    clips = {}
    for move in config.get_editor_property('moves'):
        montage = move.get_editor_property('montage')
        tracks = list(montage.get_editor_property('slot_anim_tracks'))
        if len(tracks) != 1:
            raise RuntimeError('Expected one authored FullBody slot')
        segments = []
        for part in tracks[0].get_editor_property('anim_track').get_editor_property('anim_segments'):
            clip = part.get_editor_property('anim_reference')
            clips[clip.get_path_name()] = clip
            start = float(part.get_editor_property('start_pos'))
            a, b, rate = [float(part.get_editor_property(p)) for p in ['anim_start_time', 'anim_end_time', 'anim_play_rate']]
            if int(part.get_editor_property('looping_count')) != 1:
                raise RuntimeError('Audit requires explicit non-looping attack segments')
            segments.append({'source': clip.get_path_name(), 'source_start': a, 'source_end': b, 'rate': rate,
                             'montage_start': start, 'montage_end': start+(b-a)/rate})
        windows = []
        for event in unreal.AnimationLibrary.get_animation_notify_events(montage):
            notify = event.get_editor_property('notify_state_class')
            if not isinstance(notify, unreal.SamuraiEnemyHitWindow):
                continue
            start = float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event))
            end = start + float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))
            windows.append({'start': start, 'end': end, 'socket': str(notify.get_editor_property('socket_name')),
                            'radius': float(notify.get_editor_property('radius')), 'offset': xyz(notify.get_editor_property('socket_offset')),
                            'group': str(notify.get_editor_property('hit_group'))})
        row = {'move': move.get_name(), 'montage': montage.get_path_name(), 'segments': segments,
               'montage_length': float(montage.get_editor_property('sequence_length')),
               'play_rate': float(move.get_editor_property('play_rate')),
               'selection_min_cm': float(move.get_editor_property('min_range')),
               'selection_max_cm': float(move.get_editor_property('max_range')), 'windows': windows,
               'key_roots': [], 'body_samples': [], 'range_samples': [], 'geometric_contacts': {str(d): [] for d in [90,110,130,150,160,175,180,195,220]}}
        for t in sorted({0., row['montage_length'], *[w[k] for w in windows for k in ['start', 'end']], *[s[k] for s in segments for k in ['montage_start','montage_end']]}):
            clip, source_t = segment_source(segments, t)
            row['key_roots'].append({'montage_time': t, 'source': clip.get_name(), 'source_time': source_t, **body_at(clip, source_t)})
        for t in [min(row['montage_length'],i/60.) for i in range(int(math.ceil(row['montage_length']*60))+1)]:
            clip,source_t = segment_source(segments,t)
            row['body_samples'].append({'montage_time':t,'source_time':source_t,'source':clip.get_name(),**body_at(clip,source_t)})
        b_samples=row['body_samples']
        row['pelvis_actor_extents_cm']=[[min(s['pelvis']['translation_actor'][axis] for s in b_samples),max(s['pelvis']['translation_actor'][axis] for s in b_samples)] for axis in range(3)]
        row['pelvis_net_actor_cm']=[b-a for a,b in zip(b_samples[0]['pelvis']['translation_actor'],b_samples[-1]['pelvis']['translation_actor'])]
        active=[s for s in b_samples if any(w['start']<=s['montage_time']<=w['end'] for w in windows)]
        row['pelvis_actor_extents_at_hit_cm']=[[min(s['pelvis']['translation_actor'][axis] for s in active),max(s['pelvis']['translation_actor'][axis] for s in active)] for axis in range(3)]
        row['segment_body_boundaries']=[{'source':s['source'],'start':body_at(clips[s['source']],s['source_start']),'end':body_at(clips[s['source']],s['source_end'])} for s in segments]
        maximum_reach = 0.
        for window in windows:
            # Exact boundaries plus 60 Hz timeline samples inside this hit window.
            times = sorted({window['start'], window['end'], *[i/60. for i in range(int(math.ceil(window['start']*60.)),int(math.floor(window['end']*60.))+1)]})
            for t in times:
                clip, source_t = segment_source(segments,t)
                p = pose(clip, source_t)
                socket = window['socket']
                tr = bone(p,socket) if socket.startswith('hand_') else unreal.AnimPoseExtensions.get_socket_pose(p,socket,unreal.AnimPoseSpaces.WORLD)
                pos = actor(xyz(unreal.MathLibrary.transform_location(tr,unreal.Vector(*window['offset']))))
                forward,lateral,height = pos
                vertical_gap = height - max(34.,min(150.,height))
                radial_squared = (34.+window['radius'])**2-lateral*lateral-vertical_gap*vertical_gap
                envelope = None
                if radial_squared >= 0.:
                    half = math.sqrt(radial_squared)
                    envelope = [forward-half,forward+half]
                    maximum_reach = max(maximum_reach,envelope[1])
                    for distance, contacts in row['geometric_contacts'].items():
                        if envelope[0] <= float(distance) <= envelope[1]:
                            contacts.append({'time': t, 'socket': socket, 'group': window['group']})
                row['range_samples'].append({'montage_time':t,'source_time':source_t,'socket':socket,
                    'position_actor_cm':pos,'target_center_distance_interval_cm':envelope})
        row['maximum_geometric_center_reach_cm'] = maximum_reach
        REPORT['moves'].append(row)
    # Locomotion is also tested for true imported root translation, not name assumptions.
    REPORT['all_boris_sequence_root_settings']=[]
    for asset_path in unreal.EditorAssetLibrary.list_assets(ROOT + '/Animations',True,False):
        name = asset_path.split('/')[-1].split('.')[0]
        clip=unreal.load_asset(asset_path)
        if isinstance(clip,unreal.AnimSequence):
            REPORT['all_boris_sequence_root_settings'].append({'path':clip.get_path_name(),
                'enable_root_motion':bool(clip.get_editor_property('enable_root_motion')),
                'force_root_lock':bool(clip.get_editor_property('force_root_lock')),
                'root_motion_root_lock':str(clip.get_editor_property('root_motion_root_lock'))})
        if name.startswith('Jog_') or name in ['Idle','Q_Pursuit_Fwd','Q_Pursuit_UpHill','Q_Pursuit_DownHill']:
            if isinstance(clip,unreal.AnimSequence) and clip.get_editor_property('additive_anim_type') == unreal.AdditiveAnimationType.AAT_NONE:
                clips[clip.get_path_name()]=clip
    for key in sorted(clips):
        audit_sequence(clips[key])
    REPORT['status']='complete'
except Exception:
    REPORT.update(status='failed',error=traceback.format_exc())
    raise
finally:
    os.makedirs(os.path.dirname(OUT),exist_ok=True)
    with open(OUT,'w',encoding='utf-8') as stream:
        json.dump(REPORT,stream,ensure_ascii=False,indent=2)
