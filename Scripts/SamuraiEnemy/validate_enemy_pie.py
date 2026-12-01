"""Observe the authored Boris arena in rendered PIE using real mapped input.

No actors are spawned/moved, attacks requested, poses replaced, or health changed.
The uninterrupted run checks autonomous perception/navigation/selection and real
damage/blocking. Visual readbacks happen after behavior checks. Single-image
modes finish immediately; BossFSM captures three real phases with a temporary
capture-only world frame limit, so readback cost cannot skip a short phase.
"""
import json
import math
import os
import shutil
import statistics
import struct
import time
import traceback
import unreal

args = unreal.SystemLibrary.get_command_line().lower().split()
if '-samuraienemypievalidate' not in args:
    raise RuntimeError('Use RunEnemyPIEValidation.ps1; this script closes its dedicated editor.')
RETIRED = {'-samuraienemypressure', '-samuraienemyrootmotionai', '-samuraienemycapturerootmotionai', '-samuraienemyleapvisibility'}
if RETIRED.intersection(args):
    raise RuntimeError('Legacy immediate-pressure / fixed-burst / forced-signature assertions are retired. Use -BossFSM or -CaptureBossFSM; physical attack/defense tests remain independent.')
CAPTURE_BOSS_FSM = '-samuraienemycapturebossfsm' in args
BOSS_FSM = '-samuraienemybossfsm' in args or CAPTURE_BOSS_FSM
CAPTURE_ROOT_AI = '-samuraienemycapturerootmotionai' in args
CAPTURE_LOW_AIR = '-samuraienemycapturelowgrabair' in args
CAPTURE_LOW_DOWN = '-samuraienemycapturelowgrabdown' in args
CAPTURE_LOW = CAPTURE_LOW_AIR or CAPTURE_LOW_DOWN
POUNCE_IMPACT = '-samuraienemypounceimpact' in args
LOW_GRAB_IMPACT = '-samuraienemylowgrabimpact' in args or CAPTURE_LOW or POUNCE_IMPACT
IMPACT_MOVE_NAME = 'DA_Boris_Pounce' if POUNCE_IMPACT else 'DA_Boris_LowGrab'
CAPTURE = '-samuraienemypiecapture' in args and not CAPTURE_ROOT_AI and not CAPTURE_LOW and not CAPTURE_BOSS_FSM
CAPTURE_IMPACT = '-samuraienemypiecaptureimpact' in args
AUDIO_ENABLED = '-nosound' not in args
LIFECYCLE = '-samuraienemynavigationlifecycle' in args
TAP_PARRY = '-samuraienemytapparry' in args
TURNING = '-samuraienemyturning' in args
PRESSURE = '-samuraienemypressure' in args
ROOT_MOTION_AI = '-samuraienemyrootmotionai' in args
LEAP_VISIBILITY = '-samuraienemyleapvisibility' in args
RAPID_GUARD = '-samuraienemyrapidguard' in args
CAPTURE_STRONG = '-samuraienemycapturestronghit' in args
CAPTURE_TAP = '-samuraienemycapturetapreaction' in args
if sum((CAPTURE, LIFECYCLE, TAP_PARRY, TURNING, PRESSURE, ROOT_MOTION_AI, LEAP_VISIBILITY, LOW_GRAB_IMPACT, RAPID_GUARD, BOSS_FSM)) > 1:
    raise RuntimeError('Each capture/gameplay mode is an independent PIE run.')
if CAPTURE_ROOT_AI and (not ROOT_MOTION_AI or '-samuraienemypiecapture' not in args):
    raise RuntimeError('Root-motion AI capture requires its behavior mode and native PIE capture permission.')
if CAPTURE_LOW and ('-samuraienemypiecapture' not in args or (CAPTURE_LOW_AIR and CAPTURE_LOW_DOWN)):
    raise RuntimeError('Each LowGrab capture needs its own independent native PIE capture permission.')
if CAPTURE_STRONG and (not CAPTURE or CAPTURE_IMPACT):
    raise RuntimeError('Strong-hit capture needs its own native PIE capture permission.')
if CAPTURE_TAP and (not CAPTURE or CAPTURE_IMPACT or CAPTURE_STRONG):
    raise RuntimeError('Tap-reaction capture needs its own independent native PIE capture permission.')
if CAPTURE_IMPACT and not CAPTURE:
    raise RuntimeError('Impact capture also needs the native -SamuraiEnemyPIECapture permission.')
MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
DIRECTORY = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy')
RUN_NAME = 'enemy-pie-capture-impact' if CAPTURE_IMPACT else ('enemy-pie-turning' if TURNING else ('enemy-pie-tap-parry' if TAP_PARRY else ('enemy-pie-navigation' if LIFECYCLE else ('enemy-pie-capture' if CAPTURE else 'enemy-pie'))))
if PRESSURE:
    RUN_NAME = 'enemy-pie-pressure'
elif BOSS_FSM:
    RUN_NAME = 'enemy-pie-capture-boss-fsm' if CAPTURE_BOSS_FSM else 'enemy-pie-boss-fsm'
elif LOW_GRAB_IMPACT:
    RUN_NAME = 'enemy-pie-pounce-impact' if POUNCE_IMPACT else ('enemy-pie-capture-low-grab-air' if CAPTURE_LOW_AIR else ('enemy-pie-capture-low-grab-down' if CAPTURE_LOW_DOWN else 'enemy-pie-low-grab-impact'))
elif LEAP_VISIBILITY:
    RUN_NAME = 'enemy-pie-leap-visibility'
elif ROOT_MOTION_AI:
    RUN_NAME = 'enemy-pie-capture-root-motion-ai' if CAPTURE_ROOT_AI else 'enemy-pie-root-motion-ai'
elif RAPID_GUARD:
    RUN_NAME = 'enemy-pie-rapid-guard'
elif CAPTURE_STRONG:
    RUN_NAME = 'enemy-pie-capture-strong-hit'
elif CAPTURE_TAP:
    RUN_NAME = 'enemy-pie-capture-tap-reaction'
OUTPUT = os.path.join(DIRECTORY, RUN_NAME + '.json')
IMAGE = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisIncomingDamageImpact.png' if CAPTURE_IMPACT else 'BorisAutonomousAttack.png'))
if CAPTURE_STRONG:
    IMAGE = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisStrongHit.png'))
elif CAPTURE_TAP:
    IMAGE = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisTapParryReaction.png'))
elif CAPTURE_ROOT_AI:
    IMAGE = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), 'Screenshots', 'BorisRootMotionStrafe.png'))
elif CAPTURE_LOW:
    IMAGE = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisLowGrabAir.png' if CAPTURE_LOW_AIR else 'BorisLowGrabDown.png'))
os.makedirs(os.path.dirname(IMAGE), exist_ok=True)
report = {'status': 'starting', 'map': MAP, 'capture': CAPTURE or CAPTURE_ROOT_AI or CAPTURE_LOW or CAPTURE_BOSS_FSM, 'navigation_lifecycle': LIFECYCLE, 'tap_parry': TAP_PARRY, 'checks': [], 'events': [], 'samples': [],
          'method': 'Authored arena PIE; autonomous enemy; mapped S/D/W/LeftShift movement' if LIFECYCLE else 'Authored arena PIE; autonomous enemy; player uses mapped MiddleMouseButton/RMB only',
          'scope': 'Real input navigation/disengage/reacquire lifecycle' if LIFECYCLE else ('Independent rendered capture only' if CAPTURE else 'Uninterrupted gameplay validation'),
          'captures': [], 'audio_enabled': AUDIO_ENABLED, 'capture_impact': CAPTURE_IMPACT, 'feedback_samples': [], 'input_events': []}
if TAP_PARRY or CAPTURE_TAP:
    report.update(method='Autonomous authored enemy; real mapped MMB lock and repeated RMB press/release only',
                  scope='Actual tap contacts covering every move; real forward/backward spacing exposes authored close and gap-closer ranges', tap_contacts=[], tap_presses=[], tap_spacing_frames=[])
    if CAPTURE_TAP:
        report.update(scope='One real tap contact followed by an independent rendered recoil/reaction capture', capture_tap_reaction=True)
if TURNING:
    report.update(method='Authored arena with real MMB lock, held RMB and mapped D/W movement; no actor or health edits',
                  scope='Per-frame body/control yaw, smooth tracking and attack commitment while the player circles', turning=True, turning_frames=[])
if PRESSURE or ROOT_MOTION_AI or LEAP_VISIBILITY or LOW_GRAB_IMPACT or BOSS_FSM:
    report.update(method='Autonomous authored enemy against a player using real MMB lock and held RMB without movement input',
                  scope='Far/Approach/Melee transitions and continuous legal near-range attacks', pressure=True,
                  pressure_frames=[], pressure_move_starts=[], pressure_contacts=[])
if BOSS_FSM:
    report.update(method='Autonomous layered Boss FSM; mapped MMB/RMB/W/S/D/Shift/LMB only; no actor, health or AI overrides',
                  scope='Legal distance selection, committed execution, authored recovery, real punish contact, contextual orbit and tap interruption',
                  boss_fsm=True, boss_frames=[], boss_ends=[], boss_orbits=[], boss_punish_attempts=[], boss_tap_presses=[], boss_captures=[])
if LEAP_VISIBILITY:
    report.update(method='Autonomous AI with real MMB lock, short A/D/W steps and repeated RMB edges; no enemy actions requested',
                  scope='Early and recurring LeapSlam under ordinary movement/guard input, with actual range/cooldown and plan stability',
                  leap_visibility=True, leap_visibility_frames=[], leap_visual_samples=[])
if LOW_GRAB_IMPACT:
    report.update(method='Autonomous LowGrab; mapped MMB/RMB and real backward spacing before commitments; no actor/health/action edits',
                  scope='Independent actual airborne/downed rendered capture' if CAPTURE_LOW else 'Held LowGrab 200cm block recoil, then real unguarded launch/landing/get-up/input recovery',
                  low_grab_impact=True, low_grab_frames=[])
    report['tested_impact_move'] = IMPACT_MOVE_NAME
if ROOT_MOTION_AI:
    report.update(method='Autonomous rendered arena; real MMB/RMB/S spacing, then W+Shift to interrupt a later orbit; no actor/health edits',
                  scope='Per-move starting range, real attack root motion, faster evaluated locomotion and finite boss orbits',
                  root_motion_ai=True, root_attack_motion=[], root_orbits=[], root_close_attempts=[])
    if CAPTURE_ROOT_AI:
        report.update(capture_root_motion_ai=True, scope='Complete unchanged behavior checks, then one independent stable-orbit viewport readback')
if RAPID_GUARD:
    report.update(method='Real mapped MMB and repeated RMB press/release; then a deliberate unguarded real contact',
                  scope='Protected action reuse, continuous rendered guard pose, immediate defense release and actual health loss',
                  rapid_guard=True, rapid_guard_frames=[], rapid_guard_edges=[], rapid_guard_reuse_checks=[],
                  rapid_guard_expired_restart_checks=[], rapid_guard_action_clocks={})
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
started = time.monotonic()
handle = None
stage = 'load'
world = pc = player = enemy = ai = attacks = combat = camera = manager = feedback = None
held_keys = set()
releases = {}
previous_state = None
previous_serial = 0
initial_health = 0.
initial_enemy_health = 0.
health_after_first_hit = None
guard_established_health = None
guard_damage_count = 0
initial_enemy_location = None
initial_player_location = None
first_move_time = None
first_damage_time = None
observed_states = set()
observed_moves = {}
maximum_travel = 0.
minimum_distance = float('inf')
saw_target = saw_chase = saw_nav_moving = saw_valid_path = saw_attack_pose = False
guard_requested = False
immersive = False
last_sample = -1.
lock_attempted = False
obstacle_route = None
navigation_stage = 'watch_chase'
navigation_stage_started = 0.
saw_return_home = False
saw_target_cleared = False
escape_location = None
home_idle_location = None
tap_pressed_serial = -1
tap_pending = None
tap_previous_count = 0
tap_previous_contacts = 0
tap_released_at = -1.
tap_saw_player_window = False
tap_capture_contact = None
turning_started_at = None
turning_input_stage = None
feedback_seen = {'audio_playing': False, 'visuals': False, 'camera_offset': False, 'camera_rotation': False, 'hit_stop': False}
pressure_guard_started = False
pressure_previous_serial = -1
pressure_previous_contacts = 0
move_specs = {}
selectable_moves = set()
tap_contact_goal = 8
rapid_started = rapid_next_edge = rapid_open_health = rapid_damage_time = None
rapid_stage = 'chatter'
rapid_pending_input = None
rapid_rmb_key = None
rapid_last_edge = -1.
strong_capture_started = None
strong_capture_move = None
strong_capture_initial_position = None
strong_capture_serial = None
root_current_orbit = root_close_attempt = None
root_last_frame = None
root_capture_validation_ready = False
root_capture_orbit = None
leap_visibility_started = None
leap_idle_foot_height = None
low_phase = 'await_damage_move' if CAPTURE_LOW else 'await_block'
low_previous_blocks = 0
low_block = low_release = low_damage = low_recovery = None
low_target_move = None
low_stage_seen_at = {}
boss_stage = 'observe'
boss_last_end_count = 0
boss_orbit = boss_punish = boss_tap = None
boss_last_tap = 0
boss_validation_ready = False
boss_capture_serial = None
boss_capture_phases = set()
boss_capture_started = None
boss_capture_world_settings = None
boss_commit_probe = None
tap_spacing = low_spacing = False
tap_spacing_target = None
tap_spacing_key = None
boss_spacing_target = None


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def now():
    return float(unreal.GameplayStatics.get_time_seconds(world))


def health():
    return float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def command(text):
    unreal.SystemLibrary.execute_console_command(world, text, pc)


def key(name, pressed):
    if pressed and name not in held_keys:
        command('Input.+key ' + name)
        held_keys.add(name)
        report['input_events'].append({'time': now(), 'key': name, 'pressed': True})
    elif not pressed and name in held_keys:
        command('Input.-key ' + name)
        held_keys.remove(name)
        report['input_events'].append({'time': now(), 'key': name, 'pressed': False})


def read_move_spec(move):
    hits, precision = [], []
    for event in unreal.AnimationLibrary.get_animation_notify_events(move.montage):
        state = event.get_editor_property('notify_state_class')
        if not state:
            continue
        start = float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event))
        end = start + float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))
        if state.get_class().get_name() == 'SamuraiEnemyHitWindow':
            hits.append([start, end])
        elif state.get_class().get_name() == 'SamuraiEnemyPrecisionParryWindow':
            precision.append([start, end])
    taps = [[a - .25 * (b - a), b + .25 * (b - a)] for a, b in precision]
    intersections = [[max(a, c), min(b, d)] for a, b in hits for c, d in taps if max(a, c) < min(b, d)]
    intersections.sort()
    return {'name': move.get_name(), 'montage': move.montage.get_path_name(),
            'rate': float(move.play_rate) * float(move.montage.get_editor_property('rate_scale')),
            'length': float(move.montage.get_editor_property('sequence_length')),
            'min_range': float(move.min_range), 'max_range': float(move.max_range), 'cooldown': float(move.cooldown), 'damage': float(move.damage),
            'preferred_range': float(move.preferred_range), 'uses_authored_root_motion': bool(move.uses_authored_root_motion),
            'role': str(move.role).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', ''),
            'post_recovery': float(move.post_attack_recovery_seconds), 'prefer_orbit': bool(move.prefer_orbit_after_finish),
            'tracking_end': float(move.tracking_end_time),
            'signature_move': bool(move.signature_move), 'max_ready_move_skips': int(move.max_ready_move_skips),
            'block_recoil_distance': float(move.block_recoil_distance), 'block_recoil_seconds': float(move.block_recoil_seconds),
            'root_min_forward': float(move.root_motion_min_forward), 'root_max_forward': float(move.root_motion_max_forward),
            'scale_root_motion_to_target': bool(move.scale_root_motion_to_target),
            'root_motion_stand_off': float(move.root_motion_target_stand_off),
            'hit_windows': hits, 'precision_windows': precision, 'tap_windows': taps,
            'first_tap_contact_interval': intersections[0] if intersections else None}


def has_move_coverage(names):
    return selectable_moves.issubset(set(names))


def has_close_role_coverage(names):
    available = {s['role'] for n, s in move_specs.items() if n in selectable_moves and s['role'] != 'GAPCLOSER'}
    return available.issubset({move_specs[n]['role'] for n in names})


def no_movement_input():
    return all(r['key'] in ('MiddleMouseButton', 'RightMouseButton') for r in report['input_events'])


def player_recoil_sample():
    return {'player_position': xyz(player.get_actor_location()), 'block_recoil_count': int(combat.block_recoil_count),
            'block_recoil_active': combat.is_block_recoil_active(), 'walking': player.character_movement.is_moving_on_ground(),
            'movement_input_magnitude': float(combat.get_movement_intent_magnitude())}


def pulse(name):
    key(name, True)
    releases[name] = now() + .08


def check(passed, label, **details):
    if POUNCE_IMPACT:
        label = label.replace('LowGrab', 'Pounce')
    report['checks'].append(dict(passed=bool(passed), label=label, **details))


def feedback_snapshot():
    rotation = camera.incoming_hit_render_rotation
    return {'time': now(), 'assets_ready': bool(feedback.assets_ready), 'audio_playing': bool(feedback.audio_playing),
            'active_visual_count': int(feedback.active_visual_count), 'damage_feedbacks': int(feedback.damage_feedback_count),
            'block_feedbacks': int(feedback.block_feedback_count), 'tap_feedbacks': int(feedback.tap_feedback_count),
            'confirmed_contacts': int(feedback.confirmed_contact_count), 'sound_requests': int(feedback.sound_request_count),
            'hit_stop_count': int(feedback.hit_stop_count), 'hit_stop_restore_count': int(feedback.hit_stop_restore_count),
            'hit_stop_active': bool(feedback.hit_stop_active), 'camera_feedback_count': int(camera.incoming_hit_feedback_count),
            'camera_offset': xyz(camera.incoming_hit_offset), 'camera_render_rotation': [rotation.pitch, rotation.yaw, rotation.roll],
            'last_contact_point': xyz(feedback.last_contact_point), 'last_contact_kind': str(feedback.last_contact_kind)}


def observe_feedback():
    row = feedback_snapshot()
    rows = report['feedback_samples']
    if rows and row['time'] <= rows[-1]['time'] + .0001:
        return
    rows.append(row)
    feedback_seen['audio_playing'] |= row['audio_playing']
    feedback_seen['visuals'] |= row['active_visual_count'] > 0
    feedback_seen['camera_offset'] |= math.dist(row['camera_offset'], [0., 0., 0.]) > .001
    feedback_seen['camera_rotation'] |= max(abs(v) for v in row['camera_render_rotation']) > .001
    feedback_seen['hit_stop'] |= row['hit_stop_active']


