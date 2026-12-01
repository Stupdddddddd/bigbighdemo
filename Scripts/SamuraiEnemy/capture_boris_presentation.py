"""Visual-only autonomous Boris captures; never drives attacks or character poses.

Use real mapped inputs in independent Pounce/Heavy/Leap PIE runs. A transient
world maximum frame step is capped only in this visual run, restored on exit.
No cadence/performance conclusion is drawn from screenshot readback timing.
"""
import json
import math
import os
import time
import traceback
import unreal

args = unreal.SystemLibrary.get_command_line().lower().split()
if '-samuraiborispresentation' not in args or '-samuraienemypiecapture' not in args:
    raise RuntimeError('Use RunBorisPresentationCapture.ps1; this closes its dedicated editor.')
CASE = next((a.split('=', 1)[1] for a in args if a.startswith('-samuraiborispresentationcase=')), 'pounce')
NAMES = {'pounce': 'DA_Boris_Pounce', 'heavy': 'DA_Boris_HeavyClaw', 'leap': 'DA_Boris_LeapSlam'}
if CASE not in NAMES:
    raise RuntimeError('Capture case must be Pounce, Heavy or Leap.')
MAP = '/Game/SamuraiEnemy/Maps/L_BorisCombatArena'
DIRECTORY = os.path.abspath(os.path.join(unreal.Paths.project_saved_dir(), 'CodexEnemy'))
OUTPUT = os.path.join(DIRECTORY, 'boris-presentation-' + CASE + '.json')
report = dict(status='starting', case=CASE, map=MAP, checks=[], captures=[], capture_samples=[], inputs=[], frames=[],
              scope='Independent visual run using autonomous authored boss and mapped inputs; no health/actor/pose/AI edits, no cadence statistics')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
world = pc = player = enemy = ai = attacks = combat = feedback = settings = None
original_max_delta = None
started = time.monotonic()
handle = None
stage = 'load'
held = set()
releases = {}
move = None
spec = {}
selected = None
captured = set()
lock_sent = False
foot_baseline = None
player_contact_height = None


def enum(v):
    return str(v).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def xyz(v):
    return [float(v.x), float(v.y), float(v.z)]


def now():
    return float(unreal.GameplayStatics.get_time_seconds(world))


def health():
    return float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def key(name, down):
    if down == (name in held):
        return
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+key ' if down else '-key ') + name, pc)
    (held.add if down else held.remove)(name)
    report['inputs'].append(dict(time=now(), key=name, pressed=down))


def check(ok, label, **details):
    report['checks'].append(dict(passed=bool(ok), label=label, **details))


def finish():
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
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    if report['status'] != 'failed':
        report['status'] = 'passed' if report['failures'] == 0 else 'failed'
    os.makedirs(DIRECTORY, exist_ok=True)
    with open(OUTPUT, 'w', encoding='utf-8') as stream:
        json.dump(report, stream, ensure_ascii=False, indent=2)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def snapshot():
    current = attacks.get_current_move()
    e, p = xyz(enemy.get_actor_location()), xyz(player.get_actor_location())
    feet = min(float(enemy.mesh.get_socket_location(n).z) for n in ('foot_l', 'foot_r')) - e[2]
    return dict(time=now(), serial=int(attacks.attack_serial), move=current.get_name() if current else None,
                phase=enum(attacks.get_attack_phase()), source=float(attacks.get_source_time()),
                own_montage=enemy.mesh.get_anim_instance().montage_is_playing(move.montage),
                enemy=e, player=p, feet_above_idle=feet-foot_baseline, player_health=health(),
                enemy_health=float(enemy.get_health()), player_knockdown=enum(feedback.knockdown_state),
                falling=player.character_movement.is_falling(), contacts=int(attacks.contact_count),
                damage_hits=int(attacks.confirmed_hit_count), blocks=int(combat.block_hit_count),
                taps=int(combat.tap_parry_count), scale=float(attacks.committed_root_motion_scale),
                enemy_walking=enemy.character_movement.is_moving_on_ground())


def capture(label, row):
    filename = os.path.join(DIRECTORY, 'BorisPIE', 'BorisPresentation_' + CASE.capitalize() + '_' + label + '.png')
    os.makedirs(os.path.dirname(filename), exist_ok=True)
    begin = time.monotonic()
    if not unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, filename):
        raise RuntimeError('Actual viewport readback failed: ' + filename)
    captured.add(label)
    report['captures'].append(filename)
    report['capture_samples'].append(dict(label=label, image=filename, sample=row, readback_wall_seconds=time.monotonic()-begin))


