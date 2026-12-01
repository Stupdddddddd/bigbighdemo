"""Real-input close-moving and neutral-orbit sampling in a fresh authored PIE.

Baseline reports observations without asserting the proposed movement behavior.
Capture is a separate visual mode (10 PNGs per simulated second); its temporary
maximum world step is restored. No AI/asset/health/actor-position writes occur.
"""
import datetime
import json
import math
import os
import time
import traceback
import unreal

args = unreal.SystemLibrary.get_command_line().lower().split()
if '-samuraiborislocomotion' not in args:
    raise RuntimeError('Use RunBorisLocomotionValidation.ps1; this closes its own editor process.')
CASE = next((a.split('=', 1)[1] for a in args if a.startswith('-samuraiborislocomotioncase=')), 'closemoving')
if CASE not in ('closemoving', 'neutralorbit'):
    raise RuntimeError('Case must be CloseMoving or NeutralOrbit.')
BASELINE = '-samuraiborislocomotionbaseline' in args
CAPTURE = '-samuraienemypiecapture' in args
MODE = 'baseline' if BASELINE else 'validation'
MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
ROOT = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy'))
OUTPUT = os.path.join(ROOT, 'boris-locomotion-' + CASE + '-' + MODE + ('-capture' if CAPTURE else '') + '.json')
STAMP = datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
IMAGES = os.path.join(ROOT, 'BorisLocomotion', CASE + '-' + MODE + '-' + STAMP)
report = dict(status='starting', case=CASE, baseline=BASELINE, capture=CAPTURE, map=MAP,
              frames=[], inputs=[], captures=[], checks=[], transitions=[], orbits=[],
              scope='Mapped player keys and autonomous authored boss only. No forced AI, actor, health or pose changes.',
              visual_timing_scope='PNG capture is 10fps simulation time, not a hardware performance or wall-clock cadence measurement.')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = pc = player = enemy = ai = combat = attacks = anim = settings = None
original_max_delta = None
handle = None
stage = 'load'
held = set()
wall_started = time.monotonic()
last_time = -1.
lock_release = None
close_started = None
last_capture = -1.
orbit = None
optional_properties = []
optional_ai_properties = []