def validate_incoming_feedback(tap=False):
    row = feedback_snapshot()
    report.update(feedback_final=row, feedback_observed=dict(feedback_seen))
    check(row['assets_ready'], 'Incoming-contact visual and audio assets are ready')
    check(feedback_seen['visuals'] and feedback_seen['camera_offset'] and feedback_seen['camera_rotation'],
          'Real contacts produced active visuals and actual camera translation/rotation', observed=dict(feedback_seen))
    check(row['camera_feedback_count'] == row['confirmed_contacts'] == row['sound_requests'],
          'Each confirmed incoming contact emits one camera and sound request', feedback=row)
    if AUDIO_ENABLED:
        check(feedback_seen['audio_playing'], 'Audio-enabled run observes the actual incoming-hit AudioComponent playing')
    if tap:
        check(row['tap_feedbacks'] == combat.tap_parry_count and row['tap_feedbacks'] >= 8
              and row['damage_feedbacks'] == 0 and row['block_feedbacks'] == 0,
              'Each genuine tap parry emits exactly one tap response with no damage/block response')
        check(row['hit_stop_count'] == 0 and row['hit_stop_restore_count'] == 0 and not row['hit_stop_active'],
              'Tap feedback never starts the damage-only hit stop or touches Counter timing')
    else:
        check(row['damage_feedbacks'] == guard_damage_count and guard_damage_count >= 1
              and row['block_feedbacks'] == combat.block_hit_count and row['block_feedbacks'] > 0,
              'Initial real damage reactions and later established-guard block feedback match actual contacts')
        check(row['hit_stop_count'] == row['damage_feedbacks'] == row['hit_stop_restore_count']
              and not row['hit_stop_active'] and feedback_seen['hit_stop'],
              'Each genuine damaging contact briefly slows and restores its own montage lease')


def projection(point):
    location, rotation = manager.get_camera_location(), manager.get_camera_rotation()
    forward = xyz(unreal.MathLibrary.get_forward_vector(rotation))
    right = xyz(unreal.MathLibrary.get_right_vector(rotation))
    up = xyz(unreal.MathLibrary.get_up_vector(rotation))
    delta = [a - b for a, b in zip(xyz(point), xyz(location))]
    dot = lambda axis: sum(a * b for a, b in zip(delta, axis))
    depth = dot(forward)
    width, height = pc.get_viewport_size()
    tan_h = math.tan(math.radians(manager.get_fov_angle() * .5))
    tan_v = tan_h / (float(width) / max(1, height))
    x, y = dot(right) / max(.001, depth * tan_h), dot(up) / max(.001, depth * tan_v)
    return {'x': x, 'y': y, 'depth': depth, 'inside': depth > 1 and abs(x) < 1.04 and abs(y) < 1.04}


def snapshot():
    move = attacks.get_current_move()
    return {'time': now(), 'enemy_state': str(enemy.state), 'enemy_position': xyz(enemy.get_actor_location()),
            'enemy_yaw': enemy.get_actor_rotation().yaw, 'perception_yaw': ai.get_control_rotation().yaw,
            'enemy_speed': enemy.get_velocity().length(), 'player_position': xyz(player.get_actor_location()),
            'player_health': health(), 'enemy_health': enemy.get_health(), 'attack_serial': attacks.attack_serial,
            'move': move.get_name() if move else None, 'montage_position': attacks.get_source_time(),
            'hit_window': attacks.is_hit_window_open(), 'precision_window': attacks.is_precision_parry_window_open(),
            'contacts': attacks.contact_count, 'confirmed_damage_hits': attacks.confirmed_hit_count,
            'last_contact_time': attacks.last_contact_source_time, 'last_contact_group': str(attacks.last_contact_group),
            'blocks': combat.block_hit_count, 'player_guarding': combat.is_guarding(),
            'player_defense_active': combat.is_guard_defense_active(), 'guard_protected': combat.is_guard_action_protected(),
            'guard_reuses': combat.protected_guard_reuse_count, 'block_recoil_count': combat.block_recoil_count,
            'block_recoil_active': combat.is_block_recoil_active(), 'player_walking': player.character_movement.is_moving_on_ground(),
            'player_tap_parries': combat.tap_parry_count, 'enemy_tap_parries': attacks.tap_parried_count,
            'tap_window': combat.is_tap_parry_window_open(), 'precision_defenses': combat.precision_defense_count,
            'counter_skills': combat.counter_skill_count, 'enemy_precision_parries': attacks.parried_count,
            'ai_selections': ai.move_selection_count, 'navigation_failures': ai.navigation_failures,
            'distance_band': str(ai.distance_band), 'distance_to_target': ai.distance_to_target, 'band_changes': ai.band_change_count,
            'encounter_state': enum_name(ai.encounter_state), 'combat_state': enum_name(ai.combat_state),
            'attack_phase': enum_name(attacks.get_attack_phase()), 'transition_reason': str(ai.last_transition_reason),
            'target_visible': bool(ai.is_combat_target_visible()), 'last_seen_location': xyz(ai.last_seen_location),
            'last_seen_time': float(ai.last_seen_time), 'transition_serial': int(ai.transition_serial),
            'move_status': str(ai.get_move_status()), 'ai_target_is_player': ai.get_combat_target() == player,
            'lock_target_is_enemy': camera.get_focus_target() == enemy}


def finish():
    global handle, boss_capture_world_settings
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    if boss_capture_world_settings is not None:
        timing = report['boss_capture_timing']
        boss_capture_world_settings.set_editor_property('max_undilated_frame_time', timing['original_max_undilated_frame_time'])
        timing['restored_max_undilated_frame_time'] = float(boss_capture_world_settings.get_editor_property('max_undilated_frame_time'))
        timing['restored_at'] = now()
        boss_capture_world_settings = None
    if world and pc:
        for name in list(held_keys):
            key(name, False)
        if immersive:
            command('LevelEditor.ToggleImmersive')
    report['failures'] = sum(not row['passed'] for row in report['checks'])
    if report['status'] != 'failed':
        report['status'] = 'passed' if report['failures'] == 0 else 'failed'
    with open(OUTPUT, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def capture():
    size = tuple(int(x) for x in pc.get_viewport_size())
    report['capture_sample'] = snapshot()
    report['capture_projection'] = {
        'player_head': projection(player.mesh.get_socket_location('head')),
        'player_foot': projection(player.mesh.get_socket_location('foot_l')),
        'enemy_head': projection(enemy.mesh.get_socket_location('head')),
        'enemy_foot': projection(enemy.mesh.get_socket_location('foot_l'))}
    check(all(p['inside'] for p in report['capture_projection'].values()),
          'Both actual skeletal characters are framed by the gameplay camera')
    if CAPTURE_LOW:
        validate_low_grab(capture_only=True)
    elif CAPTURE_ROOT_AI:
        anim = enemy.mesh.get_anim_instance()
        report['root_motion_capture'] = {'time': now(), 'orbit_age_seconds': now() - root_capture_orbit['time'],
            'orbit_index': int(ai.strafe_count), 'state': enum_name(enemy.state),
            'enemy_speed': enemy.get_velocity().length(), 'jog_rate': float(anim.current_jog_play_rate),
            'jog_weight': float(anim.current_jog_weight), 'direction': int(ai.strafe_direction),
            'actual_travel_cm': math.dist(xyz(enemy.get_actor_location())[:2], root_capture_orbit['position'][:2]),
            'checks_completed_at': report['behavior_checks_completed_at'], 'viewport_path': IMAGE}
        check(root_capture_validation_ready and ai.is_strafing() and enum_name(enemy.state) == 'STRAFE'
              and report['root_motion_capture']['orbit_age_seconds'] >= .15
              and enemy.get_velocity().length() > 100. and anim.current_jog_weight > .9
              and report['root_motion_capture']['actual_travel_cm'] > 15.
              and int(ai.strafe_direction) == root_capture_orbit['direction'] and not attacks.is_attacking(),
              'After all behavior checks, the captured live boss has physically strafed on one side for at least .15 seconds')
    elif CAPTURE_TAP:
        reaction = enemy.config.tap_parry_reaction
        anim = enemy.mesh.get_anim_instance()
        baseline = tap_capture_contact['enemy_position']
        defender = tap_capture_contact['player_position']
        away = [baseline[0] - defender[0], baseline[1] - defender[1]]
        length = max(.001, math.hypot(*away))
        delta = [enemy.get_actor_location().x - baseline[0], enemy.get_actor_location().y - baseline[1]]
        recoil = sum(a * d for a, d in zip(away, delta)) / length
        report['capture_feedback'] = feedback_snapshot()
        report['tap_reaction_capture'] = {'age_after_contact_seconds': now() - tap_capture_contact['time'],
            'contact': tap_capture_contact, 'reaction_montage': reaction.get_path_name() if reaction else None,
            'reaction_position': float(anim.montage_get_position(reaction)) if reaction else -1.,
            'enemy_recoil_away_cm': recoil, 'enemy_displacement_cm': math.hypot(*delta),
            'player_displacement_cm': math.dist(xyz(player.get_actor_location())[:2], defender[:2]),
            'player_block_recoils': int(combat.block_recoil_count), 'enemy_health': enemy.get_health(), 'player_health': health()}
        check(combat.tap_parry_count == attacks.tap_parried_count == attacks.contact_count == 1
              and tap_capture_contact['within_authored_tap_window'] and not attacks.is_attacking(),
              'One real mapped RMB tap cancels the autonomous physical strike')
        check(reaction is not None and anim.montage_is_playing(reaction)
              and anim.get_current_active_montage() == reaction and anim.montage_get_position(reaction) > .04,
              'Configured enemy TapParryReaction is actually playing on its rendered skeletal AnimInstance')
        check(recoil > 8. and enemy.character_movement.is_moving_on_ground(),
              'The enemy capsule has physically recoiled more than 8 cm away from the defender', distance_cm=recoil)
        check(abs(health() - initial_health) < .01 and abs(enemy.get_health() - initial_enemy_health) < .01
              and attacks.confirmed_hit_count == 0 and combat.block_hit_count == 0,
              'Successful tap leaves both actual GAS health values unchanged')
        check(combat.block_recoil_count == tap_capture_contact['player_block_recoils'] == 0
              and not combat.is_block_recoil_active() and report['tap_reaction_capture']['player_displacement_cm'] < 5.
              and combat.precision_defense_count == 0 and combat.counter_skill_count == 0,
              'The player is not recoiled and no precision Counter path is entered')
        check(no_movement_input() and ai.move_selection_count >= 1 and ai.get_combat_target() == player,
              'The visible recoil follows genuine autonomous combat and mapped lock/RMB input')
    elif CAPTURE_STRONG:
        report['capture_feedback'] = feedback_snapshot()
        report['strong_capture'] = {'move': strong_capture_move.get_name() if strong_capture_move else None,
                                   'reaction_count': int(feedback.strong_hit_reaction_count),
                                   'health_damage': initial_health - health(),
                                   'player_displacement_cm': math.dist(xyz(player.get_actor_location())[:2], strong_capture_initial_position[:2])}
        check(strong_capture_move is not None and feedback.is_strong_hit_reacting() and health() < initial_health,
              'Actual unguarded strong contact owns the rendered player reaction')
        check(player.mesh.get_anim_instance().get_current_active_montage() == strong_capture_move.impact_reaction_montage
              and not combat.can_move() and not combat.is_guard_defense_active(),
              'The live player FullBody reaction montage owns movement/input during capture')
        check(report['strong_capture']['player_displacement_cm'] > 5. and player.character_movement.is_moving_on_ground(),
              'The same real strong contact visibly recoils the grounded player')
    elif CAPTURE_IMPACT:
        report['capture_feedback'] = feedback_snapshot()
        report['impact_age_seconds'] = now() - first_damage_time if first_damage_time is not None else None
        report['capture_contact_projection'] = projection(feedback.last_contact_point)
        check(first_damage_time is not None and health() < initial_health and feedback.damage_feedback_count == 1
              and feedback.active_visual_count > 0 and report['capture_contact_projection']['inside'],
              'Capture contains active feedback at the real damaging contact point')
        check(ai.move_selection_count >= 1 and ai.get_combat_target() == player,
              'The captured damage came from an autonomously selected enemy strike')
        if AUDIO_ENABLED:
            check(feedback_seen['audio_playing'], 'Impact capture observed actual contact audio playback')
    else:
        check(attacks.is_attacking() and ai.move_selection_count >= 2 and ai.get_combat_target() == player,
              'Captured move was autonomously selected by the live AI')
    # The existing native helper restricts readback to Saved/CodexEnemy. Copy the
    # unchanged PNG to Saved/Screenshots for convenient inspection; no C++ change.
    readback_image = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisRootMotionStrafe.png')) if CAPTURE_ROOT_AI else IMAGE
    os.makedirs(os.path.dirname(readback_image), exist_ok=True)
    ok = unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, readback_image)
    check(ok, 'Direct readback captures the rendered PIE viewport')
    if not ok:
        raise RuntimeError('PIE viewport readback failed')
    if CAPTURE_ROOT_AI:
        shutil.copyfile(readback_image, IMAGE)
    with open(IMAGE, 'rb') as stream:
        header = stream.read(24)
    png = len(header) == 24 and header[:8] == b'\x89PNG\r\n\x1a\n' and header[12:16] == b'IHDR'
    actual_size = struct.unpack('>II', header[16:24]) if png else None
    check(png and actual_size == size and size[0] >= 600 and size[1] >= 300,
          'PNG dimensions match the actual game viewport', expected=list(size), actual=list(actual_size) if actual_size else None)
    report['captures'].append(IMAGE)
    finish()


def validate_behavior():
    report.update(observed_states=sorted(observed_states), observed_moves=observed_moves,
                  maximum_enemy_travel_cm=maximum_travel, minimum_player_distance_cm=minimum_distance,
                  initial_player_health=initial_health, first_damage_time=first_damage_time,
                  health_after_first_hit=health_after_first_hit, final_sample=snapshot())
    check(saw_target, 'Sight perception autonomously acquires the existing player')
    check(saw_chase and saw_nav_moving and maximum_travel > 500.,
          'AI path following moves the physical character from its authored spawn', travel_cm=maximum_travel)
    check(saw_valid_path, 'A complete Recast path exists between enemy and player')
    check(bool(obstacle_route and obstacle_route['valid_detour']),
          'Path query routes around the authored west obstacle; this is a query check, not a movement claim', path=obstacle_route)
    check(ai.navigation_failures == 0, 'Autonomous arena traversal reports no navigation failures', failures=ai.navigation_failures)
    check(minimum_distance < 230., 'Enemy reaches its configured melee distance', minimum_cm=minimum_distance)
    check(ai.move_selection_count >= 6 and has_close_role_coverage(observed_moves),
          'Stationary close combat selects pressure and finisher roles; dedicated moving-input tests cover gap closers', selections=ai.move_selection_count, moves=sorted(observed_moves))
    check(any('ATTACK' in s.upper() for s in observed_states)
          and any(s['encounter_state'] == 'ENGAGED' for s in report['samples']),
          'Live encounter enters engaged combat and executes actual attacks')
    check(saw_attack_pose, 'Attack montage advances on the live skeletal AnimInstance')
    check(first_damage_time is not None and health_after_first_hit < initial_health and attacks.confirmed_hit_count > 0,
          'An unguarded real palm/claw contact decreases player GAS health')
    check(combat.block_hit_count > 0 and combat.is_guarding(), 'Mapped RMB guards against subsequent genuine enemy contacts', blocks=combat.block_hit_count)
    check(guard_established_health is not None and abs(health() - guard_established_health) < .1,
          'Held guard preserves health once the real post-reaction guard becomes active', current=health(), guarded_start=guard_established_health)
    check(camera.get_focus_target() == enemy, 'Mapped middle mouse locks onto the real Boris enemy')
    check(no_movement_input() and combat.get_movement_intent_magnitude() < .001 and combat.block_recoil_count > 0
          and math.dist(xyz(player.get_actor_location())[:2], xyz(initial_player_location)[:2]) > 10.
          and player.character_movement.is_moving_on_ground(),
          'Without movement input, genuine blocked hits visibly push the grounded player back')
    check(not report['captures'], 'Uninterrupted gameplay pass performs no GPU readback')
    validate_incoming_feedback()
    finish()


def query_obstacle_detour():
    start = unreal.Vector(-1100, 700, 96)
    goal = unreal.Vector(-200, 700, 96)
    points = [xyz(p) for p in unreal.SamuraiEnemyAssetLibrary.query_navigation_path(world, start, goal, enemy)]
    length = sum(math.dist(a, b) for a, b in zip(points, points[1:]))
    return {'query_start': xyz(start), 'query_end': xyz(goal), 'points': points, 'length_cm': length,
            'valid_detour': bool(len(points) >= 3 and length > 950.)}


def angle_delta(value, previous):
    return (value - previous + 180.) % 360. - 180.


def enum_name(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper()


def capture_boss_sequence(t):
    global boss_capture_serial, boss_capture_phases, boss_capture_started, boss_capture_world_settings
    key('RightMouseButton', True)
    if boss_capture_started is None:
        # Behavior/cadence checks have already finished. Limit only subsequent
        # PIE simulation steps so synchronous PNG readback cannot skip recovery.
        # This transient WorldSettings value is restored by finish, never saved.
        if not boss_validation_ready or not all(c['passed'] for c in report['checks']):
            raise RuntimeError('Capture timing may only change after all behavior checks pass')
        settings = world.get_world_settings()
        minimum = float(settings.get_editor_property('min_undilated_frame_time'))
        original = float(settings.get_editor_property('max_undilated_frame_time'))
        if minimum > 1./60.:
            raise RuntimeError('Existing world minimum frame time exceeds the capture-only limit')
        report['boss_capture_timing'] = {'enabled_at': t, 'original_min_undilated_frame_time': minimum,
            'original_max_undilated_frame_time': original, 'capture_max_undilated_frame_time': 1./60.,
            'maximum_observed_world_delta': 0., 'behavior_checks_completed_at': report['behavior_checks_completed_at']}
        boss_capture_world_settings = settings
        settings.set_editor_property('max_undilated_frame_time', 1./60.)
        boss_capture_started = t
        return  # The current frame predates the limit; start observing next tick.
    world_delta = float(unreal.GameplayStatics.get_world_delta_seconds(world))
    timing = report['boss_capture_timing']
    timing['maximum_observed_world_delta'] = max(timing['maximum_observed_world_delta'], world_delta)
    if world_delta > 1./60. + .00001:
        raise RuntimeError('Capture-only world frame limit was not applied')
    phase = enum_name(attacks.get_attack_phase())
    serial = int(attacks.attack_serial)
    source = float(attacks.get_source_time())
    if boss_capture_serial is not None and serial != boss_capture_serial:
        boss_capture_serial, boss_capture_phases = None, set()
    if boss_capture_serial is None and phase == 'WINDUP' and source >= .12:
        boss_capture_serial = serial
    if boss_capture_serial == serial and phase in ('WINDUP', 'ACTIVE', 'RECOVERY') and phase not in boss_capture_phases:
        if phase != 'WINDUP' and 'WINDUP' not in boss_capture_phases:
            return
        filename = os.path.abspath(os.path.join(DIRECTORY, 'BorisPIE', 'BorisBossFSM_%d_%s.png' % (serial, phase)))
        require_capture = '-samuraienemypiecapture' in args
        readback_started = time.monotonic()
        if not require_capture or not unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, filename):
            raise RuntimeError('Actual Boss FSM viewport capture failed')
        readback_seconds = time.monotonic() - readback_started
        report['captures'].append(filename)
        report['boss_captures'].append({'time': t, 'serial': serial, 'phase': phase, 'source_time': source,
            'image': filename, 'sample': snapshot(), 'world_delta_seconds': world_delta,
            'readback_wall_seconds': readback_seconds})
        boss_capture_phases.add(phase)
    if len(boss_capture_phases) == 3:
        report['complete_capture_serial'] = boss_capture_serial
        check(timing['enabled_at'] >= report['behavior_checks_completed_at']
              and all(r['time'] >= timing['enabled_at'] for r in report['boss_captures'])
              and timing['maximum_observed_world_delta'] <= 1./60. + .00001,
              'A real single attack serial is captured in Windup/Active/Recovery after uninterrupted behavior checks, with only capture-stage frame steps bounded')
        finish()
    elif t - boss_capture_started > 12.:
        raise RuntimeError('Behavior passed, but a complete real attack screenshot sequence was not observed in 12 seconds')


