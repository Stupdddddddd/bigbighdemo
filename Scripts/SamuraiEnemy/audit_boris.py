"""Read-only Boris animation and Samurai arena audit; run through Unreal Python.

No asset or map is saved. Report: Saved/CodexEnemy/boris-audit.json.
"""
import json
import math
import os
import traceback
import unreal

ROOT = '/Game/ParagonBoris/Characters/Heroes/Boris'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'boris-audit.json')
REPORT = {'status': 'started', 'animations': [], 'warnings': []}


def xyz(v):
    return [round(float(v.x), 4), round(float(v.y), 4), round(float(v.z), 4)]


def prop(obj, name, default=None):
    try:
        return obj.get_editor_property(name)
    except Exception:
        return default


def events(asset):
    result = []
    for e in unreal.AnimationLibrary.get_animation_notify_events(asset):
        n, s = prop(e, 'notify'), prop(e, 'notify_state_class')
        result.append({'name': str(prop(e, 'notify_name')),
                       'class': (n or s).get_class().get_name() if (n or s) else None,
                       'time': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(e)),
                       'duration': float(unreal.AnimationLibrary.get_anim_notify_event_duration(e))})
    return result


try:
    mesh = unreal.load_asset(ROOT + '/Meshes/Boris')
    if not mesh:
        raise RuntimeError('Missing Boris mesh')
    REPORT['mesh'] = mesh.get_path_name()
    REPORT['skeleton'] = mesh.get_editor_property('skeleton').get_path_name()
    REPORT['physics_asset'] = str(prop(mesh, 'physics_asset'))
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('optional_skeletal_mesh', mesh)
    options.set_editor_property('extract_root_motion', False)
    names = ['Idle', 'Jog_Fwd', 'Jog_Bwd', 'Jog_Left', 'Jog_Right',
             'Primary_A', 'Primary_B', 'Primary_C', 'Primary_D',
             'Primary_A_Recovery', 'Primary_B_Recovery', 'RMB', 'Ultimate',
             'Death', 'Stun_Start', 'Stun_Loop', 'HitReact_Front', 'HitReact_Back']
    for name in names:
        clip = unreal.load_asset(ROOT + '/Animations/' + name)
        if not clip:
            REPORT['warnings'].append('Missing clip ' + name)
            continue
        length = float(clip.get_editor_property('sequence_length'))
        row = {'name': name, 'path': clip.get_path_name(), 'length': length,
               'frames': unreal.AnimationLibrary.get_num_frames(clip),
               'root_motion': bool(prop(clip, 'enable_root_motion', False)),
               'additive_type': str(prop(clip, 'additive_anim_type')),
               'notifies': events(clip)}
        try:
            first_pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, 0., options)
            bones = [str(x) for x in unreal.AnimPoseExtensions.get_bone_names(first_pose)]
            sockets = [str(x) for x in unreal.AnimPoseExtensions.get_socket_names(first_pose)]
            if 'bones' not in REPORT:
                REPORT['bones'] = bones
                REPORT['sockets'] = {n: xyz(unreal.AnimPoseExtensions.get_socket_pose(
                    first_pose, n, unreal.AnimPoseSpaces.WORLD).translation) for n in sockets}
            sample_names = [x for x in ['root', 'hand_l', 'hand_r', 'weapon_l', 'weapon_r',
                                       'FX_Trail_L_01', 'FX_Trail_L_02', 'FX_Trail_R_01', 'FX_Trail_R_02']
                            if x in bones or x in sockets]
            row['samples'] = []
            count = max(1, int(math.ceil(length * 30)))
            for index in range(count + 1):
                t = min(length, index / 30.)
                pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, t, options)
                sample = {'time': round(t, 6)}
                for bone in sample_names:
                    getter = unreal.AnimPoseExtensions.get_socket_pose if bone in sockets else unreal.AnimPoseExtensions.get_bone_pose
                    sample[bone] = xyz(getter(pose, bone, unreal.AnimPoseSpaces.WORLD).translation)
                row['samples'].append(sample)
            row['net_root_cm'] = [round(b - a, 3) for a, b in zip(
                row['samples'][0]['root'], row['samples'][-1]['root'])]
        except Exception:
            row['pose_error'] = traceback.format_exc()
        REPORT['animations'].append(row)
    REPORT['vendor_montages'] = []
    for n in ['Primary_A_Montage', 'Primary_B_Montage', 'Primary_C_Montage', 'Primary_D_Montage']:
        m = unreal.load_asset(ROOT + '/Animations/' + n)
        if m:
            REPORT['vendor_montages'].append({'name': n, 'length': float(m.get_editor_property('sequence_length')),
                 'slots': [str(x.get_editor_property('slot_name')) for x in m.get_editor_property('slot_anim_tracks')],
                 'notifies': events(m)})
    levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    levels.load_level('/Game/Samurai3C/Maps/L_SamuraiMovement')
    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    REPORT['map_actors'] = []
    for a in actors:
        cls, label = a.get_class().get_name(), a.get_actor_label()
        if any(s in (cls + ' ' + label).lower() for s in ['playerstart', 'training', 'target', 'navmesh', 'recast', 'floor', 'samurai', 'block']):
            origin, extents = a.get_actor_bounds(False)
            REPORT['map_actors'].append({'class': cls, 'label': label,
                'location': xyz(a.get_actor_location()), 'rotation': str(a.get_actor_rotation()),
                'bounds_origin': xyz(origin), 'bounds_extents': xyz(extents)})
    REPORT['status'] = 'complete'
    unreal.log('SAMURAI_BORIS_AUDIT_COMPLETE')
except Exception:
    REPORT['status'] = 'failed'
    REPORT['error'] = traceback.format_exc()
    raise
finally:
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
