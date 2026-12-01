"""Read-only source-pose foot-contact audit. No asset writes or flag changes.

Run with UnrealEditor-Cmd -run=pythonscript -script=<forward/slash/path>.
Shared normalized samples permit comparing the existing four jog loops without
assuming that phase zero has the same planted foot in every animation.
"""
import json
import math
import os
import traceback
import unreal

BASE = '/Game/ParagonBoris/Characters/Heroes/Boris'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'boris-locomotion-assets.json')
NAMES = ['Idle', 'Jog_Fwd', 'Jog_Right', 'Jog_Bwd', 'Jog_Left']
STEPS = 240
REPORT = {'status': 'starting', 'normalized_intervals': STEPS, 'sequences': [],
          'method': 'Original SOURCE pose, retarget/root extraction disabled. Positions are mesh component cm. Contact labels are height screening, not physical IK/contact proof.'}


def position(pose, name):
    value = unreal.AnimPoseExtensions.get_bone_pose(pose, name, unreal.AnimPoseSpaces.WORLD).translation
    return [round(float(value.x), 5), round(float(value.y), 5), round(float(value.z), 5)]


def intervals(samples, side, threshold):
    result, start = [], None
    for row in samples:
        active = row['toe_min_z'][side] <= threshold
        if active and start is None:
            start = row['phase']
        if not active and start is not None:
            result.append([start, row['phase']])
            start = None
    if start is not None:
        result.append([start, 1.])
    return result


try:
    mesh = unreal.load_asset(BASE + '/Meshes/Boris')
    if not mesh:
        raise RuntimeError('Boris source mesh missing')
    options = unreal.AnimPoseEvaluationOptions()
    for key, value in [('optional_skeletal_mesh', mesh), ('evaluation_type', unreal.AnimDataEvalType.SOURCE),
                       ('should_retarget', False), ('extract_root_motion', False),
                       ('incorporate_root_motion_into_pose', True)]:
        options.set_editor_property(key, value)
    for name in NAMES:
        sequence = unreal.load_asset(BASE + '/Animations/' + name)
        if not isinstance(sequence, unreal.AnimSequence):
            raise RuntimeError('Source sequence missing: ' + name)
        length = float(sequence.get_editor_property('sequence_length'))
        pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(sequence, 0., options)
        names = [str(n) for n in unreal.AnimPoseExtensions.get_bone_names(pose)]
        bones = ['root', 'pelvis', 'foot_l', 'foot_r', 'ball_l', 'ball_r']
        bones += [n for n in names if 'toe' in n and not n.startswith('ik_')]
        samples = []
        for index in range(STEPS + 1):
            phase = index / STEPS
            pose = unreal.AnimPoseExtensions.get_anim_pose_at_time(sequence, length * phase, options)
            positions = {n: position(pose, n) for n in bones}
            toes = {side: min(v[2] for n, v in positions.items()
                              if ('toe' in n and ('_' + side) in n) or n == 'ball_' + side)
                    for side in ['l', 'r']}
            samples.append({'phase': phase, 'time': length * phase, 'positions': positions, 'toe_min_z': toes})
        toe_floor = {side: min(s['toe_min_z'][side] for s in samples) for side in ['l', 'r']}
        contact_threshold = {side: toe_floor[side] + 3. for side in ['l', 'r']}
        notifies = []
        for event in unreal.AnimationLibrary.get_animation_notify_events(sequence):
            notify, state = event.get_editor_property('notify'), event.get_editor_property('notify_state_class')
            notifies.append({'time': float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event)),
                             'name': str(event.get_editor_property('notify_name')),
                             'class': (notify or state).get_class().get_name() if (notify or state) else None})
        row = {'name': name, 'path': sequence.get_path_name(), 'length': length,
               'rate_scale': float(sequence.get_editor_property('rate_scale')),
               'root_motion': bool(sequence.get_editor_property('enable_root_motion')),
               'toe_floor_cm': toe_floor, 'contact_threshold_cm': contact_threshold,
               'near_floor_phase_intervals': {side: intervals(samples, side, contact_threshold[side]) for side in ['l', 'r']},
               'first': samples[0], 'last': samples[-1], 'notifies': notifies, 'samples': samples}
        REPORT['sequences'].append(row)
        unreal.log('BORIS_LOCOMOTION_AUDIT ' + name + ' ' + str(row['near_floor_phase_intervals']))
    # Compare both feet jointly at equal normalized phase and circular offsets.
    # This reports candidate alignment; it never changes runtime phase settings.
    jogs = REPORT['sequences'][1:]
    reference = jogs[0]['samples'][:-1]
    comparisons = []
    for row in jogs:
        samples = row['samples'][:-1]
        def error(shift):
            return sum((reference[i]['toe_min_z'][side] - samples[(i + shift) % STEPS]['toe_min_z'][side]) ** 2
                       for i in range(STEPS) for side in ['l', 'r']) / (2 * STEPS)
        best = min(range(STEPS), key=error)
        comparisons.append({'name': row['name'], 'reference': 'Jog_Fwd',
                            'same_phase_toe_height_rmse_cm': math.sqrt(error(0)),
                            'best_candidate_normalized_offset': best / STEPS,
                            'best_candidate_toe_height_rmse_cm': math.sqrt(error(best))})
    REPORT['phase_comparison'] = comparisons
    REPORT['status'] = 'complete'
except Exception:
    REPORT.update(status='failed', error=traceback.format_exc())
    raise
finally:
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(REPORT, stream, ensure_ascii=False, separators=(',', ':'))