def validate_boss_fsm():
    global boss_validation_ready
    frames, starts, ends = report['boss_frames'], report['pressure_move_starts'], report['boss_ends']
    continuity_errors, phase_errors, locked_steps, active_motion = [], [], [], {}
    phase_samples, natural, cooldown_errors = {}, [e for e in ends if e['reason'] == 'COMPLETED'], []
    previous_start = {}
    for start in starts:
        if start['move'] in previous_start and start['started_at'] + .0001 < previous_start[start['move']] + start['cooldown']:
            cooldown_errors.append(start)
        previous_start[start['move']] = start['started_at']
    for a, b in zip(frames, frames[1:]):
        if a['attacking'] and b['attacking'] and a['serial'] == b['serial']:
            if a['move'] != b['move'] or b['source_time'] + .0001 < a['source_time']:
                continuity_errors.append([a, b])
            spec = move_specs[b['move']]
            if a['source_time'] > spec['tracking_end'] + .03 and b['source_time'] > spec['tracking_end'] + .03:
                locked_steps.append(abs(angle_delta(b['yaw'], a['yaw'])))
        if b['attacking'] and b['move']:
            spec = move_specs[b['move']]
            windows = spec['hit_windows']
            source = b['source_time']
            expected = 'ACTIVE' if any(lo <= source < hi for lo, hi in windows) else ('WINDUP' if source < min(lo for lo, hi in windows) else ('RECOVERY' if source >= max(hi for lo, hi in windows) else 'LINK'))
            phase_samples[b['phase']] = phase_samples.get(b['phase'], 0) + 1
            if min(abs(source-edge) for pair in windows for edge in pair) > .025 and b['phase'] != expected:
                phase_errors.append({'time': b['time'], 'phase': b['phase'], 'expected': expected, 'source': source})
            motion = active_motion.setdefault(b['serial'], {'origin': b['position'], 'distance': 0., 'nav_stopped': True, 'montage_observed': False})
            motion['distance'] = max(motion['distance'], math.dist(motion['origin'][:2], b['position'][:2]))
            motion['nav_stopped'] &= b['nav_status'] != 'MOVING'
            motion['montage_observed'] |= b['own_montage']
    recovery_errors = []
    for end in natural:
        spec = move_specs[end['move']]
        following = next((s for s in starts if s['serial'] != end['serial'] and s['started_at'] >= end['time'] - .001), None)
        preceding = [f for f in frames if f['serial'] == end['serial'] and f['attacking'] and f['time'] <= end['time'] + .05]
        if not preceding or max(f['source_time'] for f in preceding) < spec['length'] - spec['rate'] * .075:
            recovery_errors.append({'reason': 'montage tail truncated', 'end': end})
        if following and following['started_at'] + .001 < end['time'] + spec['post_recovery']:
            recovery_errors.append({'reason': 'extra recovery bypassed', 'end': end, 'next': following})
    complete_orbits = [o for o in report['boss_orbits'] if o.get('completed')]
    punishes = [p for p in report['boss_punish_attempts'] if p.get('damage_during_recovery')]
    tap = report.get('boss_tap_contact')
    resumed = tap and any(c['serial'] != tap['serial'] and c['time'] > tap['time'] for c in report['pressure_contacts'])
    after_tap = next((s for s in starts if tap and s['started_at'] > tap['time']), None)
    tap_reengagement = None
    if tap and after_tap:
        tap_end = next((e for e in ends if e['serial'] == tap['serial'] and e['reason'] == 'TAP_PARRIED'), None)
        reaction_seconds = max(max(.05, min(2., float(enemy.config.tap_parry_recovery_seconds))),
                               max(.05, min(.5, float(enemy.config.tap_parry_knockback_duration))))
        reaction_frames = [f for f in frames if tap['time'] <= f['time'] < after_tap['started_at']]
        next_frames = [f for f in frames if f['serial'] == after_tap['serial'] and f['attacking']]
        next_contacts = [c for c in report['pressure_contacts'] if c['serial'] == after_tap['serial'] and c['time'] > tap['time']]
        tap_reengagement = {'next_move': after_tap['move'], 'next_serial': after_tap['serial'],
            'selection_reason': after_tap['selection_reason'], 'reaction_seconds': reaction_seconds,
            'reaction_released_at': tap_end['time'] + reaction_seconds if tap_end else None,
            'next_started_at': after_tap['started_at'],
            'reaction_owned_execution': bool(reaction_frames) and not any(f['attacking'] for f in reaction_frames),
            'legal_range': after_tap['min_range'] - .5 <= after_tap['distance'] <= after_tap['max_range'] + .5,
            'cooldown_respected': not any(s['serial'] == after_tap['serial'] for s in cooldown_errors),
            'windup_frames': sum(f['phase'] == 'WINDUP' and f['own_montage'] for f in next_frames),
            'actual_contacts': next_contacts}
        report['boss_tap_reengagement'] = tap_reengagement
    stats = {'starts': len(starts), 'roles': sorted({move_specs[s['move']]['role'] for s in starts}),
        'moves': sorted({s['move'] for s in starts}), 'phases': phase_samples, 'natural_ends': len(natural),
        'completed_orbits': len(complete_orbits), 'punishes': len(punishes), 'tap_then_contact': bool(resumed),
        'continuity_errors': continuity_errors, 'phase_errors': phase_errors, 'recovery_errors': recovery_errors,
        'cooldown_errors': cooldown_errors, 'maximum_locked_yaw_step': max(locked_steps, default=0.),
        'actual_motion': active_motion}
    report.update(boss_fsm_statistics=stats, final_sample=snapshot())
    check(saw_target and saw_nav_moving and maximum_travel > 500. and ai.navigation_failures == 0,
          'Real sight acquisition and NavMesh approach bring the authored boss into combat')
    check(len(starts) >= 8 and {'PRESSURE', 'FINISHER', 'GAPCLOSER'}.issubset(set(stats['roles']))
          and has_move_coverage(s['move'] for s in starts)
          and all(s['start_serial_matches'] and s['min_range'] - .5 <= s['distance'] <= s['max_range'] + .5 for s in starts),
          'Actual distance-filtered commitments cover every configured move, including each distinct ranged gap closer', starts=starts)
    commit_probe = report.get('boss_commit_probe')
    check(not cooldown_errors and not continuity_errors and len(locked_steps) >= 20 and max(locked_steps, default=0.) < .06
          and commit_probe and commit_probe.get('bearing_change_degrees', 0.) > 3. and commit_probe.get('lateral_travel_cm', 0.) > 15.,
          'A real lateral step after commitment changes the target bearing while the move keeps its serial, clock and locked facing; cooldowns remain respected', probe=commit_probe)
    check(not phase_errors and all(phase_samples.get(p, 0) >= 3 for p in ('WINDUP', 'ACTIVE', 'LINK', 'RECOVERY')),
          'Windup, live hits, inter-hit Link and recovery follow the actual authored montage timeline', phases=phase_samples)
    check(len(natural) >= 3 and not recovery_errors,
          'Natural completion preserves each entire montage tail and its extra post-attack recovery', errors=recovery_errors)
    check(punishes and all(p['input_was_released_guard'] for p in punishes),
          'Mapped LMB lands genuine enemy health damage during a finisher recovery opportunity', attempts=report['boss_punish_attempts'])
    check(complete_orbits and all(o['travel_cm'] >= max(300., float(enemy.config.strafe_seconds_min)*float(enemy.config.strafe_speed)*.65)
          and o['tangent_cm'] >= 200. and len(o['directions']) == 1 and len(o['destinations']) >= 2 and o['segments'] >= 2
          and o['duration'] >= float(enemy.config.strafe_seconds_min) - .10 and o['duration'] <= o['requested'] + .15 and o['maximum_facing_error'] < 30. for o in complete_orbits),
          'A complete long contextual Orbit physically travels at least 300cm over multiple fixed-side navigation segments while facing the player', orbits=report['boss_orbits'])
    check(tap and tap['enemy_tap_delta'] == 1 and tap['player_tap_delta'] == 1 and tap['end_reason'] == 'TAP_PARRIED'
          and not tap['stale_hit_window'] and tap['reaction_observed'] and resumed and after_tap
          and tap_reengagement['reaction_released_at'] is not None
          and after_tap['started_at'] + .0001 >= tap_reengagement['reaction_released_at']
          and tap_reengagement['reaction_owned_execution'] and tap_reengagement['legal_range']
          and tap_reengagement['cooldown_respected'] and tap_reengagement['windup_frames'] >= 3
          and tap_reengagement['actual_contacts'],
          'A real mapped tap interrupts exactly once, clears hit windows and releases reaction before the next range-legal, cooldown-ready attack visibly winds up and makes actual contact',
          tap=tap, reengagement=tap_reengagement)
    check(active_motion and all(m['nav_stopped'] and m['montage_observed'] for m in active_motion.values())
          and sum(m['distance'] > 2. for m in active_motion.values()) >= 4,
          'Actual root-motion attacks advance the physical capsule with animation ownership and stopped navigation')
    check(combat.block_hit_count >= 4 and feedback.block_feedback_count == combat.block_hit_count
          and feedback.tap_feedback_count == combat.tap_parry_count and feedback_seen['visuals'],
          'Continuous real blocks and the interruption retain one matching feedback event per contact')
    check(health() > 0. and enemy.get_health() > 0. and combat.precision_defense_count == 0 and combat.counter_skill_count == 0,
          'The complete encounter keeps real health and excludes incidental precision Counter')
    check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton', 'LeftMouseButton', 'W', 'S', 'D', 'LeftShift', 'F1') for e in report['input_events'])
          and not report['captures'], 'Only mapped player input is used; timing checks finish before any viewport readback')
    if AUDIO_ENABLED:
        check(feedback_seen['audio_playing'], 'Real block/tap sound playback is observed')
    if CAPTURE_BOSS_FSM and all(c['passed'] for c in report['checks']):
        boss_validation_ready = True
        report['behavior_checks_completed_at'] = now()
        return
    finish()


def tick_boss_fsm(t):
    global boss_stage, boss_last_end_count, boss_orbit, boss_punish, boss_tap, boss_last_tap, boss_commit_probe, boss_spacing_target
    if boss_validation_ready:
        capture_boss_sequence(t)
        return
    tick_pressure(t, finalize=False)
    move = attacks.get_current_move()
    name = move.get_name() if move else None
    phase = enum_name(attacks.get_attack_phase())
    serial = int(attacks.attack_serial)
    base = report['pressure_frames'][-1]
    row = {'time': t, 'encounter': enum_name(ai.encounter_state), 'combat': enum_name(ai.combat_state),
        'transition': int(ai.transition_serial), 'reason': str(ai.last_transition_reason), 'phase': phase,
        'move': name, 'serial': serial, 'source_time': float(attacks.get_source_time()), 'attacking': bool(attacks.is_attacking()),
        'own_montage': bool(move and enemy.mesh.get_anim_instance().get_current_active_montage() == move.montage),
        'position': xyz(enemy.get_actor_location()), 'yaw': float(enemy.get_actor_rotation().yaw),
        'distance': base['distance'], 'nav_status': enum_name(ai.get_move_status()), 'enemy_health': float(enemy.get_health()),
        'recovery': bool(enemy.is_in_attack_recovery()), 'recovery_until': float(enemy.attack_recovery_until)}
    report['boss_frames'].append(row)
    p, e = player.get_actor_location(), enemy.get_actor_location()
    bearing = math.degrees(math.atan2(p.y-e.y, p.x-e.x))
    if boss_stage == 'observe' and boss_commit_probe is None and move and phase == 'WINDUP' \
            and row['source_time'] > move_specs[name]['tracking_end'] + .015:
        boss_commit_probe = {'time': t, 'serial': serial, 'source_time': row['source_time'], 'initial_bearing': bearing,
                             'player_start': xyz(p), 'bearing_change_degrees': 0.}
        report['boss_commit_probe'] = boss_commit_probe
        key('D', True)
    if boss_commit_probe and 'ended_at' not in boss_commit_probe:
        if serial == boss_commit_probe['serial'] and row['attacking']:
            boss_commit_probe['bearing_change_degrees'] = max(boss_commit_probe['bearing_change_degrees'], abs(angle_delta(bearing, boss_commit_probe['initial_bearing'])))
            boss_commit_probe['player_travel_cm'] = math.dist(boss_commit_probe['player_start'], xyz(p))
            angle = math.radians(boss_commit_probe['initial_bearing'])
            delta = [xyz(p)[i]-boss_commit_probe['player_start'][i] for i in range(2)]
            boss_commit_probe['lateral_travel_cm'] = abs(-math.sin(angle)*delta[0] + math.cos(angle)*delta[1])
        if t - boss_commit_probe['time'] >= .24 or serial != boss_commit_probe['serial'] or not row['attacking']:
            key('D', False)
            boss_commit_probe['ended_at'] = t
    if int(attacks.attack_end_count) != boss_last_end_count:
        ended = attacks.last_ended_move
        report['boss_ends'].append({'time': float(attacks.last_attack_ended_at), 'serial': int(attacks.last_ended_attack_serial),
            'move': ended.get_name() if ended else None, 'reason': enum_name(attacks.last_end_reason)})
        boss_last_end_count = int(attacks.attack_end_count)
    if ai.is_strafing():
        key('S', False)
        if boss_orbit is None:
            boss_orbit = {'index': int(ai.strafe_count), 'start': t, 'previous_position': row['position'], 'directions': [],
                'requested': float(ai.strafe_time_remaining), 'travel_cm': 0., 'tangent_cm': 0., 'maximum_facing_error': 0.,
                'completed_before': int(ai.strafe_completed_count), 'reason': row['reason'], 'destinations': [], 'segments': 0}
            report['boss_orbits'].append(boss_orbit)
        destination = xyz(ai.strafe_destination)
        if not boss_orbit['destinations'] or math.dist(boss_orbit['destinations'][-1], destination) > 1.:
            boss_orbit['destinations'].append(destination)
        boss_orbit['segments'] = max(boss_orbit['segments'], int(ai.strafe_segment_count))
        direction = int(ai.strafe_direction)
        if direction not in boss_orbit['directions']:
            boss_orbit['directions'].append(direction)
        delta = [row['position'][i] - boss_orbit['previous_position'][i] for i in range(2)]
        p = xyz(player.get_actor_location())
        radial = [boss_orbit['previous_position'][i] - p[i] for i in range(2)]
        boss_orbit['travel_cm'] += math.hypot(*delta)
        boss_orbit['tangent_cm'] += direction * (-radial[1]*delta[0] + radial[0]*delta[1]) / max(.001, math.hypot(*radial))
        boss_orbit['maximum_facing_error'] = max(boss_orbit['maximum_facing_error'], math.degrees(math.acos(max(-1., min(1., base['facing_dot'])))))
        boss_orbit['previous_position'] = row['position']
    elif boss_orbit is not None:
        boss_orbit.update(duration=t-boss_orbit['start'], completed=int(ai.strafe_completed_count) > boss_orbit['completed_before'])
        boss_orbit = None
    if boss_stage == 'observe':
        key('RightMouseButton', True)
        # A real guarded backward step opens space after a finisher, rather than
        # manufacturing an orbit by altering AI counters or its chosen goal.
        wants_orbit = not any(o.get('completed') for o in report['boss_orbits'])
        backoff = wants_orbit and move and move_specs[name]['role'] == 'FINISHER' and phase == 'RECOVERY' and row['distance'] < 215.
        key('S', bool(backoff))
        if any(o.get('completed') for o in report['boss_orbits']) and len(report['pressure_move_starts']) >= 5:
            boss_stage = 'punish'
            key('S', False)
    elif boss_stage == 'punish':
        if boss_punish is None and move and move_specs[name]['role'] == 'FINISHER' and phase == 'RECOVERY' and row['distance'] < 200.:
            key('RightMouseButton', False)
            boss_punish = {'time': t, 'serial': serial, 'move': name, 'health_before': row['enemy_health'],
                'input_was_released_guard': False, 'pressed': False}
            report['boss_punish_attempts'].append(boss_punish)
        if boss_punish is not None:
            key('W', row['distance'] > 125. and t - boss_punish['time'] < .4)
            if not boss_punish['pressed'] and t - boss_punish['time'] >= .045 and not combat.is_guard_defense_active():
                boss_punish['input_was_released_guard'] = True
                boss_punish['pressed'] = True
                pulse('LeftMouseButton')
            if row['enemy_health'] < boss_punish['health_before'] - .01 and 'damage_time' not in boss_punish:
                previous = report['boss_frames'][-2] if len(report['boss_frames']) > 1 else row
                boss_punish.update(damage_during_recovery=bool(row['recovery'] or previous['recovery']
                    or (row['serial'] == boss_punish['serial'] and row['phase'] == 'RECOVERY')
                    or (previous['serial'] == boss_punish['serial'] and previous['phase'] == 'RECOVERY')),
                                   damage_time=t, health_after=row['enemy_health'])
            if t - boss_punish['time'] > .75:
                key('W', False)
                key('RightMouseButton', True)
                if boss_punish.get('damage_during_recovery'):
                    boss_stage = 'prepare_tap'
                boss_punish = None
    elif boss_stage == 'prepare_tap':
        # Wait until the player's ordinary punish montage is finished, then
        # release guard before a fresh boss windup. Never call a defense API.
        if enum_name(combat.get_current_action()) in ('NONE', 'BLOCK') and phase in ('NONE', 'RECOVERY', 'WINDUP'):
            key('RightMouseButton', False)
            boss_last_tap = int(combat.tap_parry_count)
            boss_stage = 'tap'
    elif boss_stage == 'tap':
        if boss_tap is None and move and attacks.is_attacking() and phase == 'WINDUP':
            spec = move_specs[name]
            interval = spec['first_tap_contact_interval']
            guard = combat.get_action_config(unreal.SamuraiActionId.BLOCK)
            press_at = sum(interval)*.5 - (2./60. + float(guard.windup_duration) + float(combat.get_tap_parry_window_seconds())*.5)*spec['rate']
            if row['source_time'] >= max(0., press_at):
                boss_tap = {'time': t, 'serial': serial, 'move': name, 'enemy_before': int(attacks.tap_parried_count),
                    'player_before': int(combat.tap_parry_count), 'source_at_press': row['source_time']}
                report['boss_tap_presses'].append(boss_tap)
                key('RightMouseButton', True)
        if int(combat.tap_parry_count) > boss_last_tap and boss_tap:
            boss_tap.update(player_tap_delta=int(combat.tap_parry_count)-boss_tap['player_before'],
                enemy_tap_delta=int(attacks.tap_parried_count)-boss_tap['enemy_before'], end_reason=enum_name(attacks.last_end_reason),
                stale_hit_window=bool(attacks.is_hit_window_open() or attacks.is_precision_parry_window_open()),
                reaction_observed=False, time=t)
            report['boss_tap_contact'] = boss_tap
            boss_stage = 'resume'
            key('RightMouseButton', False)
        elif boss_tap and t - boss_tap['time'] > .6:
            key('RightMouseButton', False)
            boss_tap = None
    elif boss_stage == 'resume':
        tap = report['boss_tap_contact']
        tap['reaction_observed'] |= row['combat'] == 'REACTION'
        if t - tap['time'] > .35:
            key('RightMouseButton', True)
        resumed = any(c['serial'] != tap['serial'] and c['time'] > tap['time'] for c in report['pressure_contacts'])
        roles = {move_specs[s['move']]['role'] for s in report['pressure_move_starts']}
        seen_phases = {f['phase'] for f in report['boss_frames']}
        natural_ends = sum(e['reason'] == 'COMPLETED' for e in report['boss_ends'])
        if resumed and len(report['pressure_move_starts']) >= 8 and natural_ends >= 3 \
                and has_move_coverage(s['move'] for s in report['pressure_move_starts']) \
                and {'PRESSURE','FINISHER','GAPCLOSER'}.issubset(roles) and {'WINDUP','ACTIVE','LINK','RECOVERY'}.issubset(seen_phases):
            validate_boss_fsm()
            return
        # Each ranged move needs its own actual corridor: reaching LowGrab's
        # 250cm stance cannot prove the much longer Pounce is selectable.
        covered = {s['move'] for s in report['pressure_move_starts']}
        missing = [m for m in enemy.config.moves if m.get_name() in selectable_moves - covered
                   and move_specs[m.get_name()]['role'] == 'GAPCLOSER']
        if boss_spacing_target is None and phase in ('NONE', 'RECOVERY'):
            ready = [m for m in missing if ai.get_move_cooldown_remaining(m) <= .1]
            if ready:
                boss_spacing_target = max(ready, key=lambda m: float(m.preferred_range or (m.min_range+m.max_range)*.5)).get_name()
        spacing = False
        if boss_spacing_target:
            target = move_specs[boss_spacing_target]
            desired = target['preferred_range'] or (target['min_range']+target['max_range'])*.5
            if boss_spacing_target in covered or row['distance'] >= desired or (attacks.is_attacking() and phase not in ('NONE', 'RECOVERY')):
                boss_spacing_target = None
            else:
                spacing = True
        key('S', spacing); key('LeftShift', spacing)
        if spacing:
            key('RightMouseButton', False)
    report['boss_test_stage'] = boss_stage
    if t > 85. or health() <= 0. or enemy.get_health() <= 0.:
        key('S', False); key('W', False); key('LeftShift', False)
        validate_boss_fsm()


