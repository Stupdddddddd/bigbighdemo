"""Read-only source-asset inventory and 60 Hz complete bone-position audition.

No asset/map is changed. Outputs are diagnostics under Saved/CodexEnemy/Audition.
Static capsule proximity is a screening aid, not a claim of a gameplay hit.
"""
import json
import math
import os
import traceback
import unreal

BORIS = '/Game/ParagonBoris/Characters/Heroes/Boris'
PLAYER = '/Game/GhostSamurai_Bundle/GhostSamurai'
PRESENTATION = '-samuraiborisauditionpresentation' in unreal.SystemLibrary.get_command_line().lower().split()
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'PresentationAudition' if PRESENTATION else 'Audition')
os.makedirs(os.path.join(OUT, 'Trajectories'), exist_ok=True)
report = {'status': 'starting', 'source_sequences': [], 'auditions': [], 'sample_rate': 60,
          'scope': 'Read-only source poses; static capsule proximity does not validate gameplay damage.'}
choices = [(n, BORIS + '/Animations/' + n, BORIS + '/Meshes/Boris')
           for n in ['RMB', 'Ultimate', 'Primary_D', 'Knockback_Bwd', 'Knockback_Fwd',
                     'Q_Tracker_Ability', 'Q_Tracker_Ability_Success', 'E_Forage_Ability', 'E_Inject_Ability']]
choices += [(n, PLAYER + '/Katana/Apose/Hit/Inplace/' + n, PLAYER + '/Character/Mesh/SK_GhostSamurai')
            for n in ['GhostSamurai_APose_Large_Hit_1_Inplace', 'GhostSamurai_APose_Large_Hit_2_Inplace', 'GhostSamurai_APose_Large_Hit_Inplace']]
if PRESENTATION:
    choices = [(n, BORIS + '/Animations/' + n, BORIS + '/Meshes/Boris')
               for n in ['Primary_C', 'Primary_D', 'RMB', 'Jump_Land', 'Jump_Land_Recovery', 'Ultimate']]


def xyz(v):
    return [round(float(v.x), 4), round(float(v.y), 4), round(float(v.z), 4)]


def metadata(clip):
    return {'name': clip.get_name(), 'path': clip.get_path_name(),
            'length': float(clip.get_editor_property('sequence_length')),
            'frames': unreal.AnimationLibrary.get_num_frames(clip),
            'additive_type': str(clip.get_editor_property('additive_anim_type')),
            'enable_root_motion': bool(clip.get_editor_property('enable_root_motion')),
            'skeleton': clip.get_editor_property('skeleton').get_path_name()}


try:
    for path in sorted(unreal.EditorAssetLibrary.list_assets(BORIS + '/Animations', True, False)):
        asset = unreal.load_asset(path)
        if isinstance(asset, unreal.AnimSequence):
            report['source_sequences'].append(metadata(asset))
    for name, path, mesh_path in choices:
        clip, mesh = unreal.load_asset(path), unreal.load_asset(mesh_path)
        if not isinstance(clip, unreal.AnimSequence) or not mesh:
            raise RuntimeError('Missing audition source ' + path)
        row = metadata(clip)
        options = unreal.AnimPoseEvaluationOptions()
        options.set_editor_property('optional_skeletal_mesh', mesh)
        options.set_editor_property('extract_root_motion', False)
        first = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, 0., options)
        bones = [str(x) for x in unreal.AnimPoseExtensions.get_bone_names(first)]
        sockets = [str(x) for x in unreal.AnimPoseExtensions.get_socket_names(first)]
        socket_names = [s for s in ['FX_Trail_L_02', 'FX_Trail_R_02'] if s in sockets]
        rotation_names = [b for b in ['root', 'pelvis', 'spine_01', 'spine_03', 'head', 'hand_l', 'hand_r', 'foot_l', 'foot_r'] if b in bones]
        samples = []
        count = int(math.ceil(row['length'] * 60.))
        for index in range(count + 1):
            t = min(row['length'], index / 60.)
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, t, options)
            transforms = [unreal.AnimPoseExtensions.get_bone_pose(pose, b, unreal.AnimPoseSpaces.WORLD) for b in bones]
            sample = {'time': round(t, 6), 'positions': [xyz(x.translation) for x in transforms],
                      'key_rotations': {b: [round(float(v), 5) for v in (transforms[bones.index(b)].rotation.x,
                                         transforms[bones.index(b)].rotation.y, transforms[bones.index(b)].rotation.z,
                                         transforms[bones.index(b)].rotation.w)] for b in rotation_names},
                      'sockets': {s: xyz(unreal.AnimPoseExtensions.get_socket_pose(pose, s, unreal.AnimPoseSpaces.WORLD).translation) for s in socket_names}}
            samples.append(sample)
        row['bone_count'] = len(bones)
        row['samples'] = len(samples)
        row['extents'] = {b: [[min(s['positions'][bones.index(b)][axis] for s in samples),
                              max(s['positions'][bones.index(b)][axis] for s in samples)] for axis in range(3)]
                          for b in rotation_names}
        if path.startswith(BORIS):
            row['static_capsule_proximity'] = {}
            for b, radius in [('hand_l', 18.), ('hand_r', 18.), ('FX_Trail_L_02', 10.), ('FX_Trail_R_02', 10.)]:
                row['static_capsule_proximity'][b] = {}
                for distance in [130., 150., 160., 180.]:
                    times = []
                    for sample in samples:
                        x, y, z = sample['positions'][bones.index(b)] if b in bones else sample['sockets'][b]
                        # Boris mesh faces +Y; the in-game mesh turns -90 degrees.
                        squared = (y - distance) ** 2 + x ** 2 + (z - max(34., min(150., z))) ** 2
                        if squared <= (34. + radius) ** 2:
                            times.append(sample['time'])
                    row['static_capsule_proximity'][b][str(int(distance))] = times
        destination = os.path.join(OUT, 'Trajectories', name + '.json')
        with open(destination, 'w', encoding='utf-8') as stream:
            json.dump({'metadata': row, 'bone_names': bones, 'samples': samples}, stream, separators=(',', ':'))
        row['trajectory_file'] = os.path.abspath(destination)
        report['auditions'].append(row)
        unreal.log('BORIS_AUDITION_AUDITED ' + name + ' ' + str(row['samples']) + ' frames')
    report['status'] = 'complete'
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    with open(os.path.join(OUT, 'boris-audition-index.json'), 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