def validate(row):
    check(bool(selected) and selected['move'] == NAMES[CASE], 'The requested authored move starts autonomously and uses its real montage')
    check(spec['min'] - .5 <= selected['distance'] <= spec['max'] + .5, 'Capture follows an actual legal-range AI commitment', commitment=selected)
    check(all(s['sample']['serial'] == selected['serial'] for s in report['capture_samples']), 'All images belong to the same genuine enemy attack serial')
    if CASE == 'pounce':
        check({'Takeoff', 'Flight', 'PlayerAirborne'}.issubset(captured), 'Actual takeoff, forward flight and post-contact player launch are captured')
        flight = next((s['sample'] for s in report['capture_samples'] if s['label'] == 'Flight'), {})
        check(flight.get('feet_above_idle', 0.) > 10. and flight.get('forward_travel', 0.) > spec['first_hit_forward'] * selected['scale'] * .60,
              'Flight image has actual elevated foot pose and physical forward capsule travel', flight=flight)
        check(health() < selected['health'] and feedback.knockdown_count > selected['knockdowns'] and row['falling'],
              'A real unguarded contact launches the player; no animation or health is fabricated')
    else:
        check({'Active', 'FullRecovery'}.issubset(captured), 'The real strike and complete closing-body recovery pose are captured')
        tail = next((s['sample'] for s in report['capture_samples'] if s['label'] == 'FullRecovery'), {})
        check(tail.get('phase') == 'RECOVERY' and tail.get('source', 0.) >= spec['length'] - max(.08, spec['length'] * .04),
              'The recovery image comes from the actual final authored tail, not an early cutoff', tail=tail)
        check(int(attacks.last_ended_attack_serial) == selected['serial'] and enum(attacks.last_end_reason) == 'COMPLETED',
              'The same captured move subsequently reaches genuine natural Ended')
        check(int(combat.block_hit_count) > selected['blocks'] and health() == selected['health'], 'Actual ordinary guard survives the photographed strike')
    check(ai.navigation_failures == 0 and enemy.get_health() > 0. and health() > 0., 'Autonomous navigation and live characters remain valid')
    check(all(e['key'] in ('MiddleMouseButton', 'RightMouseButton', 'S', 'LeftShift') for e in report['inputs']), 'Only mapped lock, guard and backward spacing inputs are used')
    report['final_sample'] = row
    finish()