def validate_pressure():
    frames = report['pressure_frames']
    starts = report['pressure_move_starts']
    contacts = report['pressure_contacts']
    bands = sorted({r['band'] for r in frames})
    intervals = [b['time'] - a['time'] for a, b in zip(contacts, contacts[1:])]
    ordered = sorted(intervals)
    median = statistics.median(ordered) if ordered else None
    p90 = ordered[max(0, math.ceil(len(ordered) * .9) - 1)] if ordered else None
    maximum_free_wait = free_wait = 0.
    for a, b in zip(frames, frames[1:]):
        dt = b['time'] - a['time']
        last_started = {r['move']: r['time'] for r in starts if r['time'] <= b['time']}
        legal_ready = any(s['min_range'] <= b['distance'] <= s['max_range']
                          and b['time'] >= last_started.get(name, -100.) + s['cooldown']
                          for name, s in move_specs.items() if name in selectable_moves)
        ready = b['state'] == 'PRESSURE' and b['visible'] and legal_ready and b['facing_dot'] > .92
        free_wait = free_wait + dt if ready and dt < .1 else 0.
        maximum_free_wait = max(maximum_free_wait, free_wait)
    ready_probe = next((m for m in enemy.config.moves if m.get_name() == 'DA_Boris_Probe'), None)
    previous_by_move, cooldown_violations = {}, []
    for row in starts:
        previous = previous_by_move.get(row['move'])
        if previous and row['time'] - previous['time'] + .06 < row['cooldown']:
            cooldown_violations.append({'previous': previous, 'current': row})
        previous_by_move[row['move']] = row
    cadence_rows = []
    for a, b in zip(contacts, contacts[1:]):
        if a['serial'] == b['serial']:
            budget = max(0., b['source_time'] - a['source_time']) / b['rate'] + .12
        else:
            # The authored tail and next anticipation are real action time.
            # Add only configured extra recovery plus one recoil re-close and
            # the decision/path refresh budget; never invent shorter hit clips.
            budget = max(0., a['length'] - a['source_time']) / a['rate'] + b['source_time'] / b['rate']
            recoil_distance = move_specs[a['move']]['block_recoil_distance'] or float(combat.config.block_recoil_distance)
            budget += float(enemy.config.between_attacks) + recoil_distance / max(1., float(enemy.config.approach_speed))
            budget += float(enemy.config.path_refresh_seconds) + .12
        orbit_seconds = sum(max(0., min(b['time'], v['time']) - max(a['time'], u['time']))
                            for u, v in zip(frames, frames[1:]) if u['state'] == 'STRAFE')
        budget += orbit_seconds
        cadence_rows.append({'seconds': b['time'] - a['time'], 'authored_budget_seconds': budget, 'observed_strafe_seconds': orbit_seconds,
                             'previous_move': a['move'], 'next_move': b['move']})
    band_speeds = {band: sorted({round(r['maximum_walk_speed'], 2) for r in frames
                                if r['band'] == band and r['state'] == 'CHASE'}) for band in ('FAR', 'APPROACH')}
    stats = {'observed_bands': bands, 'starts': len(starts), 'actual_contacts': int(attacks.contact_count),
             'median_contact_interval_seconds': median, 'p90_contact_interval_seconds': p90,
             'maximum_ready_melee_wait_seconds': maximum_free_wait, 'configured_chase_speeds': band_speeds,
             'maximum_attack_start_distance_cm': max((r['distance'] for r in starts), default=0.),
             'cooldown_violations': cooldown_violations, 'move_counts': observed_moves, 'cadence_budgets': cadence_rows,
             'player_block_recoils': int(combat.block_recoil_count),
             'maximum_player_displacement_cm': max((math.dist(r['player_position'][:2], xyz(initial_player_location)[:2]) for r in frames), default=0.)}
    report.update(pressure_statistics=stats, final_sample=snapshot(), observed_states=sorted(observed_states))
    check(all(b in bands for b in ('FAR', 'APPROACH', 'MELEE')), 'Actual autonomous approach traverses Far, Approach and Melee bands', bands=bands)
    check(any(abs(v - enemy.config.chase_speed) < .1 for v in band_speeds['FAR'])
          and any(abs(v - enemy.config.approach_speed) < .1 for v in band_speeds['APPROACH']),
          'Far pursuit and nearby approach use their configured movement speeds', speeds=band_speeds)
    check(len(starts) >= max(12, len(selectable_moves) * 3) and has_move_coverage(observed_moves) and attacks.contact_count >= 10,
          'Close-range pressure repeatedly selects every configured move and makes genuine contact', starts=len(starts), contacts=attacks.contact_count)
    check(ready_probe is not None and abs(ready_probe.cooldown) < .001 and not cooldown_violations,
          'Zero-cooldown probe supplies the fallback while all explicit move cooldowns remain respected')
    check(all(r['min_range'] - .5 <= r['distance'] <= r['max_range'] + .5 and r['start_serial_matches'] for r in starts),
          'Each attack starts inside its own legal range using the pre-root-motion serial snapshot', maximum_cm=stats['maximum_attack_start_distance_cm'])
    check(maximum_free_wait <= .12,
          'Ready pressure has no forced idle gap outside the explicit Strafe state', maximum_wait_seconds=maximum_free_wait)
    check(len(cadence_rows) >= 8 and all(r['seconds'] <= r['authored_budget_seconds'] for r in cadence_rows),
          'Contact cadence fits authored moves, physical recoil re-close and only the actually observed Strafe time', median_seconds=median, p90_seconds=p90)
    check(abs(health() - initial_health) < .01 and combat.block_hit_count == attacks.contact_count and combat.block_hit_count >= 10,
          'The player uses real held RMB throughout, without health resets or fabricated hits')
    check(no_movement_input() and all(r['movement_input_magnitude'] < .001 for r in frames)
          and all(r['walking'] for r in frames if r['contacts'] > 0)
          and combat.block_recoil_count > 0 and any(r['block_recoil_active'] for r in frames)
          and stats['maximum_player_displacement_cm'] > 15. and ai.navigation_failures == 0,
          'Without movement input, actual block recoil moves the grounded player and AI navigation closes again')
    check(feedback.block_feedback_count == combat.block_hit_count and feedback.damage_feedback_count == 0
          and feedback.hit_stop_count == 0 and feedback_seen['visuals'], 'Real pressure blocks retain one contact feedback each without damage hit stop')
    if AUDIO_ENABLED:
        check(feedback_seen['audio_playing'], 'Pressure pass observes actual incoming block audio playback')
    check(not report['captures'], 'Pressure timing pass performs no screenshot readback')
    finish()


def tick_pressure(t, finalize=True):
    global pressure_guard_started, pressure_previous_serial, pressure_previous_contacts
    if not pressure_guard_started:
        key('RightMouseButton', True)
        pressure_guard_started = True
    p, e = player.get_actor_location(), enemy.get_actor_location()
    distance = math.hypot(p.x - e.x, p.y - e.y)
    yaw = math.radians(enemy.get_actor_rotation().yaw)
    facing = ((p.x - e.x) * math.cos(yaw) + (p.y - e.y) * math.sin(yaw)) / max(.001, distance)
    movement = enemy.get_component_by_class(unreal.CharacterMovementComponent)
    row = {'time': t, 'state': enum_name(enemy.state), 'band': enum_name(ai.distance_band),
           'distance': distance, 'visible': ai.is_combat_target_visible(), 'facing_dot': facing,
           'maximum_walk_speed': float(movement.max_walk_speed), 'actual_speed': enemy.get_velocity().length(),
           'serial': int(attacks.attack_serial), 'contacts': int(attacks.contact_count), 'enemy_position': xyz(e),
           'nav_status': enum_name(ai.get_move_status()), 'root_scale': float(attacks.committed_root_motion_scale)}
    row.update(player_recoil_sample())
    rows = report['pressure_frames']
    if not rows or t > rows[-1]['time'] + .0001:
        rows.append(row)
    move = attacks.get_current_move()
    if attacks.is_attacking() and move and attacks.attack_serial != pressure_previous_serial:
        report['pressure_move_starts'].append(dict(row, move=move.get_name(), cooldown=float(move.cooldown),
                                                 observed_distance=distance, distance=float(ai.last_move_start_distance),
                                                 start_serial_matches=int(ai.last_selected_attack_serial) == int(attacks.attack_serial),
                                                 started_at=float(ai.last_move_start_time), selection_reason=str(ai.last_move_selection_reason),
                                                 ready_skips=int(ai.last_move_ready_skips),
                                                 min_range=float(move.min_range), max_range=float(move.max_range)))
        pressure_previous_serial = int(attacks.attack_serial)
    if attacks.contact_count > pressure_previous_contacts:
        active_name = next((r['move'] for r in reversed(report['pressure_move_starts']) if r['serial'] == int(attacks.attack_serial)), None)
        if active_name is None:
            raise RuntimeError('Actual contact has no observed autonomous move start')
        spec = move_specs[active_name]
        report['pressure_contacts'].append({'time': t, 'count': int(attacks.contact_count), 'source_time': float(attacks.last_contact_source_time),
                                            'serial': int(attacks.attack_serial), 'group': str(attacks.last_contact_group),
                                            'move': active_name, 'rate': spec['rate'], 'length': spec['length']})
        pressure_previous_contacts = int(attacks.contact_count)
    if not finalize:
        return
    if first_move_time is not None and t - first_move_time >= 18. and len(report['pressure_move_starts']) >= max(12, len(selectable_moves) * 3) and has_move_coverage(observed_moves):
        validate_pressure()
    elif t > 45.:
        validate_pressure()


def validate_leap_visibility():
    frames, starts = report['leap_visibility_frames'], report['pressure_move_starts']
    leap_name = 'DA_Boris_LeapSlam'
    spec = move_specs[leap_name]
    leap_starts = [s for s in starts if s['move'] == leap_name]
    first_index = next((i + 1 for i, s in enumerate(starts) if s['move'] == leap_name), None)
    cooldown_violations, previous_by_move = [], {}
    for start in starts:
        previous = previous_by_move.get(start['move'])
        if previous and start['started_at'] - previous['started_at'] + .0001 < start['cooldown']:
            cooldown_violations.append({'previous': previous, 'current': start})
        previous_by_move[start['move']] = start
    stable_pairs, plan_changes = [], []
    for a, b in zip(frames, frames[1:]):
        if not a['plan'] or not a['visible'] or not b['visible'] or a['serial'] != b['serial'] \
                or a['attacking'] or b['attacking'] or a['busy'] or b['busy'] or b['time'] - a['time'] > .08:
            continue
        # A legal plan must survive facing/ordinary movement. A signature
        # reservation also survives the short approach out of point-blank range.
        legal = a['plan_min'] <= a['distance'] <= a['plan_max'] and a['plan_min'] <= b['distance'] <= a['plan_max']
        if legal or a['plan_signature']:
            stable_pairs.append({'from_time': a['time'], 'to_time': b['time'], 'plan': a['plan']})
            if a['plan'] != b['plan'] or a['plan_revision'] != b['plan_revision']:
                plan_changes.append({'previous': a, 'current': b})
    visual_by_serial = {}
    for sample in report['leap_visual_samples']:
        visual_by_serial[sample['serial']] = max(visual_by_serial.get(sample['serial'], 0.), sample['foot_height_gain_cm'])
    travel = sum(math.dist(a['player_position'][:2], b['player_position'][:2]) for a, b in zip(frames, frames[1:]))
    guard_edges = [e for e in report['input_events'] if e['key'] == 'RightMouseButton']
    max_skips = spec['max_ready_move_skips'] or int(enemy.config.max_eligible_move_skips)
    stats = {'leap_starts': len(leap_starts), 'first_leap_attack_index': first_index,
             'leap_start_times': [s['started_at'] for s in leap_starts],
             'leap_selection_reasons': [s['selection_reason'] for s in leap_starts],
             'leap_ready_skips_at_start': [s['ready_skips'] for s in leap_starts],
             'maximum_ready_skips': max_skips, 'guard_edges': len(guard_edges), 'player_travel_cm': travel,
             'stable_plan_pairs': len(stable_pairs), 'unexpected_plan_changes': plan_changes,
             'evaluated_leap_foot_height_gain_cm': visual_by_serial, 'cooldown_violations': cooldown_violations,
             'actual_contacts': int(attacks.contact_count), 'blocks': int(combat.block_hit_count),
             'tap_parries': int(combat.tap_parry_count), 'elapsed_seconds': now()}
    report.update(leap_visibility_statistics=stats, final_sample=snapshot())
    check(spec['signature_move'] and max_skips == 2, 'LeapSlam is explicitly configured as a signature with a two-ready-attack opportunity budget')
    check(first_index is not None and first_index <= 3 and len(leap_starts) >= 3,
          'Normal movement and repeated guard presses still reveal LeapSlam by the third attack and repeatedly thereafter', statistics=stats)
    check(all(s['ready_skips'] <= max_skips for s in leap_starts) and not cooldown_violations,
          'Signature opportunities preserve the real cooldown and never wait beyond their ready-attack budget')
    check(starts and all(s['start_serial_matches'] and s['min_range'] - .5 <= s['distance'] <= s['max_range'] + .5 for s in starts),
          'Every actual autonomous attack, including LeapSlam, starts inside its own legal range')
    check(len(stable_pairs) >= 5 and not plan_changes,
          'Facing and small player steps do not repeatedly redraw a legal plan or a reserved signature', compared_pairs=len(stable_pairs))
    check(len(visual_by_serial) >= 3 and sum(gain > 12. for gain in visual_by_serial.values()) >= 2,
          'Actual LeapSlam montage evaluations visibly lift the real skeletal feet; a selection counter alone is insufficient',
          height_gain_by_serial_cm=visual_by_serial)
    check(travel > 120. and len(guard_edges) >= 24
          and any(e['key'] == 'A' and e['pressed'] for e in report['input_events'])
          and any(e['key'] == 'D' and e['pressed'] for e in report['input_events'])
          and any(e['key'] == 'W' and e['pressed'] for e in report['input_events']),
          'The existing player actually takes small lateral/forward steps and frequently presses/releases mapped RMB')
    check(attacks.contact_count >= 5 and combat.block_hit_count + combat.tap_parry_count >= 3
          and combat.tap_parry_count == attacks.tap_parried_count,
          'Autonomous selections retain real skeletal contacts and ordinary block/tap responses')
    check(health() > 0. and abs(enemy.get_health() - initial_enemy_health) < .01
          and ai.navigation_failures == 0 and camera.get_focus_target() == enemy,
          'The unmodified-health encounter remains alive, locked and navigable')
    check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton', 'A', 'D', 'W') for e in report['input_events'])
          and not report['captures'], 'Only real mapped player input is used; no enemy action injection, health reset or GPU readback')
    finish()


