"""Read-only raw-pose/root audit for three unused fourth-strike candidates."""
import json
import math
from pathlib import Path
import traceback
import unreal

ROOT = '/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Attack/Root/'
NAMES = ('GhostSamurai_APose_SPAttack02_Root', 'GhostSamurai_APose_SPAttack03_Root',
         'GhostSamurai_APose_Attack01_4_Root')
OUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CodexCombat/just-finisher-scout.json'
report = {'status': 'started', 'method': 'Read-only raw AnimPose samples; source root motion incorporated.', 'clips': []}

def xyz(v):
    return [round(float(v.x), 5), round(float(v.y), 5), round(float(v.z), 5)]

try:
    options = unreal.AnimPoseEvaluationOptions()
    options.set_editor_property('evaluation_type', unreal.AnimDataEvalType.RAW)
    options.set_editor_property('extract_root_motion', False)
    options.set_editor_property('incorporate_root_motion_into_pose', True)
    options.set_editor_property('should_retarget', False)
    for name in NAMES:
        clip = unreal.load_asset(ROOT + name)
        assert isinstance(clip, unreal.AnimSequence), name
        duration = float(clip.get_editor_property('sequence_length'))
        count = int(unreal.AnimationLibrary.get_num_frames(clip))
        rows = []
        for frame in range(count + 1):
            t = duration * frame / count
            root = unreal.AnimationLibrary.get_bone_pose_for_time(clip, 'root', t, False)
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(clip, t, options)
            row = {'frame': frame, 'time': t, 'root_cm': xyz(root.translation)}
            for bone in ('pelvis', 'head', 'hand_r', 'hand_l', 'katana_r', 'foot_l', 'foot_r'):
                transform = unreal.AnimPoseExtensions.get_bone_pose(pose, bone, unreal.AnimPoseSpaces.WORLD)
                row[bone + '_component_cm'] = xyz(transform.translation)
                if bone == 'katana_r':
                    row['blade_base_component_cm'] = xyz(unreal.MathLibrary.transform_location(transform, unreal.Vector(0, 5, 0)))
                    row['blade_tip_component_cm'] = xyz(unreal.MathLibrary.transform_location(transform, unreal.Vector(0, 96, 0)))
            if rows:
                row['tip_speed_cm_s'] = math.dist(row['blade_tip_component_cm'], rows[-1]['blade_tip_component_cm']) / (t - rows[-1]['time'])
            rows.append(row)
        report['clips'].append({'name': name, 'path': clip.get_path_name(), 'duration': duration,
                               'frames': count, 'skeleton': clip.get_editor_property('skeleton').get_path_name(),
                               'root_enabled': bool(clip.get_editor_property('enable_root_motion')),
                               'root_end_delta_cm': [b-a for a,b in zip(rows[0]['root_cm'], rows[-1]['root_cm'])],
                               'root_z_range_cm': [min(r['root_cm'][2] for r in rows), max(r['root_cm'][2] for r in rows)],
                               'samples': rows})
    report['status'] = 'passed'
except Exception:
    report.update(status='failed', error=traceback.format_exc())
    raise
finally:
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')
    unreal.log('Just finisher scout: ' + str(OUT))
