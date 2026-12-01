"""Earned Light4: real inputs, activation cost, physical launch and replay.

Transient fixture settings are initial energy, death-case enemy maximum health,
AI/starting placement and one PIE collision wall. The whiff case explicitly moves
Boris out of reach after Light4 has activated. No hit/reward/launch callback is
forged, and no fixture change is saved to an asset.
"""
import json
import math
import time
import traceback
from pathlib import Path
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraijustlaunchvalidate' in FLAGS and '-nosound' not in FLAGS
FPS = int(next((v.split('=', 1)[1] for v in FLAGS if v.startswith('-justfps=')), '60'))
CASES = next((v.split('=', 1)[1].split('+') for v in FLAGS if v.startswith('-justcases=')),
             ['launch', 'launch_max300', 'wall', 'whiff', 'cancel_after', 'cancel_before', 'unearned', 'lethal_replay', 'rmb'])
assert all(c in ('launch', 'launch_max300', 'wall', 'whiff', 'cancel_after', 'cancel_before', 'unearned', 'lethal_replay', 'rmb') for c in CASES)
CAPTURE = '-justcapture' in FLAGS
A = unreal.SamuraiActionId
OUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CodexEnemy'
IMAGES = OUT / ('JustFinisherLaunch' + str(FPS))
IMAGES.mkdir(parents=True, exist_ok=True)
RESULT = OUT / ('just-finisher-launch-' + str(FPS) + '.json')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
config = unreal.load_asset('/Game/SamuraiCombat/Energy/DA_SamuraiEnergy')
enemy_config = unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_BorisEnemy')
action_config = unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
probe = unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_Probe')
original = dict(initial=float(config.initial_energy), maximum=float(config.maximum), enemy_max=float(enemy_config.max_health))
ordinary_damage = sum(float(a.damage) for a in action_config.actions if a.id in (A.LIGHT1, A.LIGHT2, A.LIGHT3))
report = dict(status='starting', fps=FPS, cases=[], checks=[], captures=[],
              method='Fresh PIE; real mapped LMB/Shift/RMB; native sword/enemy contacts; swept launch and real Replay UI')
report['loaded_config'] = dict(
    enemy_asset=enemy_config.get_path_name(),
    launch_distance=float(enemy_config.just_finisher_launch_distance),
    launch_height=float(enemy_config.just_finisher_launch_height),
    launch_seconds=float(enemy_config.just_finisher_launch_seconds),
    recovery_seconds=float(enemy_config.just_finisher_recovery_seconds),
    launch_override=enemy_config.just_finisher_launch_montage.get_path_name() if enemy_config.just_finisher_launch_montage else '',
    landing_override=enemy_config.just_finisher_landing_montage.get_path_name() if enemy_config.just_finisher_landing_montage else '',
    launch_fallback=enemy_config.tap_parry_reaction.get_path_name() if enemy_config.tap_parry_reaction else '',
    landing_fallback=enemy_config.tap_parry_landing_montage.get_path_name() if enemy_config.tap_parry_landing_montage else '',
    full_stop_seconds=float(config.high_finisher_hit_stop_seconds),
    default_energy_maximum=original['maximum'], default_energy_initial=original['initial'])
world = pc = player = enemy = combat = just = energy = pause = mode = None
stage, index, case, data, keys, releases = 'begin', 0, '', {}, {}, {}
handle, previous_time, started = None, -1., time.monotonic()