def tick_leap_visibility(t):
    global leap_visibility_started, leap_idle_foot_height
    tick_pressure(t, finalize=False)
    if leap_visibility_started is None:
        if camera.get_focus_target() != enemy:
            if t > 8.:
                raise RuntimeError('Leap visibility pass could not establish the real mapped lock')
            return
        leap_visibility_started = t
        leap_idle_foot_height = max(enemy.mesh.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT).translation.z
                                   for b in ('foot_l', 'foot_r'))
    elapsed = t - leap_visibility_started
    move = attacks.get_current_move()
    source_time = float(attacks.get_source_time()) if move else -1.
    # Release/repress often during anticipation/recovery, but retain guard through
    # actual authored hit intervals. This pass tests visibility/selection, not
    # whether a deliberately unguarded player can survive repeated strong hits.
    guard = elapsed % .62 < .53
    if move:
        spec = move_specs[move.get_name()]
        guard |= any(a - .22 * spec['rate'] <= source_time <= b + .04 * spec['rate'] for a, b in spec['hit_windows'])
    key('RightMouseButton', guard)
    step = elapsed % 3.2
    key('A', .45 <= step < .70)
    key('W', 1.35 <= step < 1.57)
    key('D', 2.05 <= step < 2.30)
    plan = ai.get_planned_move()
    base = report['pressure_frames'][-1]
    row = dict(base, plan=plan.get_name() if plan else None,
               plan_min=float(plan.min_range) if plan else 0., plan_max=float(plan.max_range) if plan else 0.,
               plan_signature=bool(plan.signature_move) if plan else False,
               plan_revision=int(ai.planned_move_revision), plan_reason=str(ai.planned_move_reason),
               attacking=bool(attacks.is_attacking()), busy=bool(enemy.is_busy()))
    report['leap_visibility_frames'].append(row)
    if move and move.get_name() == 'DA_Boris_LeapSlam' and enemy.mesh.get_anim_instance().get_current_active_montage() == move.montage:
        foot_height = max(enemy.mesh.get_socket_transform(b, unreal.RelativeTransformSpace.RTS_COMPONENT).translation.z
                          for b in ('foot_l', 'foot_r'))
        report['leap_visual_samples'].append({'time': t, 'serial': int(attacks.attack_serial), 'source_time': source_time,
                                            'foot_height_gain_cm': float(foot_height - leap_idle_foot_height)})
    leap_starts = [s for s in report['pressure_move_starts'] if s['move'] == 'DA_Boris_LeapSlam']
    rendered = {s['serial'] for s in report['leap_visual_samples'] if s['source_time'] >= .3}
    if (elapsed >= 22. and len(leap_starts) >= 3 and len(rendered) >= 3 and not attacks.is_attacking()) or elapsed >= 32. or health() <= 0.:
        validate_leap_visibility()


def low_grab_statistics():
    rows = [r for r in report['low_grab_frames'] if low_damage and r['time'] >= low_damage['time']]
    states = []
    for row in rows:
        if not states or states[-1] != row['knockdown_state']:
            states.append(row['knockdown_state'])
    origin = low_damage['player_position'] if low_damage else xyz(player.get_actor_location())
    return {'low_grab_starts': sum(s['move'] == IMPACT_MOVE_NAME for s in report['pressure_move_starts']),
            'knockdowns': int(feedback.knockdown_count), 'landings': int(feedback.knockdown_landing_count),
            'get_ups': int(feedback.knockdown_get_up_count), 'natural_finishes': int(feedback.knockdown_finished_count),
            'observed_knockdown_states': states, 'maximum_height_cm': max((r['player_position'][2] - origin[2] for r in rows), default=0.),
            'maximum_horizontal_travel_cm': max((math.dist(r['player_position'][:2], origin[:2]) for r in rows), default=0.),
            'initial_falling_horizontal_speed': next((r['horizontal_speed'] for r in rows if r['falling']), 0.),
            'actual_health_loss': initial_health - health(), 'block': low_block, 'release': low_release,
            'damage_contact': low_damage, 'recovery': low_recovery, 'elapsed_seconds': now()}


def validate_low_grab(capture_only=False):
    stats = low_grab_statistics()
    report.update(low_grab_phase=low_phase, low_grab_statistics=stats, final_sample=snapshot())
    starts = report['pressure_move_starts']
    previous_by_move, cooldown_violations = {}, []
    for row in starts:
        previous = previous_by_move.get(row['move'])
        if previous and row['started_at'] - previous['started_at'] + .0001 < row['cooldown']:
            cooldown_violations.append({'previous': previous, 'current': row})
        previous_by_move[row['move']] = row
    check(low_target_move is not None and low_target_move.knocks_player_down
          and abs(low_target_move.block_recoil_distance - 200.) < .001,
          'The actual autonomous LowGrab asset configures incoming knockdown and a 200cm held-block recoil')
    check(starts and all(r['start_serial_matches'] and r['min_range'] - .5 <= r['distance'] <= r['max_range'] + .5 for r in starts)
          and not cooldown_violations, 'Autonomous LowGrab and surrounding moves preserve their own real range and exact cooldown')
    check(low_release is not None and low_damage is not None and low_release['serial'] == low_damage['serial']
          and low_release['source_time'] < low_release['first_hit_time'] - .08 * low_release['rate']
          and low_release['defense_release_observed'] and not low_damage['defense_active']
          and abs(low_release['health_before'] - initial_health) < .01
          and low_damage['health_after'] < low_damage['health_before'] and low_damage['knockdowns'] == low_release['knockdowns'] + 1
          and low_damage['contacts'] == low_release['contacts_before'] + 1
          and low_damage['damage_hits'] == low_release['damage_hits_before'] + 1,
          'Mapped RMB is released early in a genuinely selected LowGrab; its later real fist contact damages and launches the player')
    check(all(e['key'] in ('MiddleMouseButton','RightMouseButton','S','LeftShift') for e in report['input_events'])
          and ai.navigation_failures == 0 and camera.get_focus_target() == enemy
          and abs(enemy.get_health() - initial_enemy_health) < .01 and health() > 0.
          and combat.precision_defense_count == 0 and combat.counter_skill_count == 0,
          'Mapped lock/guard and preparatory backward movement expose legal LowGrab range without enemy-action or actor-location injection')
    if capture_only:
        current = report['low_grab_frames'][-1]
        if CAPTURE_LOW_AIR:
            check(current['knockdown_state'] == 'AIRBORNE' and current['falling'] and current['air_montage_playing']
                  and stats['maximum_height_cm'] > 70.,
                  'The captured player is physically airborne with the actual configured airborne montage playing')
        else:
            check(current['knockdown_state'] == 'GROUNDED' and current['walking'] and current['land_montage_playing']
                  and stats['landings'] == low_release['landings'] + 1 and stats['maximum_height_cm'] > 50.,
                  'The captured downed pose follows a real physical launch and CMC landing on the floor')
        check(feedback.is_incoming_knockdown_active() and not combat.can_move(),
              'The captured reaction owns input while its genuine knockdown phase is active')
        return
    check(low_block is not None and low_block.get('completed') and low_block['recoil_count_after'] == low_block['recoil_count_at_contact']
          and abs(low_block['maximum_retreat_cm'] - 200.) <= 3. and low_block['stayed_walking']
          and abs(low_block['health_at_end'] - initial_health) < .01 and low_block['knockdowns_at_end'] == 0 and low_block['no_movement_input'],
          'A prior genuine held LowGrab block moves the grounded player 200cm without damage or incoming knockdown', block=low_block)
    rows = [r for r in report['low_grab_frames'] if low_damage and r['time'] >= low_damage['time']]
    active = [r for r in rows if r['knockdown_state'] != 'NONE']
    check(stats['observed_knockdown_states'] == ['AIRBORNE', 'GROUNDED', 'GETTING_UP', 'NONE']
          and feedback.knockdown_count == low_release['knockdowns'] + 1
          and feedback.knockdown_landing_count == low_release['landings'] + 1
          and feedback.knockdown_get_up_count == low_release['get_ups'] + 1
          and feedback.knockdown_finished_count == low_release['finishes'] + 1,
          'One autonomous unguarded LowGrab traverses real airborne, landed, getting-up and completed states exactly once', states=stats['observed_knockdown_states'])
    check(any(r['air_montage_playing'] and r['falling'] for r in active)
          and any(r['land_montage_playing'] and r['walking'] for r in active)
          and any(r['get_up_montage_playing'] and r['walking'] for r in active)
          and all(not r['can_move'] for r in active),
          'All three authored player montages actually play while the independent reaction owns ordinary movement')
    check(stats['maximum_height_cm'] > 50. and stats['maximum_horizontal_travel_cm'] > 20.
          and stats['initial_falling_horizontal_speed'] >= float(low_target_move.knockdown_horizontal_speed) * .5
          and low_recovery is not None and low_recovery['walking']
          and abs(low_recovery['player_position'][2] - low_damage['player_position'][2]) < 5.,
          'The capsule genuinely rises, travels and lands back on the physical floor', statistics=stats)
    check(low_recovery is not None and not feedback.is_incoming_knockdown_active() and not feedback.is_strong_hit_reacting()
          and player.character_movement.is_moving_on_ground() and combat.can_move() and combat.is_guard_defense_active(),
          'Natural get-up releases input ownership and a new real mapped RMB press successfully restores guard')
    cleanup = report.get('post_recovery_sample')
    check(cleanup is not None and low_recovery is not None and cleanup['time'] - low_recovery['time'] >= .12
          and cleanup['knockdown_state'] == 'NONE'
          and not any(cleanup[name] for name in ('air_montage_playing', 'land_montage_playing', 'get_up_montage_playing'))
          and not any(report['low_grab_frames'][-1][name] for name in ('air_montage_playing', 'land_montage_playing', 'get_up_montage_playing')),
          'After natural recovery and the .12-second fade allowance, all three owned reaction montages are stopped before any new guard input',
          post_recovery_sample=cleanup)
    if POUNCE_IMPACT:
        pounces = []
        for contact in (low_block, low_damage):
            start = next((s for s in starts if contact and s['serial'] == contact['serial']), None)
            frames = [r for r in report['pressure_frames'] if start and r['serial'] == start['serial']
                      and start['time'] <= r['time'] <= contact['time']]
            pounces.append({'serial': contact['serial'] if contact else None, 'start': start,
                           'travel_before_contact_cm': max((math.dist(start['enemy_position'][:2], r['enemy_position'][:2]) for r in frames), default=0.),
                           'navigation_stopped': bool(frames) and all(r['nav_status'] != 'MOVING' for r in frames),
                           'scale_constant': bool(frames) and max(r['root_scale'] for r in frames) - min(r['root_scale'] for r in frames) < .0001})
        report['pounce_motion'] = pounces
        check(all(p['start'] and p['start']['distance'] >= 450. and p['travel_before_contact_cm'] >= 300.
                  and p['navigation_stopped'] and p['scale_constant'] for p in pounces),
              'Both autonomous pounces begin far away and physically travel at least 3m on committed root motion before real contact', pounces=pounces)
    check(not report['captures'], 'The full LowGrab timing and lifecycle run performs no GPU readback')
    finish()


def tick_low_grab(t):
    global low_phase, low_previous_blocks, low_block, low_release, low_damage, low_recovery, low_target_move, low_spacing
    tick_pressure(t, finalize=False)
    move = attacks.get_current_move()
    serial = int(attacks.attack_serial)
    is_low = move is not None and move.get_name() == IMPACT_MOVE_NAME
    position = xyz(player.get_actor_location())
    distance = report['pressure_frames'][-1]['distance']
    low_asset = next(m for m in enemy.config.moves if m.get_name() == IMPACT_MOVE_NAME)
    desired_spacing = float(low_asset.preferred_range) or (float(low_asset.min_range) + float(low_asset.max_range)) * .5
    safe_spacing = enum_name(attacks.get_attack_phase()) in ('NONE', 'RECOVERY')
    waiting = low_phase in ('await_block', 'await_damage_move')
    if waiting and not is_low and safe_spacing and distance < desired_spacing - 15. and ai.get_move_cooldown_remaining(low_asset) <= .1:
        low_spacing = True
    if not waiting or is_low or distance >= desired_spacing - 5. or not safe_spacing:
        low_spacing = False
    key('S', low_spacing); key('LeftShift', low_spacing)
    if low_spacing:
        key('RightMouseButton', False)
    elif waiting and (low_phase == 'await_block' or not is_low):
        key('RightMouseButton', True)
    if is_low:
        low_target_move = move
    if low_phase == 'await_block' and is_low and combat.block_hit_count > low_previous_blocks:
        enemy_position = xyz(enemy.get_actor_location())
        away = [position[i] - enemy_position[i] for i in range(2)]
        length = max(.001, math.hypot(*away))
        low_block = {'time': t, 'serial': serial, 'source_time': float(attacks.last_contact_source_time),
                     'player_position': position, 'away': [v / length for v in away],
                     'recoil_count_at_contact': int(combat.block_recoil_count), 'maximum_retreat_cm': 0., 'stayed_walking': True,
                     'no_movement_input': True}
        low_phase = 'observe_block_recoil'
    if low_phase == 'observe_block_recoil':
        retreat = sum((position[i] - low_block['player_position'][i]) * low_block['away'][i] for i in range(2))
        low_block['maximum_retreat_cm'] = max(low_block['maximum_retreat_cm'], retreat)
        low_block['stayed_walking'] &= player.character_movement.is_moving_on_ground() and not feedback.is_incoming_knockdown_active()
        low_block['no_movement_input'] &= combat.get_movement_intent_magnitude() < .001 and not any(k in held_keys for k in ('S','W','LeftShift'))
        if t > low_block['time'] + .08 and not combat.is_block_recoil_active():
            low_block.update(completed=True, ended_at=t, recoil_count_after=int(combat.block_recoil_count),
                             health_at_end=health(), knockdowns_at_end=int(feedback.knockdown_count))
            low_phase = 'await_damage_move'
    if low_phase == 'await_damage_move' and is_low and attacks.is_attacking() and (not low_block or serial != low_block['serial']):
        spec = move_specs[move.get_name()]
        low_release = {'time': t, 'serial': serial, 'source_time': float(attacks.get_source_time()),
                       'first_hit_time': min(a for a, b in spec['hit_windows']), 'rate': spec['rate'],
                       'health_before': health(), 'knockdowns': int(feedback.knockdown_count),
                       'contacts_before': int(attacks.contact_count), 'damage_hits_before': int(attacks.confirmed_hit_count),
                       'landings': int(feedback.knockdown_landing_count), 'get_ups': int(feedback.knockdown_get_up_count),
                       'finishes': int(feedback.knockdown_finished_count), 'defense_release_observed': False}
        key('RightMouseButton', False)
        low_phase = 'released_for_contact'
    if low_phase == 'released_for_contact':
        low_release['defense_release_observed'] |= not combat.is_guard_defense_active()
        if int(feedback.knockdown_count) > low_release['knockdowns']:
            low_damage = {'time': t, 'serial': serial, 'source_time': float(attacks.last_contact_source_time),
                          'player_position': position, 'health_before': low_release['health_before'], 'health_after': health(),
                          'defense_active': bool(combat.is_guard_defense_active()), 'knockdowns': int(feedback.knockdown_count),
                          'contacts': int(attacks.contact_count), 'damage_hits': int(attacks.confirmed_hit_count)}
            low_phase = 'observe_knockdown'
        elif t - low_release['time'] > 4.:
            raise RuntimeError('Released autonomous LowGrab never produced a real incoming knockdown')
    state = enum_name(feedback.knockdown_state)
    anim = player.mesh.get_anim_instance()
    row = {'time': t, 'phase': low_phase, 'serial': serial, 'player_position': position, 'health': health(),
           'horizontal_speed': math.hypot(player.get_velocity().x, player.get_velocity().y),
           'knockdown_state': state, 'walking': player.character_movement.is_moving_on_ground(),
           'falling': player.character_movement.is_falling(), 'can_move': combat.can_move(),
           'defense_active': combat.is_guard_defense_active(), 'knockdowns': int(feedback.knockdown_count),
           'air_montage_playing': bool(low_target_move and low_target_move.knockdown_air_montage and anim.montage_is_playing(low_target_move.knockdown_air_montage)),
           'land_montage_playing': bool(low_target_move and low_target_move.knockdown_land_montage and anim.montage_is_playing(low_target_move.knockdown_land_montage)),
           'get_up_montage_playing': bool(low_target_move and low_target_move.knockdown_get_up_montage and anim.montage_is_playing(low_target_move.knockdown_get_up_montage))}
    rows = report['low_grab_frames']
    if not rows or t > rows[-1]['time'] + .0001:
        rows.append(row)
    if low_damage and state not in low_stage_seen_at:
        low_stage_seen_at[state] = t
    if CAPTURE_LOW and low_damage:
        airborne_ready = CAPTURE_LOW_AIR and state == 'AIRBORNE' and row['falling'] and row['air_montage_playing'] \
            and t - low_damage['time'] >= .35 and position[2] - low_damage['player_position'][2] > 70.
        down_ready = CAPTURE_LOW_DOWN and state == 'GROUNDED' and row['land_montage_playing'] \
            and t - low_stage_seen_at.get('GROUNDED', t) >= .08
        if airborne_ready or down_ready:
            capture()
            return
    if low_phase == 'observe_knockdown' and state == 'NONE' and feedback.knockdown_finished_count > low_release['finishes']:
        low_recovery = dict(row)
        low_phase = 'wait_reaction_cleanup'
    if low_phase == 'wait_reaction_cleanup' and t - low_recovery['time'] >= .12:
        # Sample before requesting another action: a new guard montage must not
        # hide a leaked paused Air/Land instance by incidentally replacing it.
        report['post_recovery_sample'] = dict(row)
        low_phase = 'restore_guard'
        key('RightMouseButton', True)
    if low_phase == 'restore_guard' and combat.is_guard_defense_active() and t > low_recovery['time'] + .1:
        validate_low_grab()
        return
    low_previous_blocks = int(combat.block_hit_count)
    report.update(low_grab_phase=low_phase, low_grab_statistics=low_grab_statistics())
    if t > 45. or health() <= 0.:
        raise RuntimeError('LowGrab encounter failed to finish before timeout/death at ' + low_phase)


