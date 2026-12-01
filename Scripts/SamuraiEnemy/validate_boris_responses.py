"""Independent real-input Boris response/long-orbit validation.

Only authored arena PIE and mapped player keys are used. No production states,
assets, poses, actor positions, health or clocks are changed. Each case has a
fresh process; A/B differences are evaluated from actual commits/navigation.
"""
import json
import math
import os
import time
import traceback
import unreal

args = unreal.SystemLibrary.get_command_line().lower().split()
if '-samuraiborisresponses' not in args:
    raise RuntimeError('Use RunBorisResponseValidation.ps1; this script closes its dedicated editor.')
CASE = next((a.split('=', 1)[1] for a in args if a.startswith('-samuraiborisresponsecase=')), 'guard')
if CASE not in ('guard', 'attack', 'retreat', 'orbit'):
    raise RuntimeError('Response case must be Guard, Attack, Retreat or Orbit.')
MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
OUT = os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy', 'boris-responses-' + CASE + '.json')
report = dict(status='starting', case=CASE, map=MAP, checks=[], frames=[], responses=[], observations=[],
              starts=[], orbits=[], input_events=[], player_attacks=[], orbit_setup_steps=[], attack_setup_events=[],
              method='Fresh authored PIE, autonomous boss, real mapped player input only; no actor/health/AI/clock edits')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = pc = player = enemy = ai = combat = attacks = feedback = None
stage = 'load'
started = time.monotonic()
handle = None
held = set()
releases = {}
specs = {}
last_frame = None
orbit = None
last_observation = last_response = last_start = 0
last_guard_refresh = -100.
guard_repress_at = None
attack_stage = 'wait'
attack_attempt_at = -100.
attack_serial = -1
attack_enemy_serial = -1
attack_recovery_since = None
retreat_until = None
next_retreat_at = 5.
orbit_step_until = None
orbit_next_step_at = 0.
orbit_setup_serial = None
orbit_setup_complete = False
lock_sent = False
errors = {'commit': [], 'range': [], 'cooldown': [], 'delay': [], 'safe_boundary': [], 'source': [], 'recoil_as_retreat': []}


def enum(v):
    return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def dist(a, b):
    return math.dist(a[:2], b[:2])


def now():
    return float(unreal.GameplayStatics.get_time_seconds(world))


def health():
    return float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def key(name, down):
    if down == (name in held):
        return
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+key ' if down else '-key ') + name, pc)
    (held.add if down else held.remove)(name)
    report['input_events'].append(dict(time=now(), key=name, pressed=down))


def pulse(name):
    key(name, True)
    releases[name] = now() + .08


def check(ok, label, **detail):
    report['checks'].append(dict(passed=bool(ok), label=label, **detail))


def finish():
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    if world and pc:
        for name in list(held):
            key(name, False)
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    if report['status'] != 'failed':
        report['status'] = 'passed' if report['failures'] == 0 else 'failed'
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def frame():
    e, p = xyz(enemy.get_actor_location()), xyz(player.get_actor_location())
    distance = dist(e, p)
    vel = xyz(player.get_velocity())
    radial = sum(vel[i] * (p[i] - e[i]) for i in (0, 1)) / max(distance, .001)
    move = attacks.get_current_move()
    return dict(time=now(), enemy=e, player=p, distance=distance, health=health(),
                visible=ai.is_combat_target_visible(), combat=enum(ai.combat_state),
                transition_reason=str(ai.last_transition_reason), state_deadline=float(ai.state_deadline),
                attacking=attacks.is_attacking(), serial=int(attacks.attack_serial),
                end_count=int(attacks.attack_end_count), end_reason=enum(attacks.last_end_reason), recovery_until=float(enemy.attack_recovery_until),
                source=float(attacks.get_source_time()), phase=enum(attacks.get_attack_phase()),
                move=move.get_name() if move else None, yaw=float(enemy.get_actor_rotation().yaw),
                nav=enum(ai.get_move_status()), own_montage=bool(move and enemy.mesh.get_anim_instance().montage_is_playing(move.montage)),
                player_action=enum(combat.get_current_action()), player_phase=enum(combat.get_current_phase()),
                player_serial=int(combat.action_serial), player_damage_count=int(combat.damage_application_count),
                guard=combat.is_guard_defense_active(), block_recoil=combat.is_block_recoil_active(),
                blocks=int(combat.block_hit_count), walking=player.character_movement.is_moving_on_ground(),
                incoming_reaction=feedback.is_strong_hit_reacting(), radial_speed=radial,
                observation_count=int(ai.player_observation_count), response_count=int(ai.player_response_count),
                pending=enum(ai.pending_player_cue), pending_serial=int(ai.player_cue_action_serial),
                observed_at=float(ai.player_cue_observed_at), ready_at=float(ai.player_cue_ready_at),
                orbit=int(ai.strafe_count), side=int(ai.strafe_direction), segments=int(ai.strafe_segment_count),
                destination=xyz(ai.strafe_destination), orbit_completed=int(ai.strafe_completed_count), orbit_interrupted=int(ai.strafe_interrupted_count))