def en(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def xyz(value):
    return [float(value.x), float(value.y), float(value.z)]


def path(value):
    return value.get_path_name() if value else ''


def hp():
    return float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def check(passed, label, **details):
    report['checks'].append(dict(case=case, passed=bool(passed), label=label, **details))


def key(k, down):
    if keys.get(k, False) == down:
        return
    keys[k] = down
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+' if down else '-') + 'key ' + k, pc)


def press(k, real, kind):
    key(k, True)
    releases[k] = real + .04
    data['inputs'].append(dict(key=k, kind=kind, real=real - data['real_start'],
                               action=en(combat.current_action), serial=int(combat.action_serial),
                               window=bool(just.is_just_window_open()), remaining=float(pause.get_input_window_seconds_remaining())))


def restore_assets():
    config.set_editor_property('initial_energy', original['initial'])
    config.set_editor_property('maximum', original['maximum'])
    enemy_config.set_editor_property('max_health', original['enemy_max'])


def save():
    RESULT.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')


def capture(label):
    name = case + '_' + label
    if not CAPTURE or any(c['label'] == name for c in report['captures']):
        return
    dest = IMAGES / (name + '.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, str(dest)):
        report['captures'].append(dict(label=name, file=str(dest), row=len(data['rows']) - 1))


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    restore_assets()
    if error and data and not any(c is data for c in report['cases']):
        report['cases'].append(data)
    report['error'] = error
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else 'passed'
    save()
    if error:
        unreal.log_error(error)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def snapshot():
    ability = combat.get_active_ability()
    movement = enemy.character_movement
    return dict(action=en(combat.current_action), phase=en(combat.current_phase), serial=int(combat.action_serial),
                source=float(ability.get_montage_position()) if ability else -1.,
                speed=float(ability.get_energy_speed_multiplier()) if ability else 0.,
                damage_multiplier=float(ability.get_energy_damage_multiplier()) if ability else 0.,
                energy=float(energy.get_energy()), tier=int(energy.get_tier()), visual_tier=int(energy.get_visual_tier()),
                armor=bool(combat.is_high_energy_hyper_armor_active()),
                finisher_armor=bool(combat.is_just_finisher_hyper_armor_active()), spend_count=int(energy.finisher_spend_count),
                spent=float(energy.total_finisher_energy_spent), light_awards=int(energy.light_awards),
                just_count=int(just.just_success_count), finisher_count=int(just.finisher_activation_count),
                attack_tier=int(just.attack_tier_snapshot), queued=en(just.get_queued_action()),
                just_open=bool(just.is_just_window_open()), damage_count=int(combat.damage_application_count),
                player_health=hp(), enemy_health=float(enemy.get_health()), enemy_dead=bool(enemy.is_dead()),
                player=xyz(player.get_actor_location()), enemy=xyz(enemy.get_actor_location()),
                velocity=xyz(enemy.get_velocity()), movement=en(movement.movement_mode).removeprefix('MOVE'),
                pending=bool(enemy.just_finisher_launch_pending), launch=bool(enemy.just_finisher_launch_active),
                landing=bool(enemy.just_finisher_landing), launch_count=int(enemy.just_finisher_launch_count),
                landing_count=int(enemy.just_finisher_landing_count), recovery_count=int(enemy.just_finisher_recovery_count),
                origin=xyz(enemy.last_just_finisher_origin), travel=float(enemy.last_just_finisher_travel),
                height=float(enemy.last_just_finisher_height), reaction=path(enemy.get_just_finisher_reaction_montage()),
                busy=bool(enemy.is_busy()), enemy_state=en(enemy.state),
                focus=player.samurai_camera.get_focus_target() == enemy,
                hitpause=bool(pause.hit_pause_active), full_stop=bool(pause.full_hit_stop_active),
                pause_seconds=float(pause.last_hit_pause_seconds), pause_remaining=float(pause.get_input_window_seconds_remaining()),
                pause_rate=float(pause.last_applied_play_rate), original_rate=float(pause.last_original_play_rate),
                enemy_paused=bool(enemy.weapon_hit_paused), enemy_anim_rate=float(enemy.mesh.global_anim_rate_scale),
                victim_freezes=int(pause.victim_freeze_count), victim_restores=int(pause.victim_restore_count),
                tap_count=int(combat.tap_parry_count), tap_launches=int(enemy.tap_parry_knockback_count),
                tap_active=bool(enemy.tap_parry_knockback_active), tap_distance=float(enemy.last_tap_parry_travel),
                tap_height=float(enemy.last_tap_parry_height), dilation=float(unreal.GameplayStatics.get_global_time_dilation(world)))


def spawn_wall(row):
    dx, dy = row['enemy'][0] - row['player'][0], row['enemy'][1] - row['player'][1]
    length = math.hypot(dx, dy)
    assert length > 1., 'Launch wall requires a measured contact direction'
    normal = [dx / length, dy / length]
    center = [row['enemy'][0] + normal[0] * 230., row['enemy'][1] + normal[1] * 230., row['enemy'][2]]
    transform = unreal.Transform(location=unreal.Vector(*center),
                                 rotation=unreal.Rotator(yaw=math.degrees(math.atan2(normal[1], normal[0]))),
                                 scale=unreal.Vector(.2, 12., 8.))
    gameplay = unreal.GameplayStatics.get_default_object()
    wall = gameplay.call_method('BeginDeferredActorSpawnFromClass', args=(
        world, unreal.StaticMeshActor.static_class(), transform, unreal.SpawnActorCollisionHandlingMethod.ALWAYS_SPAWN))
    wall.static_mesh_component.set_mobility(unreal.ComponentMobility.MOVABLE)
    wall.static_mesh_component.set_static_mesh(unreal.load_asset('/Engine/BasicShapes/Cube'))
    wall.static_mesh_component.set_collision_profile_name('BlockAll')
    gameplay.call_method('FinishSpawningActor', args=(wall, transform))
    assert 'UEDPIE' in wall.get_path_name()
    data['wall'] = dict(normal=normal, origin=row['enemy'], near_plane=220.,
                        radius=float(enemy.get_component_by_class(unreal.CapsuleComponent).get_scaled_capsule_radius()))


def validate():
    rows, hits = data['rows'], data['hits']
    check(not combat.is_just_finisher_hyper_armor_active()
          and all(not r['finisher_armor'] for r in rows if r['action'] != 'LIGHT4'),
          'Independent finisher armor cannot leak after completion or cancellation')
    check(not pause.hit_pause_active and not enemy.weapon_hit_paused and abs(enemy.mesh.global_anim_rate_scale - 1.) < .001,
          'All attack and victim hitstop ownership is restored')
    check(en(just.get_queued_action()) == 'NONE' and not just.is_just_window_open(), 'No stale Just continuation or input window remains')
    check(not enemy.just_finisher_launch_pending and not enemy.just_finisher_launch_active and not enemy.just_finisher_landing,
          'No launch request or flight/landing state remains after completion')
    if case == 'rmb':
        check(any(r['tap_count'] == 1 and r['dilation'] < .9 for r in rows) and abs(rows[-1]['dilation'] - 1.) < .001,
              'The existing RMB slow-motion close-up plays and restores the world clock')
        check(combat.tap_parry_count == 1 and enemy.tap_parry_knockback_count == 1 and hp() == 100.,
              'A real contact-timed right parry still uses its independent reaction')
        check(235. <= enemy.last_tap_parry_travel <= 285. and 30. <= enemy.last_tap_parry_height <= 70.,
              'RMB retains its existing roughly260cm /48cm arc', travel=enemy.last_tap_parry_travel, height=enemy.last_tap_parry_height)
        check(energy.finisher_spend_count == 0 and enemy.just_finisher_launch_count == 0,
              'RMB cannot spend finisher energy or trigger the distant finisher launch')
        return
    check(all(abs(r['dilation'] - 1.) < .001 for r in rows), 'The finisher launch never slows the world clock')
    if case == 'unearned':
        check(data['denied'] and just.finisher_activation_count == energy.finisher_spend_count == 0,
              'An unearned fourth action is denied and cannot charge energy')
        check(len(hits) == 1 and abs(energy.get_energy() - 84.) < .01, 'An ordinary unchained light attack keeps its normal reward')
        return
    check(just.just_success_count == 3, 'Three native pause-time LMB edges earn the fourth-strike entitlement')
    if case == 'cancel_before':
        check(just.finisher_activation_count == energy.finisher_spend_count == 0 and energy.total_finisher_energy_spent == 0.,
              'Cancelling the third strike before the fourth activates never spends energy')
        check(abs(energy.get_energy() - 100.) < .01 and any(r['action'] == 'DODGE' for r in rows),
              'The mapped roll cancels the queued fourth strike while keeping full energy')
        return
    fourth = [r for r in rows if r['action'] == 'LIGHT4']
    check(just.finisher_activation_count == energy.finisher_spend_count == 1 and abs(energy.total_finisher_energy_spent - data['expected_spent']) < .01,
          'Actual fourth-strike activation consumes the entire current bar exactly once',
          expected=data['expected_spent'], actual=energy.total_finisher_energy_spent)
    check(len(hits) >= 3 and abs(hits[2]['energy'] - data['expected_spent']) < .01,
          'The consumed amount equals the actual energy held after the third hit')
    check(fourth and all(abs(r['energy']) < .001 for r in fourth) and abs(energy.get_energy()) < .001,
          'Energy is empty from fourth-strike startup onward, including its hit')
    check(fourth and all(r['attack_tier'] == 2 and abs(r['speed'] - 1.25) < .001 and abs(r['damage_multiplier'] - 1.25) < .001 for r in fourth),
          'The paid fourth strike preserves its high-tier attack-speed and damage snapshots')
    check(fourth and all(r['visual_tier'] == 2 and not r['armor'] and r['tier'] == 0 and r['finisher_armor'] for r in fourth),
          'Paid attack keeps its presentation and independent armor throughout the empty-bar fourth action')
    if case not in ('cancel_after', 'cancel_before'):
        check({'WINDUP', 'ACTIVE', 'RECOVERY'}.issubset({r['phase'] for r in fourth}),
              'Independent armor is sampled across windup, active and recovery')
    check(energy.light_awards == 3, 'The fourth contact cannot refund ordinary hit energy')
    if case in ('whiff', 'cancel_after'):
        check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT2', 'LIGHT3'] and enemy.just_finisher_launch_count == 0,
              'The missing fourth contact grants neither damage nor a fabricated launch')
        if case == 'whiff':
            check('whiff_setup' in data, 'The target was explicitly moved out of reach only after the paid activation')
        else:
            check(any(r['action'] == 'DODGE' for r in rows), 'A mapped roll cancels fourth-strike startup without refunding its cost')
        return
    check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT2', 'LIGHT3', 'LIGHT4'], 'All four sword strikes make distinct real contacts')
    check(hits and abs(hits[-1]['lost'] - 75.) < .01, 'The paid fourth contact still applies75damage')
    frozen = [r for r in fourth if r['full_stop']]
    check(frozen and all(r['pending'] and r['launch'] and r['launch_count'] == 0 and r['movement'] == 'NONE' for r in frozen),
          'The distant launch is pending throughout the initial full hitstop')
    check(frozen and all(abs(r['pause_seconds'] - .38) < .001 and abs(r['pause_rate']) < .001 for r in frozen),
          'The fourth hit retains the full380ms attack and victim freeze after spending energy')
    check(frozen and max(math.dist(r['enemy'], frozen[0]['enemy']) for r in frozen) < 1.,
          'Boris remains physically still during the initial hitstop')
    check(enemy.just_finisher_launch_count == enemy.just_finisher_landing_count == enemy.just_finisher_recovery_count == 1,
          'Exactly one physical takeoff, real landing and grounded recovery complete')
    airborne = [r for r in rows if r['launch'] and not r['landing'] and r['movement'] == 'FALLING']
    check(airborne and any(r['height'] > 75. for r in airborne), 'Boris enters real falling movement and a visible airborne arc')
    check(airborne and any(r['reaction'] == data['air_reaction'] for r in airborne), 'Flight plays the authored backward knockback reaction')
    check(any(r['landing'] and r['movement'] == 'WALKING' for r in rows), 'The landing pose begins only after actual floor contact')
    launch_rows = [r for r in rows if r['launch_count'] > 0 and not r.get('ready_probe')]
    landed = next((r for r in launch_rows if r['landing']), None)
    check(landed is not None and abs(landed['enemy'][2] - landed['origin'][2]) < 4., 'Landing returns to the real arena floor without warping')
    if case == 'wall':
        wall = data['wall']
        projection = max((r['enemy'][0] - wall['origin'][0]) * wall['normal'][0]
                         + (r['enemy'][1] - wall['origin'][1]) * wall['normal'][1] for r in launch_rows)
        check(10. < enemy.last_just_finisher_travel < 300. and projection <= wall['near_plane'] - wall['radius'] + 3.,
              'The actual blocking wall truncates flight without capsule penetration',
              travel=enemy.last_just_finisher_travel, projection=projection, limit=wall['near_plane'] - wall['radius'])
    else:
        check(570. <= enemy.last_just_finisher_travel <= 640. and 95. <= enemy.last_just_finisher_height <= 145.,
              'Unobstructed launch travels roughly6m with a1.2m arc', travel=enemy.last_just_finisher_travel, height=enemy.last_just_finisher_height)
    check(data.get('ready_attack_accepted', False), 'Boris can start another authored move after grounded recovery')
    if case == 'launch':
        check(all(r['focus'] for r in rows if r['action'].startswith('LIGHT')),
              'The real middle-button lock stays on Boris throughout the reviewable finishing chain')


def end_case(validate_now=True):
    global stage, index
    for k in list(keys):
        key(k, False)
    if validate_now:
        validate()
    report['cases'].append(data)
    save()
    level.editor_request_end_play()
    index += 1
    stage = 'wait_stop'


def tick(delta):
    global stage, index, case, data, keys, releases, previous_time
    global world, pc, player, enemy, combat, just, energy, pause, mode
    try:
        if time.monotonic() - started > 400:
            raise RuntimeError('Finisher launch validation timed out: ' + case + ' / ' + stage)
        if stage == 'wait_stop':
            if editor.get_game_world():
                return
            if index >= len(CASES):
                finish()
            else:
                stage = 'begin'
            return
        if stage == 'begin':
            restore_assets()
            case = CASES[index]
            maximum = 300. if case == 'launch_max300' else original['maximum']
            initial = 240. if case == 'launch_max300' else (0. if case == 'rmb' else 80.)
            config.set_editor_property('maximum', maximum)
            config.set_editor_property('initial_energy', initial)
            if case == 'lethal_replay':
                enemy_config.set_editor_property('max_health', ordinary_damage * float(config.high_damage_multiplier) + 35.)
            data = dict(case=case, maximum=maximum, initial=initial,
                        expected_spent=min(maximum, initial + 20.), rows=[], hits=[], inputs=[], requested=[])
            keys, releases = {}, {}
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
            if not player or not pc or len(enemies) != 1:
                return
            enemy = enemies[0]
            enemy.set_ai_enabled(False)
            combat, just, energy, pause = player.combat, player.just_combat, player.energy, player.attack_hit_pause
            mode = unreal.GameplayStatics.get_game_mode(world)
            mode.set_editor_property('enable_battle_results', case == 'lethal_replay')
            unreal.SystemLibrary.execute_console_command(world, 'au.DisableAppVolume 1', pc)
            e, p = enemy.get_actor_location(), player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x - (160. if case == 'rmb' else 112.), e.y, p.z), False, True)
            player.set_actor_rotation(unreal.Rotator(yaw=0), True)
            enemy.set_actor_rotation(unreal.Rotator(yaw=180), True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8, yaw=0))
            if case == 'launch':
                player.samurai_camera.reset_camera()
            data['setup'] = unreal.GameplayStatics.get_time_seconds(world)
            data['air_reaction'] = path(enemy_config.just_finisher_launch_montage or enemy_config.tap_parry_reaction)
            data['landing_reaction'] = path(enemy_config.just_finisher_landing_montage or enemy_config.tap_parry_landing_montage)
            previous_time, stage = -1., 'settle'
            return
        if stage == 'reload':
            fresh_world = editor.get_game_world()
            fresh = unreal.GameplayStatics.get_player_pawn(fresh_world, 0) if fresh_world else None
            if not fresh or fresh == player:
                if time.monotonic() - data['reload_started'] > 8.:
                    raise RuntimeError('Replay did not create a fresh player')
                return
            foes = unreal.GameplayStatics.get_all_actors_of_class(fresh_world, unreal.SamuraiEnemyCharacter)
            if not foes:
                return
            world, player, enemy = fresh_world, fresh, foes[0]
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            enemy.set_ai_enabled(False)
            combat, just, energy, pause = player.combat, player.just_combat, player.energy, player.attack_hit_pause
            check(abs(enemy.get_health() - original['enemy_max']) < .01 and hp() == 100., 'Replay restores actual default player and Boris health')
            check(energy.get_energy() == original['initial'] and energy.finisher_spend_count == 0 and just.finisher_activation_count == 0,
                  'Replay restores default energy and clears the spent-finisher accounting')
            check(abs(energy.get_energy() - energy.get_maximum_energy() / 3.) < .0001 and energy.get_tier() == 1
                  and not combat.is_just_finisher_hyper_armor_active(),
                  'Replay starts at exactly one energy cell in the medium tier with no finisher armor')
            data['replay_energy'] = float(energy.get_energy())
            data['replay_tier'] = int(energy.get_tier())
            check(not enemy.just_finisher_launch_pending and not enemy.just_finisher_launch_active and enemy.just_finisher_launch_count == 0
                  and not pause.hit_pause_active and enemy.mesh.global_anim_rate_scale == 1., 'Replay has no launch or freeze left from the defeated Boris')
            end_case(False)
            return
        now, real = unreal.GameplayStatics.get_time_seconds(world), unreal.GameplayStatics.get_real_time_seconds(world)
        if now <= previous_time:
            return
        step, previous_time = now - previous_time if previous_time >= 0. else 0., now
        if stage == 'settle':
            data['stable'] = data.get('stable', 0) + 1 if 0. < step < .08 else 0
            if case == 'launch':
                if now - data['setup'] >= .25 and 'focus_pressed_at' not in data:
                    key('MiddleMouseButton', True)
                    data['focus_pressed_at'] = now
                if 'focus_pressed_at' in data and now - data['focus_pressed_at'] > .08:
                    key('MiddleMouseButton', False)
            if now - data['setup'] < .8 or data['stable'] < 20:
                return
            if case == 'launch':
                check(player.samurai_camera.get_focus_target() == enemy, 'Mapped MiddleMouseButton locks Boris before the full-flight capture')
            data['start'], data['real_start'] = now, real
            data['baseline'] = snapshot()
            if case == 'rmb':
                check(enemy.try_start_move(probe, player), 'RMB control starts a real authored claw attack')
            else:
                data['denied'] = not combat.request_action(A.LIGHT4)
                check(data['denied'], 'A fourth action cannot be requested without the earned Just chain')
                press('LeftMouseButton', real, 'start')
            stage = 'play'
            return
        for k, until in list(releases.items()):
            if real >= until:
                key(k, False)
                del releases[k]
        row = snapshot()
        row.update(t=now - data['start'], real=real - data['real_start'], ready_probe=bool(data.get('ready_attack_accepted')))
        previous = data['rows'][-1] if data['rows'] else data['baseline']
        data['rows'].append(row)
        if row['damage_count'] > previous['damage_count']:
            data['hits'].append(dict(row, lost=previous['enemy_health'] - row['enemy_health'],
                                     before_action=previous['action'], before_serial=previous['serial']))
            if row['action'] == 'LIGHT4':
                capture('FourthHitFreeze')
                if case == 'wall':
                    spawn_wall(row)
        if case != 'unearned' and row['just_open'] and row['action'] in ('LIGHT1', 'LIGHT2', 'LIGHT3') and row['action'] not in data['requested'] and not keys.get('LeftMouseButton'):
            press('LeftMouseButton', real, 'just')
            data['requested'].append(row['action'])
        if case == 'cancel_before' and row['just_count'] == 3 and row['action'] == 'LIGHT3' and not data.get('cancel_pressed'):
            press('LeftShift', real, 'cancel_before_fourth')
            data['cancel_pressed'] = True
        if row['action'] == 'LIGHT4' and not data.get('fourth_started'):
            data['fourth_started'] = dict(row)
            capture('PaidStartup')
            if case == 'cancel_after':
                press('LeftShift', real, 'cancel_paid_fourth')
            if case == 'whiff':
                before = enemy.get_actor_location()
                after = before + unreal.Vector(0., 1600., 0.)
                enemy.set_actor_location(after, False, True)
                data['whiff_setup'] = dict(reason='Controlled negative fixture: target leaves reach only after Light4 activation',
                                          t=row['t'], before=xyz(before), after=xyz(after))
        if row['launch'] and not row['landing'] and row['height'] > 35.:
            data.setdefault('actual_air_reaction', row['reaction'])
            capture('Takeoff')
        if row['launch'] and row['height'] > 95.:
            capture('AirborneArc')
        if row['landing']:
            data.setdefault('actual_landing_reaction', row['reaction'])
            capture('Landed')
        if case in ('launch', 'launch_max300', 'wall') and row['recovery_count'] == 1 and not row['busy'] and not data.get('ready_checked'):
            capture('Recovered')
            data['ready_checked'] = True
            data['ready_attack_accepted'] = bool(enemy.try_start_move(probe, player))
        if case == 'rmb' and enemy.attacks.last_contact_detected_at >= data['start'] and not data.get('rmb_pressed'):
            press('RightMouseButton', real, 'contact_rmb')
            data['rmb_pressed'] = True
        if case == 'lethal_replay':
            if enemy.is_dead() and not data.get('dead_at'):
                data['dead_at'] = real
                check(just.finisher_activation_count == energy.finisher_spend_count == 1 and energy.get_energy() == 0.,
                      'A genuinely lethal fourth contact still pays its complete activation cost')
                lethal_hits = data['hits']
                check(len(lethal_hits) == 4 and [h['action'] for h in lethal_hits[:3]] == ['LIGHT1', 'LIGHT2', 'LIGHT3']
                      and lethal_hits[-1]['serial'] == lethal_hits[-1]['before_serial'] == data['fourth_started']['serial']
                      and lethal_hits[-1]['before_action'] == 'LIGHT4' and lethal_hits[-1]['enemy_health'] == 0.,
                      'The real fourth-strike serial causes lethal damage before the victory flow cancels its action')
            if data.get('dead_at') and real - data['dead_at'] > 3.6 and mode.battle_resolved:
                check(not enemy.just_finisher_launch_pending and not enemy.just_finisher_launch_active and enemy.just_finisher_launch_count == 0,
                      'A dead target never launches or retains a pending launch')
                check(not pause.hit_pause_active and enemy.mesh.global_anim_rate_scale == 1., 'Lethal contact releases all animation freezes')
                capture('VictoryReplay')
                restore_assets()
                check(unreal.SamuraiEnemyAssetLibrary.click_pie_replay_button(pc), 'The actual victory Replay button accepts a Slate click')
                data['reload_started'], stage = time.monotonic(), 'reload'
            elif row['t'] > 12.:
                raise RuntimeError('The lethal finisher did not resolve the victory and Replay flow')
            return
        if row['t'] > (10. if case in ('launch', 'launch_max300', 'wall') else 7.):
            end_case()
    except Exception:
        finish(traceback.format_exc())


handle = unreal.register_slate_post_tick_callback(tick)