def validate_root_motion_ai():
    global root_capture_validation_ready
    frames, starts = report['pressure_frames'], report['pressure_move_starts']
    motions, orbits = report['root_attack_motion'], report['root_orbits']
    completed = [o for o in orbits if o.get('completed')]
    close_passes = [a for a in report['root_close_attempts'] if a.get('passed')]
    previous_by_move, cooldown_violations = {}, []
    for row in starts:
        previous = previous_by_move.get(row['move'])
        if previous and row['time'] - previous['time'] + .06 < row['cooldown']:
            cooldown_violations.append({'previous': previous, 'current': row})
        previous_by_move[row['move']] = row
    motion_by_move = {name: max((r['maximum_displacement_cm'] for r in motions if r['move'] == name), default=0.)
                      for name in selectable_moves}
    far = [r for r in frames if r['state'] == 'CHASE' and r['band'] == 'FAR' and r['actual_speed'] > 450.]
    approach = [r for r in frames if r['state'] == 'CHASE' and r['band'] != 'FAR'
                and abs(r['actual_speed'] - float(enemy.config.approach_speed)) < 25.]
    moving_foot_pairs = []
    for a, b in zip(frames, frames[1:]):
        if a['state'] == b['state'] == 'CHASE' and min(a['actual_speed'], b['actual_speed']) > 100. \
                and .001 < b['time'] - a['time'] < .04:
            dot = abs(sum(x * y for x, y in zip(a['foot_quat'], b['foot_quat'])))
            moving_foot_pairs.append(math.degrees(2. * math.acos(min(1., dot))))
    stats = {'starts': len(starts), 'selected_moves': sorted({s['move'] for s in starts}),
             'outside_old_165cm_starts': sum(s['distance'] > 166. for s in starts),
             'maximum_attack_displacement_by_move_cm': motion_by_move,
             'natural_completions': int(attacks.completed_attack_count), 'completed_orbits': len(completed),
             'close_pressure_interruptions': len(close_passes), 'far_running_frames': len(far),
             'approach_running_frames': len(approach), 'evaluated_moving_foot_pairs': len(moving_foot_pairs),
             'blocks': int(combat.block_hit_count), 'tap_parries': int(combat.tap_parry_count),
             'cooldown_violations': cooldown_violations, 'elapsed_seconds': now()}
    report.update(root_motion_ai_statistics=stats, final_sample=snapshot())
    check(has_move_coverage(s['move'] for s in starts) and len(starts) >= len(selectable_moves) * 2,
          'Autonomous combat selects all configured moves repeatedly', statistics=stats)
    check(all(s['start_serial_matches'] and s['min_range'] - .5 <= s['distance'] <= s['max_range'] + .5 for s in starts)
          and stats['outside_old_165cm_starts'] > 0,
          'All moves obey their own pre-root-motion starting range and at least one starts beyond the removed 165 cm gate')
    check(not cooldown_violations, 'Every explicit per-move cooldown remains respected during bursts and orbits')
    check(all(move_specs[name]['uses_authored_root_motion'] and distance > 2. for name, distance in motion_by_move.items())
          and all(not m['nav_moving_during_attack'] and m['observed_own_montage'] for m in motions),
          'Every authored attack physically moves the actual capsule while its own montage owns motion and navigation is stopped',
          displacement_by_move_cm=motion_by_move)
    check(abs(float(enemy.config.chase_speed) - 500.) < .1 and abs(float(enemy.config.approach_speed) - 420.) < .1
          and len(far) >= 2 and len(approach) >= 2
          and any(1.12 <= r['jog_rate'] <= 1.4 and r['jog_weight'] > .9 for r in far)
          and any(.94 <= r['jog_rate'] <= 1.18 and r['jog_weight'] > .9 for r in approach),
          'Actual far/near pursuit reaches 500/420 cm/s with evaluated speed-matched jog playback',
          far_frames=len(far), approach_frames=len(approach))
    check(len(moving_foot_pairs) >= 8 and sum(a > .1 for a in moving_foot_pairs) >= 6,
          'Rendered skeletal foot poses actually advance during running; speed diagnostics alone are not the proof')
    check(completed and all(int(enemy.config.burst_attacks_min) <= o['completed_burst_size'] <= int(enemy.config.burst_attacks_max)
                           for o in orbits),
          'Only naturally completed attack bursts lead into the functional Strafe state')
    check(completed and all(float(enemy.config.strafe_seconds_min) - .06 <= o['requested_duration'] <= float(enemy.config.strafe_seconds_max) + .01
                           and .15 <= o['duration'] <= o['requested_duration'] + .10 for o in completed),
          'Each completed orbit has a bounded configured .45-.8 second deadline and returns promptly to combat')
    check(completed and all(len(o['directions']) == 1 and o['destination_drift_cm'] < .1 and o['path_length_cm'] > 25.
                           and o['signed_tangent_travel_cm'] > 15. and o['maximum_facing_error_degrees'] < 25. for o in completed),
          'Actual orbit travel stays on one chosen side and goal while Boris continues facing the player')
    check(close_passes and any(a['player_travel_cm'] > 20. for a in close_passes),
          'Real W/Shift movement crosses the close-pressure radius and interrupts an active orbit before its deadline',
          attempts=report['root_close_attempts'])
    check(combat.block_hit_count >= 6 and combat.block_recoil_count > 0 and attacks.contact_count >= combat.block_hit_count
          and combat.tap_parry_count == attacks.tap_parried_count and combat.precision_defense_count == 0,
          'Root-motion attacks still produce genuine blocks/recoil and matching simple-tap bookkeeping')
    check(health() > 0. and abs(enemy.get_health() - initial_enemy_health) < .01
          and ai.navigation_failures == 0 and camera.get_focus_target() == enemy,
          'Unedited health, live lock and valid navigation survive the complete autonomous battle')
    check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton', 'W', 'S', 'LeftShift') for e in report['input_events'])
          and not report['captures'], 'The validation interval uses only mapped input and no GPU readback or direct action requests')
    if CAPTURE_ROOT_AI and all(c['passed'] for c in report['checks']):
        # Freeze every timing/behavior assertion before the first GPU readback.
        # The later visible orbit is a separate observation in this capture run.
        root_capture_validation_ready = True
        report['behavior_checks_completed_at'] = now()
        report['behavior_check_count_before_capture'] = len(report['checks'])
        return
    finish()


def tick_root_motion_ai(t):
    global root_current_orbit, root_close_attempt, root_last_frame, root_capture_orbit
    if root_capture_validation_ready:
        if ai.is_strafing():
            if root_capture_orbit is None or root_capture_orbit['index'] != int(ai.strafe_count):
                root_capture_orbit = {'time': t, 'index': int(ai.strafe_count), 'position': xyz(enemy.get_actor_location()),
                                      'direction': int(ai.strafe_direction)}
            if t - root_capture_orbit['time'] >= .15 and enemy.get_velocity().length() > 100.:
                capture()
                return
        else:
            root_capture_orbit = None
        if t >= 45.:
            raise RuntimeError('All root-motion behavior checks passed, but no later stable orbit was available for capture before 45 seconds')
        return
    tick_pressure(t, finalize=False)
    row = report['pressure_frames'][-1]
    anim = enemy.mesh.get_anim_instance()
    foot = enemy.mesh.get_socket_transform('foot_l', unreal.RelativeTransformSpace.RTS_COMPONENT).rotation
    row.update(jog_rate=float(anim.current_jog_play_rate), jog_weight=float(anim.current_jog_weight),
               foot_quat=[float(foot.x), float(foot.y), float(foot.z), float(foot.w)],
               strafe_active=bool(ai.is_strafing()), strafe_count=int(ai.strafe_count),
               natural_completions=int(attacks.completed_attack_count))
    move = attacks.get_current_move()
    if attacks.is_attacking() and move:
        motion = next((m for m in report['root_attack_motion'] if m['serial'] == int(attacks.attack_serial)), None)
        if motion is None:
            motion = {'serial': int(attacks.attack_serial), 'move': move.get_name(), 'start_position': row['enemy_position'],
                      'maximum_displacement_cm': 0., 'nav_moving_during_attack': False, 'observed_own_montage': False}
            report['root_attack_motion'].append(motion)
        motion['maximum_displacement_cm'] = max(motion['maximum_displacement_cm'], math.dist(motion['start_position'][:2], row['enemy_position'][:2]))
        motion['nav_moving_during_attack'] |= enum_name(ai.get_move_status()) == 'MOVING'
        motion['observed_own_montage'] |= anim.get_current_active_montage() == move.montage
    # Root motion can legitimately end inside the close-pressure radius, where
    # orbiting is forbidden. Use real guarded backward steps to expose an orbit,
    # then release S before measuring its stationary-target lateral travel.
    need_orbit = not any(a.get('passed') for a in report['root_close_attempts'])
    if root_close_attempt is None:
        backoff = need_orbit and not ai.is_strafing() and t > 5. \
            and (('S' in held_keys and row['distance'] < 190.) or (attacks.is_attacking() and row['distance'] < 145.))
        key('S', backoff)
    if ai.is_strafing():
        if root_current_orbit is None:
            root_current_orbit = {'index': int(ai.strafe_count), 'time': t, 'start_position': row['enemy_position'],
                'destination': xyz(ai.strafe_destination), 'destination_drift_cm': 0., 'directions': [],
                'requested_duration': float(ai.strafe_time_remaining), 'completed_burst_size': int(ai.last_strafe_burst_size),
                'completed_before': int(ai.strafe_completed_count), 'interrupted_before': int(ai.strafe_interrupted_count),
                'path_length_cm': 0., 'signed_tangent_travel_cm': 0., 'maximum_facing_error_degrees': 0.}
            report['root_orbits'].append(root_current_orbit)
        orbit = root_current_orbit
        direction = int(ai.strafe_direction)
        if direction not in orbit['directions']:
            orbit['directions'].append(direction)
        orbit['destination_drift_cm'] = max(orbit['destination_drift_cm'], math.dist(orbit['destination'], xyz(ai.strafe_destination)))
        orbit['maximum_facing_error_degrees'] = max(orbit['maximum_facing_error_degrees'],
                                                   math.degrees(math.acos(max(-1., min(1., row['facing_dot'])))))
        if root_last_frame and root_last_frame['strafe_active'] and root_last_frame['strafe_count'] == row['strafe_count']:
            delta = [row['enemy_position'][i] - root_last_frame['enemy_position'][i] for i in range(2)]
            radial = [root_last_frame['enemy_position'][i] - root_last_frame['player_position'][i] for i in range(2)]
            orbit['path_length_cm'] += math.hypot(*delta)
            orbit['signed_tangent_travel_cm'] += direction * (-radial[1] * delta[0] + radial[0] * delta[1]) / max(.001, math.hypot(*radial))
        if root_close_attempt is None and any(o.get('completed') for o in report['root_orbits']) \
                and not any(a.get('passed') for a in report['root_close_attempts']):
            root_close_attempt = {'time': t, 'orbit_index': int(ai.strafe_count), 'player_start': row['player_position'],
                                  'minimum_distance': row['distance'], 'deadline': t + float(ai.strafe_time_remaining),
                                  'interrupted_before': int(ai.strafe_interrupted_count)}
            report['root_close_attempts'].append(root_close_attempt)
            # Guard walking is intentionally slow. Release through the real input
            # path and run at the boss; no velocity or location is ever assigned.
            key('RightMouseButton', False)
            key('S', False)
            key('W', True)
            key('LeftShift', True)
    elif root_current_orbit is not None:
        root_current_orbit.update(duration=t - root_current_orbit['time'], end_time=t,
            completed=int(ai.strafe_completed_count) > root_current_orbit['completed_before'],
            interrupted=int(ai.strafe_interrupted_count) > root_current_orbit['interrupted_before'])
        root_current_orbit = None
    if root_close_attempt is not None:
        attempt = root_close_attempt
        attempt['minimum_distance'] = min(attempt['minimum_distance'], row['distance'])
        if not ai.is_strafing() or t - attempt['time'] > 1.:
            attempt.update(end_time=t, player_travel_cm=math.dist(row['player_position'][:2], attempt['player_start'][:2]),
                           passed=int(ai.strafe_interrupted_count) > attempt['interrupted_before']
                           and attempt['minimum_distance'] <= float(enemy.config.close_pressure_distance) + 1.
                           and t <= attempt['deadline'] + .10 and ai.is_combat_target_visible())
            key('W', False)
            key('LeftShift', False)
            key('RightMouseButton', True)
            root_close_attempt = None
    root_last_frame = row
    sufficient = has_move_coverage(s['move'] for s in report['pressure_move_starts']) \
        and len(report['pressure_move_starts']) >= len(selectable_moves) * 2 \
        and any(o.get('completed') for o in report['root_orbits']) \
        and any(a.get('passed') for a in report['root_close_attempts'])
    if (t >= 20. and sufficient and root_current_orbit is None and not attacks.is_attacking()) or t >= 45. or health() <= 0.:
        validate_root_motion_ai()


def validate_turning():
    frames = report['turning_frames']
    turn_rate = float(enemy.config.turn_speed)
    allowed_states = {'ALERT', 'APPROACH', 'REPOSITION', 'ORBIT', 'ASSESS', 'RETURNING'}
    tracking, committed = [], []
    stalled_time = longest_stall = 0.
    for a, b in zip(frames, frames[1:]):
        dt = b['time'] - a['time']
        if dt <= .0001 or dt > .06:
            stalled_time = 0.
            continue
        step = abs(angle_delta(b['pawn_yaw'], a['pawn_yaw']))
        if a['combat_state'] == b['combat_state'] and b['combat_state'] in allowed_states and a['visible'] and b['visible']:
            bearing_step = abs(angle_delta(b['target_bearing'], a['target_bearing']))
            error_before = abs(angle_delta(a['target_bearing'], a['pawn_yaw']))
            if bearing_step > .15 or error_before > 1.:
                row = {'time': b['time'], 'dt': dt, 'yaw_step': step, 'speed': step / dt,
                       'bearing_step': bearing_step, 'error_before': error_before,
                       'control_body_error': abs(angle_delta(b['control_yaw'], b['pawn_yaw']))}
                tracking.append(row)
                stalled_time = stalled_time + dt if step < .015 else 0.
                longest_stall = max(longest_stall, stalled_time)
            else:
                stalled_time = 0.
        else:
            stalled_time = 0.
        if a['state'] == b['state'] == 'ATTACK' and a['serial'] == b['serial'] \
                and a['montage_position'] > a['tracking_end'] + .03 and b['montage_position'] > b['tracking_end'] + .03:
            committed.append({'time': b['time'], 'yaw_step': step, 'serial': b['serial']})
    stalled_fraction = sum(r['yaw_step'] < .015 for r in tracking) / max(1, len(tracking))
    excess = [r for r in tracking if r['yaw_step'] > turn_rate * r['dt'] + .25]
    total_angle = sum(r['yaw_step'] for r in tracking)
    total_time = sum(r['dt'] for r in tracking)
    travel = sum(math.dist(a['player_position'], b['player_position']) for a, b in zip(frames, frames[1:]))
    stats = {'tracking_frames': len(tracking), 'tracked_angle_degrees': total_angle,
             'average_angular_speed_degrees_per_second': total_angle / max(.001, total_time),
             'maximum_yaw_step_degrees': max((r['yaw_step'] for r in tracking), default=0.),
             'maximum_angular_speed_degrees_per_second': max((r['speed'] for r in tracking), default=0.),
             'stalled_tracking_fraction': stalled_fraction, 'longest_stalled_tracking_seconds': longest_stall,
             'rate_limit_violation_count': len(excess), 'rate_limit_violations': excess[:20],
             'committed_frames': len(committed), 'maximum_committed_yaw_step_degrees': max((r['yaw_step'] for r in committed), default=0.),
             'maximum_tracking_control_body_error_degrees': max((r['control_body_error'] for r in tracking), default=0.),
             'player_actual_travel_cm': travel, 'configured_turn_rate': turn_rate}
    report.update(turning_statistics=stats, final_sample=snapshot(), observed_states=sorted(observed_states))
    check(saw_target and saw_chase and saw_nav_moving and maximum_travel > 250., 'AI autonomously acquires and physically chases the circling player')
    check(travel > 1500. and camera.get_focus_target() == enemy, 'Mapped D/W input moves the real locked player around Boris', travel_cm=travel)
    check(len(tracking) >= 80 and total_angle > 60., 'Per-frame samples include substantial moving-target rotation', samples=len(tracking), angle_degrees=total_angle)
    check(not excess, 'Body rotation stays within TurnSpeed times actual frame DeltaTime', violations=len(excess))
    check(stalled_fraction < .15 and longest_stall < .065, 'Tracking has no repeated 100 ms hold-and-jump staircase', stalled_fraction=stalled_fraction, longest_hold_seconds=longest_stall)
    check(stats['maximum_tracking_control_body_error_degrees'] < .3, 'Controller sight yaw follows the smoothly turning body during neutral tracking')
    check(len(committed) >= 20 and stats['maximum_committed_yaw_step_degrees'] < .05,
          'Committed attack frames retain the move-authored tracking cutoff', committed_frames=len(committed), max_step=stats['maximum_committed_yaw_step_degrees'])
    check(ai.navigation_failures == 0 and health() > 0. and enemy.get_health() > 0., 'Real circling preserves navigation and leaves both actors alive')
    check(not report['captures'], 'Turning analysis uses live frame state with no screenshot readback')
    finish()


def tick_turning(t, slate_dt):
    global turning_started_at, turning_input_stage
    distance = math.dist(xyz(player.get_actor_location()), xyz(enemy.get_actor_location()))
    if turning_started_at is None and ai.get_combat_target() == player and camera.get_focus_target() == enemy and distance < 500.:
        turning_started_at = t
        key('RightMouseButton', True)
        key('D', True)
        turning_input_stage = 'circle'
        report['events'].append({'time': t, 'event': 'turning_input', 'keys': ['D', 'RightMouseButton']})
    if turning_started_at is None:
        if t > 10.:
            raise RuntimeError('Turning pass could not acquire the player and establish mapped lock')
        return
    elapsed = t - turning_started_at
    # Keep the real camera lock driving tangential D movement. A brief W+D leg
    # changes radius naturally, exposing both pursuit and committed melee turns.
    if elapsed >= 2.4 and turning_input_stage == 'circle':
        key('W', True)
        turning_input_stage = 'close_diagonal'
        report['events'].append({'time': t, 'event': 'turning_input', 'keys': ['D', 'W', 'RightMouseButton']})
    elif elapsed >= 3.0 and turning_input_stage == 'close_diagonal':
        key('W', False)
        turning_input_stage = 'circle_close'
        report['events'].append({'time': t, 'event': 'turning_input', 'keys': ['D', 'RightMouseButton']})
    rows = report['turning_frames']
    if not rows or t > rows[-1]['time'] + .0001:
        move = attacks.get_current_move()
        p, e = player.get_actor_location(), enemy.get_actor_location()
        rows.append({'time': t, 'dt': t - rows[-1]['time'] if rows else 0., 'slate_dt': float(slate_dt),
                     'state': str(enemy.state).split('.')[-1].split(':')[0].strip('<>').upper(), 'visible': ai.is_combat_target_visible(),
                     'combat_state': enum_name(ai.combat_state),
                     'pawn_yaw': float(enemy.get_actor_rotation().yaw), 'control_yaw': float(ai.get_control_rotation().yaw),
                     'target_bearing': math.degrees(math.atan2(p.y - e.y, p.x - e.x)),
                     'player_position': xyz(p), 'enemy_position': xyz(e), 'player_health': health(),
                     'serial': int(attacks.attack_serial), 'montage_position': float(attacks.get_source_time()),
                     'tracking_end': float(move.tracking_end_time) if move else -1.})
    if elapsed >= 12.:
        key('D', False)
        key('W', False)
        validate_turning()