def observe(row):
    global last_frame, last_observation, last_response, last_start, orbit
    report['frames'].append(row)
    if row['player_action'].startswith('LIGHT'):
        if not any(a['serial'] == row['player_serial'] for a in report['player_attacks']):
            report['player_attacks'].append(dict(serial=row['player_serial'], time=row['time']))
    if row['observation_count'] > last_observation:
        report['observations'].append({k: row[k] for k in ('time', 'pending', 'pending_serial', 'observed_at', 'ready_at', 'observation_count')})
        last_observation = row['observation_count']
        if CASE == 'guard' and row['pending'] == 'RETREAT':
            errors['recoil_as_retreat'].append(row)
    if int(ai.move_selection_count) > last_start:
        last_start = int(ai.move_selection_count)
        name = row['move']
        spec = specs.get(name)
        start = dict(time=float(ai.last_move_start_time), serial=int(ai.last_selected_attack_serial), move=name,
                     role=spec['role'] if spec else None, distance=float(ai.last_move_start_distance),
                     reason=str(ai.last_move_selection_reason))
        if not spec or not spec['min'] - .05 <= start['distance'] <= spec['max'] + .05:
            errors['range'].append(start)
        prior = next((s for s in reversed(report['starts']) if s['move'] == name), None)
        if prior and start['time'] + .001 < prior['time'] + spec['cooldown']:
            errors['cooldown'].append(start)
        report['starts'].append(start)
    if row['response_count'] > last_response:
        last_response = row['response_count']
        response = dict(cue=enum(ai.last_player_response), time=float(ai.last_player_response_at),
                        observed=float(ai.last_player_response_observed_at), ready=float(ai.last_player_response_ready_at),
                        action_serial=int(ai.last_player_response_action_serial), reason=str(ai.last_player_response_reason),
                        matched=bool(ai.last_player_response_matched_role), whiff=bool(ai.last_player_response_was_whiff),
                        actor_origin=row['enemy'], combat=row['combat'], move=row['move'],
                        serial=row['serial'], max_actual_travel=0., real_montage_seen=False)
        actual_start = next((s for s in reversed(report['starts']) if abs(s['time'] - response['time']) < .001), None)
        response['committed_role'] = actual_start['role'] if actual_start else None
        report['responses'].append(response)
        if response['ready'] - response['observed'] < float(enemy.config.player_response_delay_min) - .0001 or response['time'] + .0001 < response['ready']:
            errors['delay'].append(response)
        if row['attacking'] and not actual_start:
            errors['safe_boundary'].append(response)
        if response['time'] + .0001 < row['recovery_until']:
            errors['safe_boundary'].append(response)
        if CASE == 'guard' and response['cue'] == 'RETREAT':
            errors['recoil_as_retreat'].append(response)
        # One sample margin covers game-thread Think preceding the Slate observer;
        # no input event is itself treated as proof of an accepted player action.
        nearby = [f for f in report['frames'] if response['observed'] - .075 <= f['time'] <= response['observed'] + .075]
        cue = response['cue']
        valid = True
        if cue == 'SUSTAINEDGUARD':
            previous = [f for f in report['frames'] if response['observed'] - float(enemy.config.guard_observe_seconds) - .075 <= f['time'] <= response['observed'] + .05]
            guarded = [f for f in previous if f['guard'] and f['visible']]
            valid = bool(guarded) and guarded[-1]['time'] - guarded[0]['time'] >= float(enemy.config.guard_observe_seconds) - .10
        elif cue in ('ATTACKCOMMITTED', 'ATTACKRECOVERY'):
            phases = ('WINDUP', 'ACTIVE') if cue == 'ATTACKCOMMITTED' else ('RECOVERY',)
            valid = any(f['visible'] and f['player_serial'] == response['action_serial'] and f['player_action'].startswith('LIGHT') and f['player_phase'] in phases for f in nearby)
        elif cue == 'RETREAT':
            previous = [f for f in report['frames'] if response['observed'] - float(enemy.config.retreat_observe_seconds) - .075 <= f['time'] <= response['observed'] + .05]
            moving = [f for f in previous if f['visible'] and f['walking'] and not f['block_recoil'] and not f['incoming_reaction'] and f['radial_speed'] >= float(enemy.config.retreat_observe_speed)]
            valid = bool(moving) and moving[-1]['time'] - moving[0]['time'] >= float(enemy.config.retreat_observe_seconds) - .10
        if not valid:
            errors['source'].append(response)
    for response in report['responses']:
        if response['committed_role'] and row['serial'] == response['serial'] and row['own_montage'] and row['source'] > .03:
            response['real_montage_seen'] = True
        moving_response = (response['committed_role'] and row['serial'] == response['serial'] and row['attacking']) or (not response['committed_role'] and row['combat'] == response['combat'] and row['nav'] == 'MOVING' and not row['attacking'])
        if 0. <= row['time'] - response['time'] <= .9 and moving_response:
            response['max_actual_travel'] = max(response['max_actual_travel'], dist(row['enemy'], response['actor_origin']))
    if last_frame and row['end_count'] > last_frame['end_count'] and row['end_reason'] not in ('COMPLETED', 'TAPPARRIED'):
        errors['commit'].append(dict(reason='Player observation must not cancel a committed enemy attack', previous=last_frame, current=row))
    if last_frame and row['attacking'] and last_frame['attacking'] and row['serial'] == last_frame['serial']:
        spec = specs[row['move']]
        yaw_delta = abs((row['yaw'] - last_frame['yaw'] + 180.) % 360. - 180.)
        if row['move'] != last_frame['move'] or row['source'] + .0001 < last_frame['source'] or row['nav'] == 'MOVING':
            errors['commit'].append([last_frame, row])
        if min(row['source'], last_frame['source']) > spec['tracking_end'] + .03 and yaw_delta > .05:
            errors['commit'].append([last_frame, row])
        if row['response_count'] != last_frame['response_count']:
            errors['safe_boundary'].append([last_frame, row])
    if row['combat'] == 'ORBIT':
        if orbit is None or orbit['index'] != row['orbit']:
            orbit = dict(index=row['orbit'], start=row['time'], sides=[], signed_tangent=0., travel=0., max_segments=0,
                         destinations=[], completed_baseline=row['orbit_completed'], interrupted_baseline=row['orbit_interrupted'],
                         entry_reason=row['transition_reason'], deadline=row['state_deadline'],
                         entry_distance=row['distance'], entry_player=row['player'], last=row)
            report['orbits'].append(orbit)
        if not orbit['destinations'] or dist(orbit['destinations'][-1], row['destination']) > 1.:
            orbit['destinations'].append(row['destination'])
        if row['side'] not in orbit['sides']:
            orbit['sides'].append(row['side'])
        a = orbit['last']
        radial = [a['enemy'][i] - a['player'][i] for i in (0, 1)]
        r = max(.001, math.hypot(*radial))
        delta = [row['enemy'][i] - a['enemy'][i] for i in (0, 1)]
        orbit['signed_tangent'] += row['side'] * (-radial[1] * delta[0] + radial[0] * delta[1]) / r
        orbit['travel'] += math.hypot(*delta)
        orbit['max_segments'] = max(orbit['max_segments'], row['segments'])
        orbit['last'] = row
    elif orbit is not None:
        orbit.update(end=row['time'], duration=row['time'] - orbit['start'], completed=row['orbit_completed'] > orbit['completed_baseline'])
        orbit.pop('last', None)
        orbit = None
    last_frame = row