def tick(dt):
    global world, pc, player, enemy, ai, attacks, combat, feedback, settings, original_max_delta
    global stage, move, spec, selected, lock_sent, foot_baseline, player_contact_height
    try:
        if time.monotonic() - started > 200.:
            raise RuntimeError('Presentation process timeout at ' + stage)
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
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            player = unreal.GameplayStatics.get_player_pawn(world, 0)
            enemies = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.SamuraiEnemyCharacter)
            if not pc or not player or len(enemies) != 1:
                return
            enemy, ai = enemies[0], enemies[0].get_controller()
            if not isinstance(ai, unreal.SamuraiEnemyAIController):
                return
            attacks, combat, feedback = enemy.attacks, player.combat, player.incoming_hit_feedback
            move = next((m for m in enemy.config.moves if m and m.get_name() == NAMES[CASE]), None)
            if not move or not move.montage:
                raise RuntimeError('Capture move missing: ' + NAMES[CASE])
            hits = []
            for event in unreal.AnimationLibrary.get_animation_notify_events(move.montage):
                state = event.get_editor_property('notify_state_class')
                if state and state.get_class().get_name() == 'SamuraiEnemyHitWindow':
                    lo = float(unreal.AnimationLibrary.get_anim_notify_event_trigger_time(event))
                    hits.append([lo, lo+float(unreal.AnimationLibrary.get_anim_notify_event_duration(event))])
            if not hits:
                raise RuntimeError('Capture move has no authored hit interval')
            hits.sort()
            spec = dict(length=float(move.montage.get_editor_property('sequence_length')), first_hit=hits[0][0],
                        first_hit_end=hits[0][1], first_hit_forward=float(move.root_motion_forward_at_first_hit),
                        min=float(move.min_range), max=float(move.max_range), preferred=float(move.preferred_range))
            settings = world.get_world_settings()
            original_max_delta = float(settings.get_editor_property('max_undilated_frame_time'))
            if float(settings.get_editor_property('min_undilated_frame_time')) > 1./60.:
                raise RuntimeError('Existing minimum world step exceeds visual capture cap')
            settings.set_editor_property('max_undilated_frame_time', 1./60.)
            report.update(spec=spec, original_max_world_delta=original_max_delta, visual_max_world_delta=1./60.)
            key('RightMouseButton', True)
            report['status'], stage = 'running', 'observe'
            return
        t = now()
        for name in list(releases):
            if t >= releases[name]:
                key(name, False)
                del releases[name]
        if t > .5 and not lock_sent:
            key('MiddleMouseButton', True)
            releases['MiddleMouseButton'] = t + .08
            lock_sent = True
        if foot_baseline is None:
            # PIE's first visible mesh can still carry its unevaluated reference
            # pose. Sample settled live locomotion before the first commitment.
            if t < .3 or attacks.is_attacking():
                return
            foot_baseline = min(float(enemy.mesh.get_socket_location(n).z) for n in ('foot_l', 'foot_r')) - float(enemy.get_actor_location().z)
        row = snapshot()
        report['frames'].append(row)
        if selected is None:
            key('RightMouseButton', True)
            if row['move'] == NAMES[CASE] and attacks.is_attacking():
                selected = dict(time=t, move=row['move'], serial=row['serial'], origin=row['enemy'], health=health(),
                                distance=float(ai.last_move_start_distance), scale=row['scale'],
                                blocks=int(combat.block_hit_count), knockdowns=int(feedback.knockdown_count))
                report['commitment'] = selected
                key('S', False); key('LeftShift', False)
                if CASE == 'pounce':
                    key('RightMouseButton', False)
                    player_contact_height = row['player'][2]
            elif CASE == 'pounce':
                # A later opportunity is exposed by genuine backward sprinting,
                # never by assigning a destination or forcing the enemy move.
                distance = math.dist(row['player'][:2], row['enemy'][:2])
                spacing = ai.get_move_cooldown_remaining(move) <= .1 and row['phase'] in ('NONE', 'RECOVERY') and distance < spec['preferred']
                key('S', spacing); key('LeftShift', spacing)
                if spacing:
                    key('RightMouseButton', False)
        else:
            row['forward_travel'] = math.dist(row['enemy'][:2], selected['origin'][:2])
            if CASE == 'pounce':
                key('RightMouseButton', False)
                if row['serial'] != selected['serial']:
                    raise RuntimeError('Pounce finished without the required takeoff/flight/player-air sequence')
                if 'Takeoff' not in captured and row['feet_above_idle'] > 8. and row['source'] < spec['first_hit']:
                    capture('Takeoff', row)
                elif 'Takeoff' in captured and 'Flight' not in captured and row['feet_above_idle'] > 10. and row['forward_travel'] > spec['first_hit_forward'] * selected['scale'] * .60 and row['source'] < spec['first_hit_end']:
                    capture('Flight', row)
                elif {'Takeoff', 'Flight'}.issubset(captured) and feedback.knockdown_count > selected['knockdowns'] and row['falling'] and row['player'][2] - player_contact_height > 90.:
                    capture('PlayerAirborne', row)
                    validate(row)
                    return
            else:
                key('RightMouseButton', True)
                if row['serial'] != selected['serial']:
                    raise RuntimeError('Requested full-body sequence was replaced before its recovery image')
                if 'Active' not in captured and row['phase'] == 'ACTIVE' and row['source'] >= (spec['first_hit']+spec['first_hit_end'])*.5:
                    capture('Active', row)
                elif 'Active' in captured and 'FullRecovery' not in captured and row['phase'] == 'RECOVERY' and row['source'] >= spec['length'] - max(.08, spec['length']*.04):
                    capture('FullRecovery', row)
                if {'Active', 'FullRecovery'}.issubset(captured) and not attacks.is_attacking() and int(attacks.last_ended_attack_serial) == selected['serial']:
                    validate(row)
                    return
        if t > 90. or health() <= 0.:
            raise RuntimeError('Required autonomous visual sequence did not complete before the bounded deadline')
    except Exception:
        report['status'], report['error'] = 'failed', traceback.format_exc()
        unreal.log_error(report['error'])
        finish()


handle = unreal.register_slate_post_tick_callback(tick)
unreal.log('BORIS_PRESENTATION capture registered: ' + CASE)