def validate_tap_parry():
    contacts = report['tap_contacts']
    intervals = [b['time'] - a['time'] for a, b in zip(contacts, contacts[1:])]
    ordered = sorted(intervals)
    median = statistics.median(ordered) if ordered else None
    p90 = ordered[max(0, math.ceil(len(ordered) * .9) - 1)] if ordered else None
    cycles = [dict(index=i + 1, recoil_cm=a['maximum_enemy_recoil_cm'],
                   reclose_cm=a['maximum_distance_cm'] - b['distance_cm'])
              for i, (a, b) in enumerate(zip(contacts, contacts[1:]))]
    report.update(final_sample=snapshot(), contact_intervals_seconds=intervals, median_contact_interval_seconds=median,
                  p90_contact_interval_seconds=p90, physical_recoil_cycles=cycles, observed_moves=observed_moves)
    check(len(contacts) >= tap_contact_goal and combat.tap_parry_count == attacks.tap_parried_count == len(contacts),
          'Successive real RMB tap parries are counted once by both actors', count=len(contacts), minimum=tap_contact_goal)
    check(attacks.contact_count == len(contacts) and combat.block_hit_count == 0 and attacks.confirmed_hit_count == 0,
          'Every actual contact was a tap deflect, with no ordinary blocks or damage fallback')
    check(all(c['within_authored_tap_window'] for c in contacts) and tap_saw_player_window,
          'Each contact used its move-authored 1.5x tap interval and the fresh Block-active player interval')
    check(all(c['input_ack'] is not None and c['active_ack'] is not None for c in contacts),
          'Every mapped RMB press is observed entering its own real Block action and Active phase before or at the contact')
    check(abs(health() - initial_health) < .01, 'Repeated tap deflects preserve player health without resetting it', health=health())
    check(combat.precision_defense_count == 0 and combat.counter_skill_count == 0 and attacks.parried_count == 0,
          'Tap deflect does not enter precision hold, Counter or long enemy precision stagger')
    check(len(cycles) >= 7 and sum(c['recoil_cm'] > 25. and c['reclose_cm'] > 20. for c in cycles) >= 6,
          'The enemy physically recoils, closes the gap and makes contact again', cycles=cycles)
    tap_budgets = []
    for a, b in zip(contacts, contacts[1:]):
        spec = move_specs[b['move']]
        budget = b['source_contact_time'] / spec['rate'] + max(float(enemy.config.tap_parry_recovery_seconds),
                 float(enemy.config.tap_parry_knockback_duration)) + float(enemy.config.tap_parry_knockback_distance) / max(1., float(enemy.config.approach_speed))
        budget += float(enemy.config.path_refresh_seconds) + .2
        spacing_rows = [s for s in report['tap_spacing_frames'] if a['time'] <= s['time'] <= b['time']]
        spacing_seconds = sum(v['time']-u['time'] for u,v in zip(spacing_rows,spacing_rows[1:]) if u['active'])
        spacing_travel = sum(math.dist(u['position'][:2],v['position'][:2]) for u,v in zip(spacing_rows,spacing_rows[1:]) if u['active'])
        orbit_seconds = sum(max(0., min(b['time'], v['time']) - max(a['time'], u['time']))
                            for u,v in zip(spacing_rows,spacing_rows[1:]) if u['orbit'])
        budget += spacing_seconds + spacing_travel / max(1., float(enemy.config.approach_speed)) + orbit_seconds
        tap_budgets.append({'seconds': b['time'] - a['time'], 'authored_recovery_reclose_budget': budget,
                           'actual_orbit_seconds': orbit_seconds, 'actual_spacing_seconds': spacing_seconds, 'actual_spacing_travel_cm': spacing_travel})
    report['tap_cadence_budgets'] = tap_budgets
    check(tap_budgets and all(r['seconds'] <= r['authored_recovery_reclose_budget'] for r in tap_budgets),
          'Tap exchanges fit each move anticipation plus physical enemy recoil and re-close time', median_seconds=median, p90_seconds=p90)
    check(has_move_coverage(c['move'] for c in contacts), 'Every configured selectable move makes an actual tap-parried contact', moves=sorted({c['move'] for c in contacts}))
    check(saw_target and saw_chase and maximum_travel > 500. and ai.navigation_failures == 0,
          'Autonomous perception and genuine path following remain active with no navigation failures')
    check(camera.get_focus_target() == enemy
           and all(e['key'] in ('MiddleMouseButton','RightMouseButton','W','S','LeftShift') for e in report['input_events']),
           'Mapped lock and real forward/backward movement expose authored attack ranges; no actor position or enemy attack is assigned')
    check(combat.block_recoil_count == 0 and not combat.is_block_recoil_active(), 'Successful tap parries never recoil the player')
    check(not report['captures'], 'Continuous tap cadence run performs no GPU screenshot readback')
    validate_incoming_feedback(tap=True)
    finish()


def tick_tap_parry(t):
    global tap_pressed_serial, tap_pending, tap_previous_count, tap_previous_contacts, tap_released_at, tap_saw_player_window
    global tap_capture_contact, tap_spacing, tap_spacing_target, tap_spacing_key
    if CAPTURE_TAP and tap_capture_contact is not None:
        # This independent visual pass ends immediately after the first readback.
        # It never enters the uninterrupted multi-contact cadence analysis.
        if t - tap_capture_contact['time'] >= .085:
            capture()
        return
    distance = math.hypot(enemy.get_actor_location().x - player.get_actor_location().x,
                          enemy.get_actor_location().y - player.get_actor_location().y)
    if report['tap_contacts']:
        contact = report['tap_contacts'][-1]
        contact['maximum_distance_cm'] = max(contact['maximum_distance_cm'], distance)
        e = xyz(enemy.get_actor_location())
        recoil = sum((e[i]-contact['enemy_position'][i])*contact['enemy_away_xy'][i] for i in range(2))
        contact['maximum_enemy_recoil_cm'] = max(contact['maximum_enemy_recoil_cm'], recoil)
    covered = {c['move'] for c in report['tap_contacts']}
    attacking = attacks.is_attacking()
    forward_safe = not attacking
    if TAP_PARRY and attacking:
        current = attacks.get_current_move()
        spec = move_specs[current.get_name()] if current else None
        interval = spec['first_tap_contact_interval'] if spec else None
        if interval and spec['role'] != 'GAPCLOSER':
            block = combat.get_action_config(unreal.SamuraiActionId.BLOCK)
            # Probe may legally commit before W reaches a missing finisher's
            # closer range. Continue real input through early Windup, then stop
            # .06 game seconds before the unchanged scheduled RMB press. This
            # includes the same EnhancedInput queue allowance as the press below.
            stop_source = sum(interval) * .5 - (2. / 60. + float(block.windup_duration)
                + float(combat.get_tap_parry_window_seconds()) * .5 + .06) * spec['rate']
            forward_safe = float(attacks.get_source_time()) < max(0., stop_source)
    missing_gap = [m for m in enemy.config.moves if m.get_name() in selectable_moves - covered
                   and move_specs[m.get_name()]['role'] == 'GAPCLOSER']
    if not CAPTURE_TAP and missing_gap and len(report['tap_contacts']) >= 4 and tap_pending is None and not attacking and not tap_spacing:
        ready = [m for m in missing_gap if ai.get_move_cooldown_remaining(m) <= .1]
        if ready:
            gap = max(ready, key=lambda m: float(m.preferred_range or (m.min_range+m.max_range)*.5))
            desired = float(gap.preferred_range or (gap.min_range+gap.max_range)*.5)
            if distance < desired:
                tap_spacing, tap_spacing_target, tap_spacing_key = True, gap.get_name(), 'S'
    if TAP_PARRY and not missing_gap and len(report['tap_contacts']) >= 4 and tap_pending is None and forward_safe and not tap_spacing:
        missing_close = [m for m in enemy.config.moves if m.get_name() in selectable_moves - covered
                         and move_specs[m.get_name()]['role'] != 'GAPCLOSER'
                         and ai.get_move_cooldown_remaining(m) <= .1]
        if missing_close and camera.get_focus_target() == enemy:
            close = min(missing_close, key=lambda m: float(m.max_range))
            desired = float(close.preferred_range or (close.min_range+close.max_range)*.5)
            if distance > desired + 8.:
                tap_spacing, tap_spacing_target, tap_spacing_key = True, close.get_name(), 'W'
    if tap_spacing:
        target = move_specs[tap_spacing_target]
        desired = target['preferred_range'] or (target['min_range']+target['max_range'])*.5
        reached = distance <= desired if tap_spacing_key == 'W' else distance >= desired
        unsafe = not forward_safe if tap_spacing_key == 'W' else attacking
        if reached or unsafe:
            tap_spacing, tap_spacing_target, tap_spacing_key = False, None, None
    key('W', tap_spacing and tap_spacing_key == 'W')
    key('S', tap_spacing and tap_spacing_key == 'S')
    key('LeftShift', tap_spacing and tap_spacing_key == 'S')
    if tap_spacing:
        key('RightMouseButton', False)
    report['tap_spacing_frames'].append({'time': t, 'active': tap_spacing, 'distance': distance, 'position': xyz(player.get_actor_location()),
                                          'target_move': tap_spacing_target, 'movement_key': tap_spacing_key,
                                          'desired_range': desired if tap_spacing else None, 'orbit': bool(ai.is_strafing())})
    tap_saw_player_window |= combat.is_tap_parry_window_open()
    if tap_pending is not None:
        phase = enum_name(combat.get_current_phase())
        action = enum_name(combat.get_current_action())
        player_serial = int(combat.action_serial)
        observation = {'time': t, 'action': action, 'phase': phase, 'action_serial': player_serial,
                       'enemy_source_time': float(attacks.get_source_time()) if attacks.is_attacking() else None,
                       'phase_elapsed': float(combat.get_phase_elapsed()), 'tap_open': bool(combat.is_tap_parry_window_open()),
                       'defense_active': bool(combat.is_guard_defense_active())}
        if not tap_pending['phase_samples'] or t > tap_pending['phase_samples'][-1]['time'] + .0001:
            tap_pending['phase_samples'].append(observation)
        if action == 'BLOCK' and player_serial > tap_pending['action_serial_before']:
            if tap_pending['input_ack'] is None:
                tap_pending['input_ack'] = dict(observation, request_to_observation_seconds=t - tap_pending['time'])
            if phase == 'ACTIVE' and tap_pending['active_ack'] is None:
                active_started = t - float(combat.get_phase_elapsed())
                tap_pending['active_ack'] = dict(observation, active_started_at=active_started,
                    request_to_active_start_seconds=active_started - tap_pending['time'])
    count = int(combat.tap_parry_count)
    if count > tap_previous_count:
        if count != tap_previous_count + 1 or tap_pending is None:
            raise RuntimeError('Unexpected tap count without one fresh mapped RMB press')
        source = float(attacks.last_contact_source_time)
        windows = tap_pending['authored_tap_windows']
        row = {'time': t, 'serial': tap_pending['serial'], 'move': tap_pending['move'],
               'source_contact_time': source, 'press_time': tap_pending['time'],
               'press_to_contact_seconds': t - tap_pending['time'], 'authored_windows': windows,
               'input_ack': tap_pending['input_ack'], 'active_ack': tap_pending['active_ack'],
               'within_authored_tap_window': any(a <= source < b for a, b in windows),
               'distance_cm': distance, 'maximum_distance_cm': distance,
               'enemy_position': xyz(enemy.get_actor_location()), 'player_position': xyz(player.get_actor_location()),
               'player_block_recoils': int(combat.block_recoil_count), 'player_health': health()}
        away = [row['enemy_position'][i]-row['player_position'][i] for i in range(2)]
        away_length = max(.001, math.hypot(*away))
        row.update(enemy_away_xy=[v/away_length for v in away], maximum_enemy_recoil_cm=0.)
        report['tap_contacts'].append(row)
        report['events'].append(dict(event='real_tap_parry', **row))
        tap_previous_count = count
        key('RightMouseButton', False)
        tap_released_at = t
        tap_pending = None
        if CAPTURE_TAP:
            tap_capture_contact = row
            return
    if attacks.contact_count > tap_previous_contacts:
        tap_previous_contacts = int(attacks.contact_count)
        if attacks.contact_count != combat.tap_parry_count:
            report['failed_contact'] = snapshot()
            raise RuntimeError('A genuine contact did not become a tap parry; inspect failed_contact and tap_presses')
    if health() < initial_health - .01 or combat.precision_defense_count or combat.counter_skill_count:
        report['failed_contact'] = snapshot()
        raise RuntimeError('Tap exchange lost health or unexpectedly entered precision Counter')
    move = attacks.get_current_move()
    if not tap_spacing and attacks.is_attacking() and move and attacks.attack_serial != tap_pressed_serial:
        # Schedule only a real mapped press. Its target time comes from this
        # montage's first authored hit/tap overlap, never from a move-name table
        # or a synthesized contact. The physical sweep still decides the result.
        spec = move_specs[move.get_name()]
        interval = spec['first_tap_contact_interval']
        if not interval:
            raise RuntimeError('Selectable move has no authored hit/tap overlap: ' + move.get_name())
        target_source = sum(interval) * .5
        rate = spec['rate']
        block = combat.get_action_config(unreal.SamuraiActionId.BLOCK)
        tap_seconds = float(combat.get_tap_parry_window_seconds())
        # Console input enters EnhancedInput on later game frames. At this
        # fixture's 60Hz cap, reserve two frames before the real Block windup.
        # Keep Active centred over the complete authored overlap; never use an
        # observed contact to retime a later run or shift the gameplay windows.
        input_queue_seconds = 2. / 60.
        press_source = target_source - (input_queue_seconds + float(block.windup_duration) + tap_seconds * .5) * rate
        if attacks.get_source_time() >= max(0., press_source) and t - tap_released_at >= float(combat.config.guard_minimum_action_seconds):
            tap_pending = {'time': t, 'serial': int(attacks.attack_serial), 'move': move.get_name(),
                           'press_source_time': float(attacks.get_source_time()), 'play_rate': rate,
                           'authored_precision_windows': spec['precision_windows'], 'authored_tap_windows': spec['tap_windows'],
                           'target_source_from_notify_overlap': target_source, 'player_tap_seconds': tap_seconds,
                           'scheduled_press_source_time': press_source, 'mapped_input_budget_seconds': input_queue_seconds,
                           'authored_contact_overlap': interval, 'action_serial_before': int(combat.action_serial),
                           'input_ack': None, 'active_ack': None, 'phase_samples': [],
                           'release_after_seconds': float(block.windup_duration) + tap_seconds + .10, 'distance_cm': distance}
            report['tap_presses'].append(tap_pending)
            key('RightMouseButton', True)
            tap_pressed_serial = int(attacks.attack_serial)
    if tap_pending and t - tap_pending['time'] > tap_pending['release_after_seconds']:
        key('RightMouseButton', False)
        tap_released_at = t
        report['events'].append(dict(event='tap_press_without_contact', **tap_pending))
        tap_pending = None
    if CAPTURE_TAP:
        if t > 25.:
            raise RuntimeError('No real tap contact was available for the independent reaction capture')
        return
    if len(report['tap_contacts']) >= tap_contact_goal and has_move_coverage(c['move'] for c in report['tap_contacts']):
        validate_tap_parry()
    elif t > 80.:
        validate_tap_parry()


def observe_rapid_guard_clock(t):
    # Block explicitly uses the world-time phase clock. AbilityStarted and its
    # first Windup phase occur in one synchronous activation, so this recovers
    # the actual start, unlike the later first-observed animation frame.
    serial = int(combat.action_serial)
    clocks = report['rapid_guard_action_clocks']
    if enum_name(combat.get_current_action()) == 'BLOCK' and enum_name(combat.get_current_phase()) == 'WINDUP' \
            and combat.is_guard_action_protected() and serial not in clocks:
        started_at = t - float(combat.get_phase_elapsed())
        clocks[serial] = {'started_at': started_at,
                          'expires_at': started_at + max(0., min(.3, float(combat.config.guard_minimum_action_seconds))),
                          'observed_at': t, 'source': 'Block Windup world-time phase clock'}


def rapid_guard_edge(pressed, t):
    global rapid_last_edge, rapid_pending_input
    if pressed == ('RightMouseButton' in held_keys):
        return
    observe_rapid_guard_clock(t)
    old_clock = report['rapid_guard_action_clocks'].get(int(combat.action_serial))
    protected_press = pressed and combat.is_guard_action_protected()
    row = {'time': t, 'pressed': pressed, 'serial_before': int(combat.action_serial),
           'protected_before': combat.is_guard_action_protected(), 'check_protected_press': protected_press,
           'guard_started_at_before': old_clock['started_at'] if old_clock else None,
           'guard_expires_at_before': old_clock['expires_at'] if old_clock else None,
           'reuse_count_before': int(combat.protected_guard_reuse_count), 'health_before': health(),
           'controller_down_before': bool(pc.is_input_key_down(rapid_rmb_key))}
    report['rapid_guard_edges'].append(row)
    rapid_pending_input = row
    key('RightMouseButton', pressed)
    rapid_last_edge = t


def validate_rapid_guard():
    rows = report['rapid_guard_frames']
    # Input.-key clears the raw key before EnhancedInput dispatches Completed.
    # Sample the next evaluated frame with that same released key, rather than
    # treating the raw-key edge itself as an already-dispatched game callback.
    release_rows = [b for a, b in zip(rows, rows[1:])
                    if a['stage'] == b['stage'] == 'chatter'
                    and not a['held_key'] and not b['held_key']
                    and not a['controller_rmb_down'] and not b['controller_rmb_down']
                    and b['since_input_edge'] > a['since_input_edge']]
    reuse = report['rapid_guard_reuse_checks']
    expired_restarts = report['rapid_guard_expired_restart_checks']
    protected_pose_rows = [r for r in rows if r['stage'] == 'chatter' and r['protected'] and r['phase'] == 'ACTIVE']
    pose_steps = []
    excluded_pose_pairs = []
    for a, b in zip(rows, rows[1:]):
        if a['protected'] and b['protected'] and a['serial'] == b['serial'] and a['anim_guarding'] and b['anim_guarding'] \
                and a['blocks'] == b['blocks'] and a['health'] == b['health'] and .001 < b['time'] - a['time'] < .04:
            dot = abs(sum(x * y for x, y in zip(a['chest_quat'], b['chest_quat'])))
            angle = math.degrees(2. * math.acos(min(1., dot)))
            # Windup and the separate post-damage guard entry deliberately blend
            # Idle into Guard. Measure repress stability only after guard is Active.
            if a['stage'] == b['stage'] == 'chatter' and a['phase'] == b['phase'] == 'ACTIVE' \
                    and not a['guard_hit_active'] and not b['guard_hit_active']:
                pose_steps.append(angle)
            else:
                excluded_pose_pairs.append({'from_time': a['time'], 'to_time': b['time'], 'serial': a['serial'],
                    'from_age': a['serial_age'], 'to_age': b['serial_age'], 'stage': b['stage'],
                    'from_phase': a['phase'], 'to_phase': b['phase'], 'guard_hit_active': a['guard_hit_active'] or b['guard_hit_active'],
                    'degrees': angle})
    stats = {'protected_reuses': int(combat.protected_guard_reuse_count), 'input_edges': len(report['rapid_guard_edges']),
             'protected_reuse_samples': len(reuse), 'released_observations': len(release_rows),
             'expired_restart_samples': len(expired_restarts),
             'pose_continuity_frames': len(pose_steps), 'maximum_chest_frame_step_degrees': max(pose_steps, default=0.),
             'maximum_input_ack_seconds': max((r.get('input_ack_seconds', 0.) for r in report['rapid_guard_edges']), default=0.),
             'largest_excluded_transition_pair': max(excluded_pose_pairs, key=lambda r: r['degrees'], default=None),
             'actual_health_damage': initial_health - health(), 'health_after_open_contact': health(),
             'actual_contacts': int(attacks.contact_count), 'actual_damage_contacts': int(attacks.confirmed_hit_count)}
    report.update(rapid_guard_statistics=stats, final_sample=snapshot())
    check(stats['input_edges'] >= 24 and stats['protected_reuses'] >= 5 and len(reuse) >= 5,
          'Real rapid RMB presses repeatedly enter the protected reuse path', statistics=stats)
    check(all('input_ack_time' in r for r in report['rapid_guard_edges']),
          'Every queued RMB edge is observed after PlayerController processes its actual key state')
    check(all(r['passed'] for r in reuse), 'Protected real represses retain ActionSerial and stance without refreshing tap permission', samples=reuse)
    check(all(r['passed'] for r in expired_restarts),
          'Presses consumed after the saved protection deadline start exactly one fresh Block without incrementing reuse',
          samples=expired_restarts)
    check(len(protected_pose_rows) >= 15 and all(r['anim_guarding'] and r['locomotion_state'].startswith('Guard') for r in protected_pose_rows),
          'The evaluated guard stance never drops inside its protected presentation', observed_frames=len(protected_pose_rows))
    check(len(release_rows) >= 8 and all(not r['defense_active'] and not r['tap_window'] for r in release_rows),
          'Observed released input has no ordinary defense or tap window even while presentation is protected')
    check(len(pose_steps) >= 15 and max(pose_steps, default=999.) < 20.,
          'Evaluated spine poses remain continuous within the protected action', maximum_frame_step_degrees=stats['maximum_chest_frame_step_degrees'])
    check(rapid_damage_time is not None and rapid_open_health is not None and health() < rapid_open_health and attacks.confirmed_hit_count > 0,
          'A genuine contact while RMB is released still damages GAS health; no health resets or fake hits')
    check(no_movement_input() and camera.get_focus_target() == enemy and ai.navigation_failures == 0,
          'Rapid guard pass uses mapped input with autonomous enemy navigation')
    check(not report['captures'], 'Rapid guard timing pass performs no GPU readback')
    finish()