def outcomes():
    result = []
    for r in report['responses']:
        if r['cue'] == 'SUSTAINEDGUARD' and r['committed_role'] == 'FINISHER' and r['real_montage_seen']:
            result.append('guard_finisher')
        if r['cue'] in ('ATTACKCOMMITTED', 'ATTACKRECOVERY'):
            if r['committed_role'] == 'PRESSURE' and r['real_montage_seen']:
                result.append('attack_pressure')
            elif r['combat'] in ('ORBIT', 'APPROACH') and r['max_actual_travel'] > 25.:
                result.append('attack_' + r['combat'].lower())
        if r['cue'] == 'RETREAT':
            if r['committed_role'] == 'GAPCLOSER' and r['real_montage_seen'] and r['max_actual_travel'] > 25.:
                result.append('retreat_gapcloser')
            elif r['combat'] == 'APPROACH' and r['max_actual_travel'] > 25.:
                result.append('retreat_pursuit')
    if CASE == 'orbit' and long_orbits():
        result.append('long_orbit')
    return sorted(set(result))


def long_orbits():
    return [o for o in report['orbits'] if o.get('completed') and o.get('duration', 0.) >= float(enemy.config.strafe_seconds_min) - .10
            and o.get('duration', 0.) <= float(enemy.config.strafe_seconds_max) + .15
            and o['max_segments'] >= 2 and len(o['destinations']) >= 2 and len(o['sides']) == 1
            and o['signed_tangent'] >= 200.
            and o['travel'] >= max(300., float(enemy.config.strafe_seconds_min) * float(enemy.config.strafe_speed) * .65)]


