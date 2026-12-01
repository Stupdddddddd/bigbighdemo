"""Read-only GhostSamurai launch/down/get-up source audition; never saves assets."""
import json
import math
import os
import traceback
import unreal

BASE = '/Game/GhostSamurai_Bundle/GhostSamurai'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'LowGrabAudition')
REPORT = {'status': 'starting', 'sample_rate': 60, 'scope': 'Raw source pose audit; not gameplay evidence.', 'clips': []}
NAMES = ['Hit_Up', 'Hit_Up_Loop', 'Hit_Up_GetUP', 'Air_Hit', 'Air__DownLoop',
         'Falldown_F_Start', 'Falldown_F_Loop', 'Falldown_F_End']


def transform(t):
    return {'translation': [float(t.translation.x), float(t.translation.y), float(t.translation.z)],
            'rotation_xyzw': [float(t.rotation.x), float(t.rotation.y), float(t.rotation.z), float(t.rotation.w)],
            'scale': [float(t.scale3d.x), float(t.scale3d.y), float(t.scale3d.z)]}


try:
    mesh = unreal.load_asset(BASE + '/Character/Mesh/SK_GhostSamurai')
    if not mesh:
        raise RuntimeError('Missing actual player mesh')
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('optional_skeletal_mesh', mesh)
    options.set_editor_property('evaluation_type', unreal.AnimDataEvalType.SOURCE)
    options.set_editor_property('should_retarget', False)
    options.set_editor_property('extract_root_motion', False)
    options.set_editor_property('incorporate_root_motion_into_pose', True)
    for folder, suffix in [('Inplace', 'Inplace'), ('Root', 'Root')]:
        for stem in NAMES:
            # Vendor's Inplace Falldown loop is misleadingly suffixed Root.
            actual_suffix = 'Root' if folder == 'Inplace' and stem == 'Falldown_F_Loop' else suffix
            path = BASE + '/Katana/Apose/Hit/' + folder + '/GhostSamurai_APose_' + stem + '_' + actual_suffix
            clip = unreal.load_asset(path)
            if not isinstance(clip, unreal.AnimSequence):
                raise RuntimeError('Missing candidate: ' + path)
            length = float(clip.get_editor_property('sequence_length'))
            first = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, 0., options)
            available = [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(first)]
            actual_names = {b.lower(): b for b in available}
            names = [b for b in ['root', 'pelvis', 'spine_01', 'spine_03', 'head', 'foot_l', 'foot_r'] if b in actual_names]
            samples = []
            for frame in range(int(math.ceil(length * 60.)) + 1):
                seconds = min(length, frame / 60.)
                pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, seconds, options)
                samples.append({'time': seconds,
                    'local': {b: transform(unreal.AnimPoseExtensions.get_bone_pose(pose, actual_names[b], unreal.AnimPoseSpaces.LOCAL)) for b in names},
                    'component': {b: transform(unreal.AnimPoseExtensions.get_bone_pose(pose, actual_names[b], unreal.AnimPoseSpaces.WORLD)) for b in names}})
            row = {'path': clip.get_path_name(), 'length': length, 'bone_names': available,
                'skeleton': clip.get_editor_property('skeleton').get_path_name(),
                'frames': unreal.AnimationLibrary.get_num_frames(clip),
                'enable_root_motion': bool(clip.get_editor_property('enable_root_motion')),
                'force_root_lock': bool(clip.get_editor_property('force_root_lock')),
                'additive_type': str(clip.get_editor_property('additive_anim_type')),
                'float_curves': [str(n) for n in unreal.AnimationLibrary.get_animation_curve_names(clip, unreal.RawCurveTrackTypes.RCT_FLOAT)],
                'extents': {b: [[min(s['component'][b]['translation'][i] for s in samples), max(s['component'][b]['translation'][i] for s in samples)] for i in range(3)] for b in names},
                'key_samples': [min(samples, key=lambda s: abs(s['time'] - t)) for t in sorted(set([0., .1, .2, .3, .4, .5, length*.5, length*.75, length]))],
                'samples': samples}
            REPORT['clips'].append(row)
            unreal.log('LOWGRAB_REACTION_AUDIT ' + clip.get_name() + ' length=' + str(length))
    REPORT['status'] = 'complete'
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, 'player-reactions.json'), 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, indent=2)