def tick_rapid_guard(t):
    global rapid_started, rapid_next_edge, rapid_stage, rapid_pending_input, rapid_rmb_key, rapid_open_health, rapid_damage_time
    if rapid_rmb_key is None:
        rapid_rmb_key = unreal.Key()
        rapid_rmb_key.set_editor_property('key_name', 'RightMouseButton')
    if rapid_started is None:
        if t < .8 or camera.get_focus_target() != enemy:
            return
        rapid_started = t
        rapid_guard_edge(True, t)
        rapid_next_edge = t + .045
    # Console forced keys are consumed by EnhancedInput later. IsInputKeyDown
    # reads PlayerInput's processed bDown, unlike our requested held_keys set.
    controller_down = bool(pc.is_input_key_down(rapid_rmb_key))
    observe_rapid_guard_clock(t)
    if rapid_pending_input:
        before = rapid_pending_input
        if controller_down == before['pressed']:
            before.update(input_ack_time=t, input_ack_seconds=t - before['time'],
                          serial_after=int(combat.action_serial), reuse_count_after=int(combat.protected_guard_reuse_count))
            if before['check_protected_press']:
                interrupted = health() != before['health_before'] or feedback.is_strong_hit_reacting()
                if interrupted:
                    report['events'].append(dict(event='protected_repress_interrupted_by_real_hit', **before))
                else:
                    expiry = before['guard_expires_at_before']
                    if expiry is None:
                        # Missing timing evidence is a fixture failure, never an
                        # excuse to silently accept an unexpected action restart.
                        report['rapid_guard_reuse_checks'].append(dict(before, passed=False, reason='No observed Block Windup clock for old serial'))
                    elif t < expiry:
                        report['rapid_guard_reuse_checks'].append(dict(before, old_protection_valid_at_ack=True,
                            passed=int(combat.action_serial) == before['serial_before'] and combat.is_guarding()
                            and int(combat.protected_guard_reuse_count) == before['reuse_count_before'] + 1 and not combat.is_tap_parry_window_open()))
                    else:
                        new_clock = report['rapid_guard_action_clocks'].get(int(combat.action_serial))
                        report['rapid_guard_expired_restart_checks'].append(dict(before, old_protection_valid_at_ack=False,
                            new_guard_clock=new_clock, phase_after=enum_name(combat.get_current_phase()),
                            passed=int(combat.action_serial) == before['serial_before'] + 1
                            and int(combat.protected_guard_reuse_count) == before['reuse_count_before']
                            and enum_name(combat.get_current_action()) == 'BLOCK' and combat.is_guarding()
                            and combat.is_guard_action_protected() and new_clock is not None
                            and expiry - .00001 <= new_clock['started_at'] <= t + .00001))
            rapid_pending_input = None
        elif t - before['time'] > .12:
            raise RuntimeError('Rapid RMB edge was not consumed by PlayerInput within .12 seconds: ' + str(before))
    anim = player.mesh.get_anim_instance()
    guard_hit = combat.get_guard_hit_montage()
    q = player.mesh.get_socket_transform('spine_03', unreal.RelativeTransformSpace.RTS_COMPONENT).rotation
    first_same_serial = next((r['time'] for r in report['rapid_guard_frames'] if r['serial'] == int(combat.action_serial)), t)
    report['rapid_guard_frames'].append({'time': t, 'stage': rapid_stage, 'serial': int(combat.action_serial),
        'serial_age': t - first_same_serial,
        'phase_elapsed': float(combat.get_phase_elapsed()),
        'guard_expires_at': report['rapid_guard_action_clocks'].get(int(combat.action_serial), {}).get('expires_at'),
        'protected': combat.is_guard_action_protected(), 'held_key': 'RightMouseButton' in held_keys,
        'controller_rmb_down': controller_down, 'phase': enum_name(combat.get_current_phase()),
        'guard_hit_active': bool(guard_hit and anim.montage_is_active(guard_hit)),
        'defense_active': combat.is_guard_defense_active(), 'tap_window': combat.is_tap_parry_window_open(),
        'anim_guarding': bool(anim.guarding), 'locomotion_state': str(anim.locomotion_state),
        'chest_quat': [float(q.x), float(q.y), float(q.z), float(q.w)],
        'blocks': int(combat.block_hit_count), 'health': health(), 'since_input_edge': t - rapid_last_edge})
    if rapid_stage == 'chatter':
        if t - rapid_started >= 2.4 and rapid_pending_input is None:
            if health() < initial_health:
                # A real failed defense during the rapid input sequence already
                # proves damage eligibility; do not demand another health loss.
                rapid_open_health = initial_health
                rapid_damage_time = t
                rapid_stage = 'hold_after_damage'
                rapid_guard_edge(True, t)
            else:
                rapid_guard_edge(False, t)
                rapid_stage = 'open_contact'
                rapid_open_health = health()
        elif t >= rapid_next_edge and rapid_pending_input is None:
            rapid_guard_edge('RightMouseButton' not in held_keys, t)
            rapid_next_edge = t + .045
    elif rapid_stage == 'open_contact' and health() < rapid_open_health:
        rapid_damage_time = t
        rapid_stage = 'hold_after_damage'
        rapid_guard_edge(True, t)
    elif rapid_stage == 'hold_after_damage' and t - rapid_damage_time >= .8:
        validate_rapid_guard()
        return
    if t > 18. or health() <= 0.:
        validate_rapid_guard()


def tick_capture_strong(t):
    global strong_capture_started, strong_capture_move, strong_capture_initial_position, strong_capture_serial
    move = attacks.get_current_move()
    if feedback.is_strong_hit_reacting():
        if strong_capture_started is None:
            strong_capture_started = t
        if t - strong_capture_started >= .085:
            capture()
        return
    if move and move.impact_reaction_montage:
        if strong_capture_serial != int(attacks.attack_serial):
            strong_capture_move = move
            strong_capture_serial = int(attacks.attack_serial)
            strong_capture_initial_position = xyz(player.get_actor_location())
            report['events'].append({'time': t, 'event': 'release_for_autonomous_strong_move', 'move': move.get_name(), 'serial': strong_capture_serial})
        key('RightMouseButton', False)
    else:
        key('RightMouseButton', True)
    if t > 45.:
        raise RuntimeError('No configured autonomous strong move produced a visible real player reaction')


def navigation_move_stage(name):
    global navigation_stage, navigation_stage_started
    navigation_stage = name
    navigation_stage_started = now()
    report['events'].append({'time': now(), 'event': 'navigation_stage', 'stage': name, 'player_position': xyz(player.get_actor_location())})


def tick_navigation(t):
    global saw_return_home, saw_target_cleared, escape_location, home_idle_location
    position = player.get_actor_location()
    state_name = str(enemy.state).upper()
    if navigation_stage == 'watch_chase':
        if ai.get_combat_target() == player and enum_name(ai.combat_state) == 'APPROACH' and maximum_travel > 80.:
            key('S', True)
            key('LeftShift', True)
            navigation_move_stage('escape')
        elif t > 15.:
            raise RuntimeError('Enemy did not autonomously acquire and chase before escape')
    elif navigation_stage == 'escape':
        if position.x <= -2150.:
            key('S', False)
            key('LeftShift', False)
            escape_location = xyz(position)
            check(math.hypot(position.x - enemy.home_location.x, position.y - enemy.home_location.y) > enemy.config.leash_radius,
                  'Real S+Shift movement crosses the configured leash boundary', position=escape_location)
            navigation_move_stage('wait_home')
        elif t - navigation_stage_started > 10.:
            raise RuntimeError('Real sprint input did not reach the escape boundary')
    elif navigation_stage == 'wait_home':
        saw_return_home |= enum_name(ai.encounter_state) == 'RETURNING'
        saw_target_cleared |= ai.get_combat_target() is None
        if enum_name(ai.encounter_state) == 'DORMANT' and math.dist(xyz(enemy.get_actor_location()), xyz(enemy.home_location)) < 90.:
            home_idle_location = xyz(enemy.get_actor_location())
            check(saw_return_home and saw_target_cleared, 'Enemy clears its target and physically returns home after escape')
            check(not attacks.is_attacking(), 'No stale attack remains at home')
            # Move around the stationary enemy into its forward sight cone; this
            # lane at Y=350 avoids the real cover volume at Y=500..900.
            # Keep this lateral leg at normal speed: sprint camera recentering
            # would turn the later W input away from the intended +X lane.
            key('D', True)
            navigation_move_stage('approach_side')
        elif t - navigation_stage_started > 18.:
            raise RuntimeError('Enemy failed to return to Idle at its real home position')
    elif navigation_stage == 'approach_side':
        if position.y >= 350.:
            key('D', False)
            key('W', True)
            key('LeftShift', True)
            navigation_move_stage('approach_front')
        elif t - navigation_stage_started > 5.:
            raise RuntimeError('Real lateral movement failed during return approach')
    elif navigation_stage == 'approach_front':
        if ai.get_combat_target() == player:
            key('W', False)
            key('LeftShift', False)
            report.update(escape_position=escape_location, home_idle_position=home_idle_location,
                          reacquire_position=xyz(position), obstacle_route=obstacle_route, final_sample=snapshot())
            check(saw_target and saw_chase and maximum_travel > 80., 'Initial perception and physical chase occurred')
            check(home_idle_location is not None and escape_location is not None, 'Enemy completed the return-home lifecycle before reacquiring')
            check(ai.get_combat_target() == player, 'Visual perception reacquires the player approaching through real movement')
            check(bool(obstacle_route and obstacle_route['valid_detour']),
                  'A multi-segment path query avoids the west cover block', path=obstacle_route)
            check(ai.navigation_failures == 0, 'Lifecycle path following reports no navigation failures', failures=ai.navigation_failures)
            check(health() > 0. and enemy.get_health() > 0., 'Lifecycle keeps both actors alive without resetting health')
            check(not report['captures'], 'Lifecycle run performs no screenshot readback')
            finish()
        elif position.x >= 1300. or t - navigation_stage_started > 12.:
            raise RuntimeError('Enemy failed to perceive the returning player in its forward approach')


def tick(dt):
    global stage, world, pc, player, enemy, ai, attacks, combat, camera, manager, feedback, immersive
    global previous_state, previous_serial, initial_health, health_after_first_hit, initial_enemy_location, initial_player_location
    global first_move_time, first_damage_time, maximum_travel, minimum_distance, last_sample, guard_requested, lock_attempted
    global saw_target, saw_chase, saw_nav_moving, saw_valid_path, saw_attack_pose
    global obstacle_route
    global move_specs, selectable_moves, tap_contact_goal, guard_established_health, guard_damage_count
    global initial_enemy_health
    try:
        if time.monotonic() - started > 160:
            raise RuntimeError('Enemy PIE timeout at ' + stage)
        if stage == 'load':
            current_world = editor.get_editor_world()
            if (not current_world or current_world.get_name() != 'L_BorisCombatArena') and not level.load_level(MAP):
                raise RuntimeError('Missing authored enemy arena ' + MAP)
            stage = 'begin'
            return
        if stage == 'begin':
            level.editor_request_begin_play()
            stage = 'wait'
            return
        if stage == 'wait':
            world = editor.get_game_world()
            if not world:
                return
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            player = unreal.GameplayStatics.get_player_pawn(world, 0)
            enemies = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SamuraiEnemyCharacter)
            if not pc or not player or not enemies:
                return
            if len(enemies) != 1:
                raise RuntimeError('Expected exactly one authored Boris enemy')
            enemy = enemies[0]
            ai = enemy.get_controller()
            if not isinstance(ai, unreal.SamuraiEnemyAIController):
                return
            attacks = enemy.attacks
            combat = player.get_component_by_class(unreal.SamuraiCombatComponent)
            camera = player.get_component_by_class(unreal.SamuraiCameraComponent)
            feedback = player.incoming_hit_feedback
            if not feedback:
                raise RuntimeError('Player is missing the native incoming-hit feedback component')
            manager = unreal.GameplayStatics.get_player_camera_manager(world, 0)
            initial_health = health()
            initial_enemy_health = float(enemy.get_health())
            initial_enemy_location = enemy.get_actor_location()
            initial_player_location = player.get_actor_location()
            check(enemy.mesh.get_skeletal_mesh_asset().get_path_name().startswith('/Game/ParagonBoris/'), 'Enemy uses the actual Paragon Boris skeletal mesh')
            check(isinstance(enemy.mesh.get_anim_instance(), unreal.SamuraiEnemyAnimInstance), 'Dedicated enemy locomotion/FullBody graph is active')
            if not enemy.config:
                raise RuntimeError('Enemy has no authored archetype config')
            configured = [m for m in enemy.config.moves if m and m.montage]
            move_specs = {m.get_name(): read_move_spec(m) for m in configured}
            selectable_moves = {m.get_name() for m in configured if float(m.weight) > 0.}
            tap_contact_goal = max(8, 2 * len(selectable_moves))
            report.update(configured_moves=move_specs, selectable_moves=sorted(selectable_moves), tap_contact_goal=tap_contact_goal)
            check(len(configured) == len(enemy.config.moves) and len(move_specs) == len(configured) and bool(selectable_moves),
                  'Enemy loads distinct authored move assets with at least one selectable move', count=len(configured))
            command('LevelEditor.ToggleImmersive')
            immersive = True
            stage = 'observe'
            report['status'] = 'running'
            if CAPTURE_BOSS_FSM and not player.get_editor_property('show_movement_debug'):
                pulse('F1')
            return
        t = now()
        observe_feedback()
        for name in list(releases):
            if t >= releases[name]:
                key(name, False)
                del releases[name]
        if not LIFECYCLE and not lock_attempted and t > .5:
            pulse('MiddleMouseButton')
            lock_attempted = True
        state = str(enemy.state)
        observed_states.add(state)
        saw_target |= ai.get_combat_target() == player
        saw_chase |= enum_name(ai.combat_state) == 'APPROACH'
        saw_nav_moving |= 'MOVING' in str(ai.get_move_status()).upper()
        maximum_travel = max(maximum_travel, math.dist(xyz(enemy.get_actor_location()), xyz(initial_enemy_location)))
        minimum_distance = min(minimum_distance, math.hypot(enemy.get_actor_location().x - player.get_actor_location().x,
                                                          enemy.get_actor_location().y - player.get_actor_location().y))
        if state != previous_state:
            report['events'].append({'time': t, 'state': state})
            previous_state = state
        if not saw_valid_path and t > 1.:
            path = unreal.SamuraiEnemyAssetLibrary.query_navigation_path(world, enemy.get_actor_location(), player.get_actor_location(), enemy)
            saw_valid_path = len(path) >= 2
        if obstacle_route is None and saw_valid_path:
            obstacle_route = query_obstacle_detour()
        move = attacks.get_current_move()
        if attacks.is_attacking() and move:
            if first_move_time is None:
                first_move_time = t
            if attacks.attack_serial != previous_serial:
                report['events'].append({'time': t, 'event': 'autonomous_move', 'move': move.get_name(), 'serial': attacks.attack_serial})
                observed_moves[move.get_name()] = observed_moves.get(move.get_name(), 0) + 1
                previous_serial = attacks.attack_serial
            saw_attack_pose |= attacks.get_source_time() > .2 and enemy.mesh.get_anim_instance().get_current_active_montage() == move.montage
        if not BOSS_FSM and not LIFECYCLE and not TAP_PARRY and not TURNING and not PRESSURE and not ROOT_MOTION_AI and not LEAP_VISIBILITY and not LOW_GRAB_IMPACT and not RAPID_GUARD and not CAPTURE_STRONG and not CAPTURE_TAP and not guard_requested and health() < initial_health - .01:
            health_after_first_hit = health()
            first_damage_time = t
            key('RightMouseButton', True)
            guard_requested = True
            report['events'].append({'time': t, 'event': 'first_real_damage_then_hold_mapped_RMB', 'health': health_after_first_hit})
        if guard_requested and guard_established_health is None and combat.is_guard_defense_active():
            guard_established_health = health()
            guard_damage_count = int(feedback.damage_feedback_count)
            report['events'].append({'time': t, 'event': 'guard_established_after_real_reaction', 'health': guard_established_health,
                                     'prior_damage_contacts': guard_damage_count})
        if t - last_sample >= .05:
            report['samples'].append(snapshot())
            last_sample = t
        if LIFECYCLE:
            tick_navigation(t)
            return
        if TAP_PARRY or CAPTURE_TAP:
            tick_tap_parry(t)
            return
        if TURNING:
            tick_turning(t, dt)
            return
        if BOSS_FSM:
            tick_boss_fsm(t)
            return
        if PRESSURE:
            tick_pressure(t)
            return
        if ROOT_MOTION_AI:
            tick_root_motion_ai(t)
            return
        if LEAP_VISIBILITY:
            tick_leap_visibility(t)
            return
        if LOW_GRAB_IMPACT:
            tick_low_grab(t)
            return
        if RAPID_GUARD:
            tick_rapid_guard(t)
            return
        if CAPTURE_STRONG:
            tick_capture_strong(t)
            return
        if CAPTURE_IMPACT and first_damage_time is not None and t - first_damage_time >= .035:
            capture()
            return
        if CAPTURE and not CAPTURE_IMPACT and attacks.is_attacking() and ai.move_selection_count >= 2 and .48 <= attacks.get_source_time() <= .62:
            capture()
            return
        if not CAPTURE and first_move_time is not None and t - first_move_time > 18. and has_close_role_coverage(observed_moves):
            validate_behavior()
            return
        if t > 55.:
            if CAPTURE:
                raise RuntimeError('No autonomous attack reached the capture interval')
            validate_behavior()
    except Exception:
        report['status'] = 'failed'
        report['error'] = traceback.format_exc()
        unreal.log_error(report['error'])
        finish()


handle = unreal.register_slate_post_tick_callback(tick)
unreal.log('SAMURAI_ENEMY_PIE validation registered')