def validate():
    result = outcomes()
    check(bool(report['starts']) and ai.get_combat_target() == player, 'Authored perception and autonomous commitments actually engage the player')
    check(not errors['delay'] and (bool(report['responses']) or CASE == 'orbit'), 'Consumed responses occur only after the configured delay from a visible completed observation', errors=errors['delay'])
    check(not errors['source'], 'Independent rendered player actions/physical velocity precede consumed observations', errors=errors['source'])
    check(not errors['safe_boundary'], 'Observation consumption respects full execution and extra recovery ownership', errors=errors['safe_boundary'])
    check(not errors['commit'], 'Already committed attack serial, source clock, root navigation ownership and lock-facing survive observations', errors=errors['commit'])
    check(not errors['range'] and not errors['cooldown'], 'Every response/ordinary attack keeps its actual authored range and cooldown gates', range_errors=errors['range'], cooldown_errors=errors['cooldown'])
    check(health() > 0. and enemy.get_health() > 0. and ai.navigation_failures == 0, 'Real health and navigation survive the uninterrupted case')
    if CASE == 'guard':
        check('guard_finisher' in result, 'Sustained actual guard produces at least one real Finisher commitment, not merely a debug response count')
        check(combat.block_hit_count > 0 and any(f['block_recoil'] for f in report['frames']) and not errors['recoil_as_retreat'], 'Real stationary blocks/recoil are observed without being classified as voluntary retreat', errors=errors['recoil_as_retreat'])
        check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton') for e in report['input_events']), 'Guard A/B case uses only lock and actual guard input')
    elif CASE == 'attack':
        check(len(report['player_attacks']) >= 2 and all(all(any(f['player_serial'] == a['serial'] and f['player_phase'] == phase for f in report['frames']) for phase in ('WINDUP', 'ACTIVE', 'RECOVERY')) for a in report['player_attacks'][:2]), 'At least two real LMB attacks visibly reach recovery')
        check(any(x.startswith('attack_') for x in result), 'Observed player swings/recovery provoke an actual Pressure commitment, orbit or approach')
        check(any(r['cue'] == 'ATTACKRECOVERY' for r in report['responses']), 'An actual player recovery is observed and consumed after its own delay')
        check(combat.precision_defense_count == 0 and combat.counter_skill_count == 0, 'Released guard ensures LMB exercises normal attacks, not the precision Counter route')
    elif CASE == 'retreat':
        check(any(x.startswith('retreat_') for x in result), 'Observed physical retreat causes an actual gap closer or pursuing displacement')
        moving = [f for f in report['frames'] if f['radial_speed'] >= float(enemy.config.retreat_observe_speed) and not f['block_recoil'] and f['walking']]
        check(len(moving) >= 10 and any(e['key'] == 'S' and e['pressed'] for e in report['input_events']), 'Mapped S/Shift creates sustained real retreat rather than contact recoil')
    else:
        complete = long_orbits()
        presses = [s for s in report['orbit_setup_steps'] if s['pressed']]
        check(bool(presses) and all(s['phase'] == 'RECOVERY' and specs[s['move']]['role'] == 'FINISHER'
                                  and s['walking'] and not s['block_recoil'] and not s['incoming_reaction'] for s in presses),
              'Orbit spacing is opened only with actual mapped short S steps during a real Finisher recovery', setup_steps=report['orbit_setup_steps'])
        check(bool(complete), 'A complete long orbit travels at least max(300cm, minDuration*speed*.65), with 200cm fixed-side tangent travel and multiple navigation segments',
              complete_orbits=complete, all_orbits=report['orbits'])
        check(any(o['entry_reason'] == 'FinisherSpaceOpened' and o['entry_distance'] > 195.
                  and o['end'] >= o['deadline'] - .05
                  and any(dist(o['entry_player'], s['player']) > 10. for s in presses if s['time'] < o['start']) for o in complete),
              'Autonomous Finisher completion uses the genuinely opened spacing and the full original orbit deadline')
        check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton', 'S') for e in report['input_events'])
              and not report['player_attacks'], 'Orbit case uses only lock, held guard and actual short backward steps, without scripted enemy actions')
    report.update(actual_outcomes=result, statistics=dict(starts=len(report['starts']), responses=len(report['responses']),
                  observations=len(report['observations']), completed_long_orbits=len(long_orbits()), player_attacks=len(report['player_attacks']),
                  health=health(), blocks=int(combat.block_hit_count)))
    finish()