def enum(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def xyz(value):
    return [float(value.x), float(value.y), float(value.z)]


def now():
    return float(unreal.GameplayStatics.get_time_seconds(world))


def angle(a, b):
    return (a - b + 180.) % 360. - 180.


def key(name, down):
    if down == (name in held):
        return
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+key ' if down else '-key ') + name, pc)
    (held.add if down else held.remove)(name)
    report['inputs'].append(dict(time=now(), key=name, pressed=down))


def bone(name):
    transform = enemy.mesh.get_socket_transform(name, unreal.RelativeTransformSpace.RTS_COMPONENT)
    q = transform.rotation
    return dict(position=xyz(transform.translation), rotation=[float(q.x), float(q.y), float(q.z), float(q.w)])


def optional_value(value):
    if isinstance(value, (int, float, bool, str)):
        return value
    if hasattr(value, 'x') and hasattr(value, 'y') and hasattr(value, 'z'):
        return xyz(value)
    try:
        return [float(v) for v in value]
    except (TypeError, ValueError):
        return str(value)


def snapshot():
    e, p, velocity = xyz(enemy.get_actor_location()), xyz(player.get_actor_location()), xyz(enemy.get_velocity())
    yaw = float(enemy.get_actor_rotation().yaw)
    radians = math.radians(yaw)
    local = [math.cos(radians) * velocity[0] + math.sin(radians) * velocity[1],
             -math.sin(radians) * velocity[0] + math.cos(radians) * velocity[1]]
    move = attacks.get_current_move()
    home = xyz(enemy.home_location)
    return dict(time=now(), enemy=e, player=p, distance=math.dist(e[:2], p[:2]),
                player_velocity=xyz(player.get_velocity()), velocity=velocity, local_velocity=local,
                speed=math.hypot(*velocity[:2]), yaw=yaw,
                combat=enum(ai.combat_state), encounter=enum(ai.encounter_state), state=enum(enemy.state),
                reason=str(ai.last_transition_reason), deadline=float(ai.state_deadline), nav=enum(ai.get_move_status()),
                visible=ai.is_combat_target_visible(), actual_los=bool(ai.line_of_sight_to(player)),
                player_bearing=angle(math.degrees(math.atan2(p[1]-e[1],p[0]-e[0])),yaw),
                ai_enabled=bool(enemy.ai_enabled), enemy_health=float(enemy.get_health()),
                target_is_player=ai.get_combat_target() == player,
                enemy_home_distance=math.dist(e[:2],home[:2]),player_home_distance=math.dist(p[:2],home[:2]),
                phase=enum(attacks.get_attack_phase()),
                attacking=attacks.is_attacking(), serial=int(attacks.attack_serial), source=float(attacks.get_source_time()),
                move=move.get_name() if move else None, end_count=int(attacks.attack_end_count),
                move_start_distance=float(ai.last_move_start_distance),
                last_end_reason=enum(attacks.last_end_reason),last_ended_serial=int(attacks.last_ended_attack_serial),
                last_blocked_serial=int(getattr(attacks,'last_blocked_attack_serial',-1)),
                last_blocked_defender_is_player=getattr(attacks,'last_blocked_defender',None) == player,
                ground_speed=float(anim.ground_speed), direction=float(anim.movement_direction),
                jog_weight=float(anim.current_jog_weight), jog_rate=float(anim.current_jog_play_rate),
                evaluated_diagnostics={name: optional_value(getattr(anim, name)) for name in optional_properties},
                navigation_diagnostics={name: optional_value(getattr(ai, name)) for name in optional_ai_properties},
                bones={name: bone(name) for name in ('pelvis', 'spine_03', 'foot_l', 'foot_r', 'hand_l', 'hand_r')},
                player_health=float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value')),
                player_action=enum(combat.get_current_action()), player_phase=enum(combat.get_current_phase()),
                player_can_move=combat.can_move(), player_walking=player.character_movement.is_moving_on_ground(),
                player_move_intent=float(combat.get_movement_intent_magnitude()),
                player_move_direction=xyz(combat.get_movement_intent_direction()),
                player_input_vector=[float(player.move_input.x),float(player.move_input.y)],
                player_locked=player.samurai_camera.get_focus_target() == enemy,
                player_knockdown=enum(player.incoming_hit_feedback.knockdown_state),
                guard=combat.is_guard_defense_active(), block_recoil=combat.is_block_recoil_active(),
                incoming_reaction=player.incoming_hit_feedback.is_strong_hit_reacting(),
                blocks=int(combat.block_hit_count), taps=int(combat.tap_parry_count),
                orbit_index=int(ai.strafe_count), side=int(ai.strafe_direction), segments=int(ai.strafe_segment_count),
                destination=xyz(ai.strafe_destination), completed=int(ai.strafe_completed_count),
                interrupted=int(ai.strafe_interrupted_count), keys=sorted(held))


def observe(row):
    global orbit
    previous = report['frames'][-1] if report['frames'] else None
    if previous and row['combat'] != previous['combat']:
        report['transitions'].append(dict(time=row['time'], previous=previous['combat'], current=row['combat'],
                                          reason=row['reason'], distance=row['distance'], speed=row['speed']))
    report['frames'].append(row)
    if row['combat'] == 'ORBIT':
        if orbit is None or orbit['index'] != row['orbit_index']:
            orbit = dict(index=row['orbit_index'], start=row['time'], entry_reason=row['reason'],
                         sides=[], travel=0., signed_tangent=0., max_segments=0,
                         completed_before=row['completed'], last=row)
            report['orbits'].append(orbit)
        if row['side'] not in orbit['sides']:
            orbit['sides'].append(row['side'])
        a = orbit['last']
        delta = [row['enemy'][i] - a['enemy'][i] for i in (0, 1)]
        radial = [a['enemy'][i] - a['player'][i] for i in (0, 1)]
        radius = max(1., math.hypot(*radial))
        orbit['travel'] += math.hypot(*delta)
        orbit['signed_tangent'] += row['side'] * (-radial[1] * delta[0] + radial[0] * delta[1]) / radius
        orbit['max_segments'] = max(orbit['max_segments'], row['segments'])
        orbit['last'] = row
    elif orbit is not None:
        orbit.update(end=row['time'], duration=row['time'] - orbit['start'],
                     completed=row['completed'] > orbit['completed_before'])
        orbit.pop('last', None)
        orbit = None


def quantile(values, fraction):
    if not values:
        return 0.
    values = sorted(values)
    return values[min(len(values)-1, max(0, math.ceil(len(values)*fraction)-1))]


def guard_press_statistics(rows):
    events = []
    prior_count = 0
    for index,row in enumerate(rows):
        nav = row.get('navigation_diagnostics',{})
        count = int(nav.get('guard_press_count',0))
        if count <= prior_count:
            continue
        prior_count = count
        source = int(nav.get('guard_press_source_attack_serial',-1))
        history = rows[:index+1]
        source_move = next((r['move'] for r in reversed(history) if r['serial'] == source and r['move']),None)
        actual_blocks = [b['time'] for a,b in zip(history,history[1:]) if b['blocks'] > a['blocks']
                         and b.get('last_blocked_serial') == source and b.get('last_blocked_defender_is_player')]
        start = float(nav.get('guard_press_started_at',row['time']))
        event = dict(index=count,source_serial=source,source_move=source_move,start=start,
            deadline=float(nav.get('guard_press_until',start)),entry_distance=row['distance'],
            actual_block_times=actual_blocks,source_completed=row['last_ended_serial']==source and row['last_end_reason']=='COMPLETED',
            source_pressure=report.get('move_specs',{}).get(source_move,{}).get('role')=='PRESSURE',
            entry_guard=row['guard'],travel=0.,inward_travel=0.,attacked_while_active=False)
        previous = row
        for after in rows[index+1:]:
            later = after.get('navigation_diagnostics',{})
            if int(later.get('guard_press_count',0)) != count:
                break
            active = bool(later.get('guard_press_active',False))
            event['attacked_while_active'] |= active and after['attacking']
            if 'end' not in event:
                if not previous['attacking'] and not after['attacking']:
                    delta = [after['enemy'][i]-previous['enemy'][i] for i in (0,1)]
                    toward = [previous['player'][i]-previous['enemy'][i] for i in (0,1)]
                    event['travel'] += math.hypot(*delta)
                    event['inward_travel'] += sum(x*y for x,y in zip(delta,toward))/max(1.,math.hypot(*toward))
                if not active:
                    event.update(end=after['time'],duration=after['time']-start,
                                 exit_reason=str(later.get('last_guard_press_exit_reason','')))
            if after['attacking'] and after['serial'] != source:
                spec = report.get('move_specs',{}).get(after['move'],{})
                distance = after['move_start_distance']
                event['following_attack'] = dict(move=after['move'],serial=after['serial'],role=spec.get('role'),
                    time=after['time'],distance=distance,legal=spec.get('minimum',float('inf'))<=distance<=spec.get('maximum',-1.))
                break
            if after['combat'] == 'ORBIT':
                event['following_orbit'] = dict(time=after['time'],reason=after['reason'])
                break
            previous = after
        event['observed_until'] = min(rows[-1]['time'],event.get('end',rows[-1]['time']))
        events.append(event)
    return events


def guard_cooling_orbits(rows):
    events = []
    for index,row in enumerate(rows):
        if row['combat'] != 'ORBIT' or row['reason'] != 'GuardFollowUpsCooling':
            continue
        if index and rows[index-1]['combat']=='ORBIT' and rows[index-1]['orbit_index']==row['orbit_index']:
            continue
        source = int(row.get('navigation_diagnostics',{}).get('guard_press_source_attack_serial',-1))
        history = rows[:index+1]
        move = next((r['move'] for r in reversed(history) if r['serial']==source and r['move']),None)
        actual_block = any(b['blocks']>a['blocks'] and b.get('last_blocked_serial')==source
                           and b.get('last_blocked_defender_is_player') for a,b in zip(history,history[1:]))
        events.append(dict(time=row['time'],source_serial=source,source_move=move,
            confirmed=actual_block and row['last_ended_serial']==source and row['last_end_reason']=='COMPLETED'
            and report.get('move_specs',{}).get(move,{}).get('role')=='PRESSURE' and row['guard']))
    return events


def statistics():
    rows = report['frames']
    times, bone_steps, direction_steps, acceleration, pairs = {}, [], [], [], []
    zero_crossings = reversals = 0
    active_near_seconds = passive_seconds = active_travel = 0.
    active_near_neutral_seconds = 0.
    stop_events, stop_bursts, clean_bone_steps, phase_errors, weight_errors = [], [], [], [], []
    clean_seconds = 0.
    gait_pairs = gait_advances = 0
    had_engagement = False
    near_los_streak = near_los_seconds = 0.
    lost_close_engagement = []
    idle_arrival_spells = []
    idle_arrival = None
    move_ack_sides = []
    shortest_clip = max(.01, min(report.get('jog_clip_lengths',[1.]),default=1.))
    for a, b in zip(rows, rows[1:]):
        dt = b['time'] - a['time']
        if dt <= 0.:
            continue
        times[a['combat']] = times.get(a['combat'], 0.) + dt
        had_engagement |= a['encounter'] == 'ENGAGED'
        leash = report.get('config',{}).get('leash_radius',0.)
        live_near_los = had_engagement and all(
            r.get('actual_los',False) and r.get('ai_enabled',False) and r['distance'] <= 650.
            and r['player_health'] > 0. and r.get('enemy_health',0.) > 0.
            and max(r.get('enemy_home_distance',float('inf')),r.get('player_home_distance',float('inf'))) < leash
            for r in (a,b))
        near_los_streak = near_los_streak+dt if live_near_los else 0.
        if live_near_los:
            near_los_seconds += dt
        # Initial FOV acquisition, genuine occlusion, death, disabled AI and
        # leash exit are excluded. Allow several 50ms Think samples to react.
        if near_los_streak >= .20 and b['encounter'] != 'ENGAGED':
            lost_close_engagement.append(dict(time=b['time'],encounter=b['encounter'],reason=b['reason'],
                distance=b['distance'],bearing=b['player_bearing'],actual_los=b['actual_los'],
                visible=b['visible'],target_is_player=b['target_is_player'],ai_enabled=b['ai_enabled']))
        moving_states = ('APPROACH','REPOSITION','ORBIT')
        idle = (live_near_los and a['combat'] in moving_states and b['combat'] in moving_states
                and not a['attacking'] and not b['attacking'] and a['nav']=='IDLE' and b['nav']=='IDLE'
                and max(a['speed'],b['speed']) < 1.)
        if idle:
            nav = b.get('navigation_diagnostics',{})
            if idle_arrival is None:
                idle_arrival = dict(start=a['time'],arrival_before=int(a.get('navigation_diagnostics',{}).get('nav_arrival_count',0)),
                                    position=a['enemy'],distance=a['distance'],state=a['combat'])
                idle_arrival_spells.append(idle_arrival)
            idle_arrival.update(end=b['time'],duration=b['time']-idle_arrival['start'],
                                repeated_arrivals=int(nav.get('nav_arrival_count',0))-idle_arrival['arrival_before'],
                                last_reason=nav.get('last_nav_stop_reason'),navigation=nav)
        else:
            idle_arrival = None
        voluntary = (a.get('player_can_move') and b.get('player_can_move') and a.get('player_walking') and b.get('player_walking')
                     and not a['block_recoil'] and not b['block_recoil'] and not a['incoming_reaction'] and not b['incoming_reaction']
                     and a.get('player_move_intent',0.) > .5 and b.get('player_move_intent',0.) > .5
                     and max(math.hypot(*a['player_velocity'][:2]),math.hypot(*b['player_velocity'][:2])) > 20.)
        if voluntary:
            active_travel += math.dist(a['player'][:2],b['player'][:2])
            if max(a['distance'],b['distance']) <= 140.:
                active_near_seconds += dt
        if a['block_recoil'] or a['incoming_reaction'] or not a.get('player_walking',True):
            passive_seconds += dt
        # Preserve all raw samples, but isolate locomotion on both sides when
        # measuring pose/velocity jumps; never compare an attack to idle as jitter.
        neutral = (not a['attacking'] and not b['attacking'] and a['combat'] in ('APPROACH','REPOSITION','ORBIT','ASSESS','ALERT')
                   and b['combat'] in ('APPROACH','REPOSITION','ORBIT','ASSESS','ALERT'))
        # Movement shutdown/restart is a physical issue even if it also changes
        # animation state. Keep all transitions in the report; this narrower
        # repeated-stop test intentionally compares the SAME tactical execution.
        if (neutral and a['combat'] == b['combat'] and a['serial'] == b['serial'] and a['end_count'] == b['end_count']
                and dt <= .06 and a['speed'] > 60. and b['speed'] < 1. and a['nav'] == 'MOVING' and b['nav'] == 'IDLE'):
            event = dict(time=b['time'],state=b['combat'],serial=b['serial'],end_count=b['end_count'],
                         speed_before=a['speed'],distance=b['distance'],reason=b['reason'],
                         navigation=b.get('navigation_diagnostics',{}))
            stop_events.append(event)
            prior = [s for s in stop_events[:-1] if b['time']-s['time'] <= .75 and s['state'] == b['combat']
                     and s['serial'] == b['serial'] and s['end_count'] == b['end_count']]
            if prior:
                stop_bursts.append(dict(start=prior[0]['time'],end=b['time'],state=b['combat'],serial=b['serial']))
        x = b.get('player_input_vector',[0.,0.])[0]
        if voluntary and b.get('player_locked') and abs(x) > .4:
            side = -1 if x < 0 else 1
            if not move_ack_sides or move_ack_sides[-1]['side'] != side:
                move_ack_sides.append(dict(time=b['time'],side=side,distance=b['distance']))
        da, db = a.get('evaluated_diagnostics',{}), b.get('evaluated_diagnostics',{})
        allowed = neutral and da.get('locomotion_allowed',False) and db.get('locomotion_allowed',False)
        clean_seconds = clean_seconds+dt if allowed else 0.
        if allowed and dt <= .06:
            weights = db.get('evaluated_locomotion_weights',[])
            if len(weights) != 5 or any(not math.isfinite(w) or w < -.001 or w > 1.001 for w in weights) or abs(sum(weights)-1.) > .005:
                weight_errors.append(dict(time=b['time'],weights=weights))
            if da.get('locomotion_moving') and db.get('locomotion_moving') and min(a['speed'],b['speed']) > 25.:
                old_phase, new_phase = da.get('normalized_gait_phase'),db.get('normalized_gait_phase')
                if old_phase is not None and new_phase is not None:
                    gait_pairs += 1
                    step = (new_phase-old_phase)%1.
                    gait_advances += step > .00001
                    # A generous physical bound from authored clip length and
                    # supported maximum play rate; not the filter implementation.
                    if not (0. <= old_phase < 1. and 0. <= new_phase < 1.) or step > 1.5*dt/shortest_clip+.025:
                        phase_errors.append(dict(time=b['time'],previous=old_phase,current=new_phase,step=step,dt=dt))
        if neutral and max(a['distance'], b['distance']) <= 180. and dt <= .06:
            if voluntary:
                active_near_neutral_seconds += dt
            pairs.append((a,b))
            direction_steps.append(abs(angle(b['direction'], a['direction'])))
            acceleration.append(math.dist(a['velocity'][:2], b['velocity'][:2]) / dt)
            zero_crossings += (a['speed'] < 5.) != (b['speed'] < 5.)
            reversals += a['speed'] > 20. and b['speed'] > 20. and sum(a['local_velocity'][i]*b['local_velocity'][i] for i in (0,1)) < 0.
            for name in ('pelvis','spine_03','foot_l','foot_r'):
                q, r = a['bones'][name]['rotation'], b['bones'][name]['rotation']
                dot = min(1., abs(sum(x*y for x,y in zip(q,r))))
                sample = dict(time=b['time'], bone=name, degrees=math.degrees(2.*math.acos(dot)), dt=dt,
                              previous_state=a['combat'], current_state=b['combat'])
                bone_steps.append(sample)
                if clean_seconds >= .2:
                    clean_bone_steps.append(sample)
    duration = max(.001, rows[-1]['time']-rows[0]['time']) if rows else .001
    near_seconds = sum(b['time']-a['time'] for a,b in zip(rows,rows[1:]) if a['distance'] <= 140.)
    visible_seconds = sum(b['time']-a['time'] for a,b in zip(rows,rows[1:]) if a['visible'] and a['encounter']=='ENGAGED')
    visible_orbit_seconds = sum(b['time']-a['time'] for a,b in zip(rows,rows[1:]) if a['visible'] and a['encounter']=='ENGAGED' and a['combat']=='ORBIT')
    return dict(duration=duration, state_seconds=times, state_transitions=len(report['transitions']),
                orbit_fraction=times.get('ORBIT',0.)/duration, completed_orbits=sum(bool(o.get('completed')) for o in report['orbits']),
                near_140_seconds=near_seconds, near_neutral_pairs=len(pairs), speed_zero_crossings=zero_crossings,
                voluntary_near_140_seconds=active_near_seconds, voluntary_near_180_neutral_seconds=active_near_neutral_seconds,
                voluntary_player_travel=active_travel, passive_or_airborne_seconds=passive_seconds,
                acknowledged_side_episodes=move_ack_sides, same_execution_instant_stops=stop_events,
                repeated_stop_bursts=stop_bursts, clean_locomotion_bone_pairs=len(clean_bone_steps),
                clean_locomotion_bone_p95=quantile([r['degrees'] for r in clean_bone_steps],.95),
                clean_locomotion_bone_max=max((r['degrees'] for r in clean_bone_steps),default=0.),
                gait_pairs=gait_pairs,gait_advances=gait_advances,gait_phase_errors=phase_errors,weight_errors=weight_errors,
                known_near_los_seconds=near_los_seconds,unexplained_close_disengagement=lost_close_engagement,
                zero_motion_arrival_spells=idle_arrival_spells,
                repeated_arrival_stalls=[s for s in idle_arrival_spells if s['duration']>1. and s['repeated_arrivals']>=2],
                guard_presses=guard_press_statistics(rows),guard_cooling_orbits=guard_cooling_orbits(rows),
                visible_engagement_seconds=visible_seconds,visible_orbit_fraction=visible_orbit_seconds/max(.001,visible_seconds),
                near_velocity_reversals=reversals, direction_step_p95=quantile(direction_steps,.95),
                maximum_direction_step=max(direction_steps,default=0.), acceleration_p95=quantile(acceleration,.95),
                bone_step_p95=quantile([r['degrees'] for r in bone_steps],.95),
                maximum_bone_step=max((r['degrees'] for r in bone_steps),default=0.),
                largest_bone_steps=sorted(bone_steps,key=lambda r:r['degrees'],reverse=True)[:20],
                player_travel=sum(math.dist(a['player'][:2],b['player'][:2]) for a,b in zip(rows,rows[1:])),
                minimum_distance=min((r['distance'] for r in rows),default=0.))


def finish(error=None):
    global handle, settings
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    if settings is not None and original_max_delta is not None:
        settings.set_editor_property('max_undilated_frame_time', original_max_delta)
        report['restored_max_world_delta'] = float(settings.get_editor_property('max_undilated_frame_time'))
        settings = None
    if world and pc:
        for name in list(held):
            key(name, False)
    if orbit is not None:
        orbit.pop('last', None)
    report['statistics'] = statistics()
    if error:
        report['error'] = error
    if not BASELINE and not error:
        stats = report['statistics']
        report['checks'].append(dict(passed=len(report['frames']) >= 100, label='Substantial real PIE frame history was sampled'))
        report['checks'].append(dict(passed=stats['known_near_los_seconds'] >= 1.
                                    and not stats['unexplained_close_disengagement'],
                                    label='A known living nearby player with continuous real UE line of sight remains engaged inside the home leash',
                                    events=stats['unexplained_close_disengagement']))
        report['checks'].append(dict(passed=not stats['repeated_arrival_stalls'],
                                    label='Known visible movement tactics do not repeatedly report arrival while remaining motionless for over one second',
                                    events=stats['repeated_arrival_stalls']))
        if CASE == 'closemoving':
            report['checks'].append(dict(passed=stats['voluntary_near_140_seconds'] >= 3.
                                        and stats['voluntary_near_180_neutral_seconds'] >= .5
                                        and len(stats['acknowledged_side_episodes']) >= 4,
                                        label='Actual consumed A/D alternations and voluntary near movement exercise locomotion, excluding block recoil and knockdown'))
            report['checks'].append(dict(passed=not stats['repeated_stop_bursts'],
                                        label='No repeated same-execution navigation stop/restart bursts while the player moves nearby',
                                        events=stats['same_execution_instant_stops'],bursts=stats['repeated_stop_bursts']))
            report['checks'].append(dict(passed=stats['gait_pairs'] >= 10 and stats['gait_advances'] >= 10
                                        and not stats['gait_phase_errors'] and not stats['weight_errors'],
                                        label='Actual evaluated locomotion weights remain normalized and the shared gait clock advances without resets during genuine movement'))
        else:
            complete = [o for o in report['orbits'] if o.get('completed')]
            report['checks'].append(dict(passed=len(complete) >= 2 and stats['visible_orbit_fraction'] >= .25,
                                        label='Stationary held defense naturally exposes repeated substantial orbit occupancy'))
            minimum = float(report['config']['strafe_seconds_min'])
            travel = max(300.,minimum*float(report['config']['strafe_speed'])*.65)
            report['checks'].append(dict(passed=any(o.get('duration',0.) >= minimum-.1 and o['travel'] >= travel
                                                  and o['signed_tangent'] >= 200. and len(o['sides']) == 1 for o in complete),
                                        label='A natural complete orbit shows long fixed-side physical movement'))
            presses = stats['guard_presses']
            valid = lambda p: (bool(p['actual_block_times']) and p['source_completed'] and p['source_pressure']
                and p['entry_guard'] and not p['attacked_while_active']
                and p['observed_until'] <= p['deadline']+.12
                and ('following_attack' not in p or p['following_attack']['legal']))
            follow_through = lambda p: (p['inward_travel'] > 5. and p.get('following_attack',{}).get('role')=='FINISHER') or (
                p.get('following_orbit',{}).get('reason')=='GuardFollowUpsCooling')
            report['checks'].append(dict(passed=bool(presses) and all(valid(p) for p in presses)
                                         and any(p['inward_travel']>5. for p in presses)
                                         and (any(follow_through(p) for p in presses) or any(o['confirmed'] for o in stats['guard_cooling_orbits'])),
                label='A real ordinary Block and completed Pressure safely lead to bounded physical guard pressure and a legal Finisher or a cooling-followup orbit',
                events=presses,cooling_orbits=stats['guard_cooling_orbits']))
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else ('sampled' if BASELINE else 'passed')
    report['wall_seconds'] = time.monotonic()-wall_started
    if CAPTURE:
        report['image_directory'] = IMAGES
        report['video_command'] = 'ffmpeg -framerate 10 -i "'+os.path.join(IMAGES,'frame_%05d.png')+'" -vf "pad=ceil(iw/2)*2:ceil(ih/2)*2" -c:v libx264 -pix_fmt yuv420p "'+os.path.join(IMAGES,'continuous.mp4')+'"'
    os.makedirs(ROOT, exist_ok=True)
    with open(OUTPUT,'w',encoding='utf-8') as stream:
        json.dump(report,stream,ensure_ascii=False,indent=2)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def tick(delta):
    global stage, world, pc, player, enemy, ai, combat, attacks, anim, settings, original_max_delta
    global lock_release, close_started, last_time, last_capture, optional_properties, optional_ai_properties
    try:
        if time.monotonic()-wall_started > 215.:
            raise RuntimeError('Locomotion run exceeded its 215s script wall deadline at '+stage)
        if stage == 'load':
            current = editor.get_editor_world()
            if (not current or current.get_name() != 'L_BorisCombatArena') and not level.load_level(MAP):
                raise RuntimeError('Authored arena missing')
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
            pc, player = unreal.GameplayStatics.get_player_controller(world,0), unreal.GameplayStatics.get_player_pawn(world,0)
            enemies = unreal.GameplayStatics.get_all_actors_of_class(world,unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies) != 1:
                return
            enemy, ai = enemies[0], enemies[0].get_controller()
            if not isinstance(ai,unreal.SamuraiEnemyAIController):
                return
            combat, attacks, anim = player.combat, enemy.attacks, enemy.mesh.get_anim_instance()
            optional_properties = [name for name in ('evaluated_locomotion_weights','normalized_gait_phase',
                'filtered_ground_speed','filtered_movement_direction','locomotion_allowed','locomotion_moving') if hasattr(anim,name)]
            report['evaluated_diagnostics_available'] = optional_properties
            optional_ai_properties = [name for name in ('nav_request_count','nav_goal_update_count','nav_reuse_count','nav_stop_count',
                'nav_arrival_count','last_nav_reason','last_nav_stop_reason','nav_goal','nav_tracks_actor',
                'nav_early_arrival_count','nav_actual_destination','nav_path_end','nav_path_point_count',
                'nav_acceptance_radius','last_arrival_distance',
                'in_engagement_band',
                'guard_press_active','guard_press_count','guard_press_source_attack_serial','guard_press_started_at',
                'guard_press_until','guard_press_target_distance','last_guard_press_exit_reason',
                'strafe_direction_changes','strafe_crowding_count','strafe_crowded','last_strafe_exit_reason') if hasattr(ai,name)]
            report['navigation_diagnostics_available'] = optional_ai_properties
            report['jog_clip_lengths'] = [float(clip.get_editor_property('sequence_length')) for clip in anim.jog_directions if clip]
            report['move_specs'] = {move.get_name():dict(role=enum(move.role),minimum=float(move.min_range),maximum=float(move.max_range))
                                    for move in enemy.config.moves if move}
            report['config'] = {name:float(getattr(enemy.config,name)) for name in
                ('strafe_seconds_min','strafe_seconds_max','orbit_minimum_seconds','strafe_speed','orbit_distance','leash_radius')}
            if CAPTURE:
                settings = world.get_world_settings()
                original_max_delta = float(settings.get_editor_property('max_undilated_frame_time'))
                settings.set_editor_property('max_undilated_frame_time',1./60.)
                report['original_max_world_delta'] = original_max_delta
                os.makedirs(IMAGES,exist_ok=True)
            key('RightMouseButton',True)
            stage = 'observe'
            return
        t = now()
        if t <= last_time+.00001:
            return
        last_time = t
        if t >= .5 and lock_release is None:
            key('MiddleMouseButton',True)
            lock_release = t+.08
        elif lock_release is not None and t >= lock_release:
            key('MiddleMouseButton',False)
        row = snapshot()
        if t >= .5:
            observe(row)
        if CASE == 'closemoving' and t >= .8:
            if close_started is None:
                key('W',True)
                if row['distance'] <= 110. or t >= 9.:
                    close_started = t
                    report['close_sequence_started'] = dict(time=t,distance=row['distance'],
                        reached_close=row['distance'] <= 110., reason='distance' if row['distance'] <= 110. else 'setup_timeout')
            else:
                elapsed = t-close_started
                moving = elapsed < 24.
                key('W',moving)
                side = int(elapsed/1.5)%2
                key('A',moving and side == 0)
                key('D',moving and side == 1)
        if CAPTURE and t >= .5 and t-last_capture >= .1-.00001:
            path = os.path.join(IMAGES,'frame_%05d.png'%len(report['captures']))
            if not unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc,path):
                raise RuntimeError('PIE viewport capture failed: '+path)
            report['captures'].append(dict(time=t,path=path,frame_index=len(report['frames'])-1))
            last_capture = t
        done = t >= 40. or (CASE == 'closemoving' and close_started is not None and t-close_started >= 28.)
        if done or row['player_health'] <= 0.:
            report['termination'] = 'duration' if done else 'actual_player_death'
            finish()
    except Exception:
        error = traceback.format_exc()
        unreal.log_error(error)
        finish(error)


handle = unreal.register_slate_post_tick_callback(tick)