def drive(row):
    global last_guard_refresh, guard_repress_at, attack_stage, attack_attempt_at, attack_serial, retreat_until, next_retreat_at
    global orbit_step_until, orbit_next_step_at, orbit_setup_serial, orbit_setup_complete
    global attack_enemy_serial, attack_recovery_since
    t = row['time']
    if CASE == 'guard':
        if guard_repress_at is not None:
            if t >= guard_repress_at:
                key('RightMouseButton', True)
                last_guard_refresh, guard_repress_at = t, None
        elif t - last_guard_refresh > 2.2 and row['combat'] != 'ORBIT' and row['phase'] == 'RECOVERY':
            key('RightMouseButton', False)
            guard_repress_at = t + .12
        else:
            key('RightMouseButton', True)
    elif CASE == 'attack':
        attack_spec = specs.get(row['move'])
        enemy_recovery_left = ((attack_spec['length'] - row['source']) / attack_spec['rate']
                               + attack_spec['extra_recovery']) if attack_spec and row['phase'] == 'RECOVERY' else 0.
        if attack_stage == 'wait':
            key('RightMouseButton', True)
            # Give Block's real recovery and a complete Light active phase room
            # to finish. A short Probe tail is not a safe 1.8-second punish.
            if (t - attack_attempt_at > 1.8 and not row['incoming_reaction'] and not row['block_recoil']
                    and row['walking'] and enemy_recovery_left >= .95):
                key('RightMouseButton', False)
                attack_attempt_at, attack_serial, attack_stage = t, row['player_serial'], 'release'
                attack_enemy_serial, attack_recovery_since = row['serial'], None
                report['attack_setup_events'].append(dict(event='release_guard', time=t, enemy_serial=row['serial'],
                    enemy_move=row['move'], enemy_recovery_left=enemy_recovery_left, player_action=row['player_action'], player_phase=row['player_phase']))
        elif attack_stage == 'release':
            if row['serial'] != attack_enemy_serial or enemy_recovery_left < .70 or row['incoming_reaction'] or t - attack_attempt_at > .55:
                key('RightMouseButton', True)
                attack_attempt_at, attack_stage = t, 'wait'
            elif (row['player_action'] == 'NONE' and row['player_phase'] == 'NONE'
                  and not row['guard'] and not combat.is_guard_action_protected()):
                # IsGuardDefenseActive=false alone still permits BLOCK/RECOVERY.
                # Wait for actual ability release before sending the LMB edge.
                pulse('LeftMouseButton')
                attack_attempt_at, attack_stage = t, 'swing'
                report['attack_setup_events'].append(dict(event='press_light', time=t, player_serial=row['player_serial'],
                    player_action=row['player_action'], player_phase=row['player_phase'], enemy_serial=row['serial'],
                    enemy_move=row['move'], enemy_recovery_left=enemy_recovery_left))
        elif attack_stage == 'swing':
            if row['player_serial'] != attack_serial and row['player_action'].startswith('LIGHT'):
                attack_serial = row['player_serial']
                attack_stage = 'recover'
                report['attack_setup_events'].append(dict(event='accepted_light', time=t, player_serial=attack_serial, player_phase=row['player_phase']))
            elif t - attack_attempt_at > .3:
                key('RightMouseButton', True)
                attack_attempt_at, attack_stage = t, 'wait'
        elif attack_stage == 'recover':
            if row['player_serial'] == attack_serial and row['player_action'].startswith('LIGHT') and row['player_phase'] == 'RECOVERY':
                if attack_recovery_since is None:
                    attack_recovery_since = t
                if t - attack_recovery_since >= .12:
                    # The real Recovery has been sampled for several Thinks.
                    # Resume defense through the normal cancellation matrix;
                    # never wait unguarded through the entire long Light tail.
                    key('RightMouseButton', True)
                    attack_stage = 'reguard'
                    report['attack_setup_events'].append(dict(event='guard_after_recovery', time=t,
                        player_serial=attack_serial, observed_recovery_since=attack_recovery_since))
            elif not row['player_action'].startswith('LIGHT') or row['player_phase'] == 'NONE':
                key('RightMouseButton', True)
                attack_attempt_at, attack_stage = t, 'wait'
        elif attack_stage == 'reguard' and (row['guard'] or not row['player_action'].startswith('LIGHT')):
            attack_attempt_at, attack_stage = t, 'wait'
    elif CASE == 'retreat':
        if retreat_until is not None:
            key('RightMouseButton', False)
            if t >= retreat_until or row['distance'] >= 660. or not row['walking'] or row['incoming_reaction']:
                key('S', False)
                key('LeftShift', False)
                retreat_until, next_retreat_at = None, t + 2.5
                key('RightMouseButton', True)
        else:
            key('RightMouseButton', True)
            if t >= next_retreat_at and row['walking'] and not row['block_recoil'] and not row['incoming_reaction'] and row['distance'] < 410. and row['phase'] == 'RECOVERY':
                key('RightMouseButton', False)
                key('S', True)
                key('LeftShift', True)
                retreat_until = t + .65
    else:
        # Guard stays held. Only a genuine post-hit Finisher recovery permits
        # movement. Short separate physical steps open room without keeping a
        # Retreat observation alive through the subsequent orbit deadline.
        key('RightMouseButton', True)
        if row['combat'] == 'ORBIT':
            key('S', False)
            orbit_step_until = None
            orbit_setup_complete = True
            return
        if orbit_setup_complete:
            if long_orbits():
                return
            # A legitimate response/path interruption is recorded, not renamed
            # as completion. Another naturally selected Finisher may open a
            # later real opportunity; no enemy state is reset for the retry.
            orbit_setup_complete = False
            orbit_next_step_at = t + .3
            return
        same_recovery = (row['serial'] == orbit_setup_serial and row['phase'] == 'RECOVERY'
                         and row['walking'] and not row['incoming_reaction'])
        if orbit_step_until is not None:
            if t >= orbit_step_until or row['distance'] >= 208. or not same_recovery:
                key('S', False)
                report['orbit_setup_steps'].append(dict(pressed=False, time=t, serial=row['serial'], move=row['move'],
                    phase=row['phase'], distance=row['distance'], player=row['player'], radial_speed=row['radial_speed']))
                orbit_step_until = None
                orbit_next_step_at = t + .16
            return
        spec = specs.get(row['move'])
        if (t >= orbit_next_step_at and row['walking'] and not row['block_recoil'] and not row['incoming_reaction']
                and abs(row['radial_speed']) < 20. and row['phase'] == 'RECOVERY'
                and spec and spec['role'] == 'FINISHER' and row['distance'] < 212.):
            orbit_setup_serial = row['serial']
            key('S', True)
            orbit_step_until = t + .09
            report['orbit_setup_steps'].append(dict(pressed=True, time=t, serial=row['serial'], move=row['move'],
                phase=row['phase'], distance=row['distance'], player=row['player'], radial_speed=row['radial_speed'],
                walking=row['walking'], block_recoil=row['block_recoil'], incoming_reaction=row['incoming_reaction']))


def tick(dt):
    global stage, world, pc, player, enemy, ai, combat, attacks, feedback, lock_sent, specs
    try:
        if time.monotonic() - started > 180.:
            raise RuntimeError('Response PIE timed out in ' + stage)
        if stage == 'load':
            current = editor.get_editor_world()
            if (not current or current.get_name() != 'L_BorisCombatArena') and not level.load_level(MAP):
                raise RuntimeError('Missing authored arena')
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
            if not pc or not player or len(enemies) != 1:
                return
            enemy, ai = enemies[0], enemies[0].get_controller()
            if not isinstance(ai, unreal.SamuraiEnemyAIController):
                return
            combat, attacks, feedback = player.combat, enemy.attacks, player.incoming_hit_feedback
            specs = {m.get_name(): dict(role=enum(m.role), min=float(m.min_range), max=float(m.max_range),
                     cooldown=float(m.cooldown), tracking_end=float(m.tracking_end_time),
                     length=float(m.montage.get_editor_property('sequence_length')),
                     rate=max(.01, float(m.play_rate) * float(m.montage.get_editor_property('rate_scale'))),
                     extra_recovery=float(m.post_attack_recovery_seconds)) for m in enemy.config.moves if m and m.montage}
            report['specs'] = specs
            report['config'] = {k: float(getattr(enemy.config, k)) for k in ('player_response_delay_min', 'player_response_delay_max',
                'guard_observe_seconds', 'retreat_observe_seconds', 'retreat_observe_speed', 'strafe_seconds_min', 'strafe_seconds_max', 'orbit_minimum_seconds')}
            report['status'], stage = 'running', 'observe'
            key('RightMouseButton', True)
            return
        t = now()
        for name in list(releases):
            if t >= releases[name]:
                key(name, False)
                del releases[name]
        if t > .5 and not lock_sent:
            pulse('MiddleMouseButton')
            lock_sent = True
        row = frame()
        observe(row)
        drive(row)
        result = outcomes()
        if CASE == 'guard':
            ready = 'guard_finisher' in result
        elif CASE == 'attack':
            ready = (any(x.startswith('attack_') for x in result) and len(report['player_attacks']) >= 2
                and all(any(f['player_serial'] == a['serial'] and f['player_phase'] == 'RECOVERY' for f in report['frames']) for a in report['player_attacks'][:2])
                and any(r['cue'] == 'ATTACKRECOVERY' for r in report['responses']))
        elif CASE == 'retreat':
            ready = any(x.startswith('retreat_') for x in result)
        else:
            ready = bool(long_orbits())
        if health() <= 0. or enemy.get_health() <= 0. or t >= 65. or (ready and t >= 10. and not row['attacking']):
            validate()
    except Exception:
        report['status'], report['error'] = 'failed', traceback.format_exc()
        unreal.log_error(report['error'])
        finish()


handle = unreal.register_slate_post_tick_callback(tick)
unreal.log('BORIS_RESPONSE validation registered: ' + CASE)
