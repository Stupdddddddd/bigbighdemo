"""Real PIE contacts for attack facing, high-energy armor and reference hitstop.

Only initial energy, actor placement, AI and bounded attack damage are fixture
settings. Every player action uses its mapped key; all damage uses native traces.
No reward, hit, interruption, target-selection or Just callback is synthesized.
"""
import json
import math
import time
import traceback
from pathlib import Path
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraijustrefinevalidate' in FLAGS and '-nosound' not in FLAGS
FPS = int(next((v.split('=', 1)[1] for v in FLAGS if v.startswith('-justfps=')), '60'))
CAPTURE = '-justcapture' in FLAGS
SPECS = {
    'mid_idle_probe': dict(kind='armor', tier=1, move='Probe'),
    'high_idle_probe': dict(kind='armor', tier=2, move='Probe'),
    'mid_attack_probe': dict(kind='armor', tier=1, move='Probe', active=True),
    'high_attack_probe': dict(kind='armor', tier=2, move='Probe', active=True),
    'mid_pounce': dict(kind='armor', tier=1, move='Pounce', distance=650),
    'high_pounce': dict(kind='armor', tier=2, move='Pounce', distance=650),
    'high_lowgrab': dict(kind='armor', tier=2, move='LowGrab', distance=150),
    'high_flurry': dict(kind='armor', tier=2, move='MarchingFlurry', distance=150),
    'high_slam_idle': dict(kind='armor', tier=2, move='LeapSlam', distance=160),
    'high_slam_attack': dict(kind='armor', tier=2, move='LeapSlam', distance=160, active=True),
    'high_lethal': dict(kind='armor', tier=2, move='Probe', active=True, lethal=True),
    'face_front_side': dict(kind='face', tier=1, angle=45, target=True),
    'face_outside_cone': dict(kind='face', tier=1, angle=90, target=False),
    'face_near_behind': dict(kind='face', tier=1, angle=150, target=False),
    'face_locked_side': dict(kind='face', tier=1, angle=90, target=True, locked=True),
    'face_locked_behind': dict(kind='face', tier=1, angle=150, target=True, locked=True),
    'mid_pause': dict(kind='pause', tier=1),
    'high_plain_pause': dict(kind='pause', tier=2, plain=True),
    'high_late_chain': dict(kind='pause', tier=2, chain=True),
    'high_pause_spam': dict(kind='pause', tier=2, spam=True),
    'high_pause_expired': dict(kind='pause', tier=2, expired=True),
    'high_pause_cancel': dict(kind='pause', tier=2, cancel=True),
}
CASES = next((v.split('=', 1)[1].split('+') for v in FLAGS if v.startswith('-justcases=')), list(SPECS))
assert all(c in SPECS for c in CASES)
OUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CodexEnemy'
IMAGES = OUT / ('JustRefinement' + str(FPS))
IMAGES.mkdir(parents=True, exist_ok=True)
RESULT = OUT / ('just-refinement-' + str(FPS) + '.json')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
config = unreal.load_asset('/Game/SamuraiCombat/Energy/DA_SamuraiEnergy')
moves = {n: unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_' + n)
         for n in ('Probe', 'Pounce', 'LowGrab', 'MarchingFlurry', 'LeapSlam')}
original = {'initial': float(config.initial_energy), 'damage': {n: float(m.damage) for n, m in moves.items()}}
report = {'status': 'starting', 'fps': FPS, 'cases': [], 'checks': [], 'captures': [],
          'method': 'Fresh PIE worlds, real mapped input edges, actual authored enemy and sword contacts'}
stage, index, case, spec = 'begin', 0, '', {}
data, keys, releases = {}, {}, {}
world = pc = player = enemy = combat = just = energy = pause = feedback = facing = None
started, previous_time, handle = time.monotonic(), -1., None


def en(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def xyz(value):
    return [float(value.x), float(value.y), float(value.z)]


def hp():
    return float(player.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def yaw_error(a, b):
    return abs((a - b + 180.) % 360. - 180.)


def check(passed, label, **details):
    report['checks'].append(dict(case=case, passed=bool(passed), label=label, **details))


def key(key_name, down):
    if keys.get(key_name, False) == down:
        return
    keys[key_name] = down
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+' if down else '-') + 'key ' + key_name, pc)


def press(key_name, real, label):
    key(key_name, True)
    releases[key_name] = real + .035
    data['inputs'].append(dict(key=key_name, kind=label, real=real - data['real_start'],
                               t=unreal.GameplayStatics.get_time_seconds(world) - data['start'],
                               action=en(combat.current_action), serial=int(combat.action_serial),
                               just_count=int(just.just_success_count),
                               remaining=float(pause.get_input_window_seconds_remaining()),
                               just_open=bool(just.is_just_window_open())))


def restore_assets():
    config.set_editor_property('initial_energy', original['initial'])
    for n, value in original['damage'].items():
        moves[n].set_editor_property('damage', value)


def save():
    RESULT.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')


def capture(label):
    full = case + '_' + label
    if not CAPTURE or any(c['label'] == full for c in report['captures']):
        return
    path = IMAGES / (full + '.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, str(path)):
        report['captures'].append(dict(label=full, file=str(path), row=len(data['rows']) - 1))


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    restore_assets()
    report['error'] = error
    if error and data and not any(c is data for c in report['cases']):
        report['cases'].append(data)
    report['failures'] = sum(not c['passed'] for c in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else 'passed'
    save()
    if error:
        unreal.log_error(error)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def snapshot():
    ability = combat.get_active_ability()
    return dict(action=en(combat.current_action), phase=en(combat.current_phase), serial=int(combat.action_serial),
                health=hp(), energy=float(energy.get_energy()), energy_tier=int(energy.get_tier()),
                player=xyz(player.get_actor_location()), enemy=xyz(enemy.get_actor_location()),
                yaw=float(player.get_actor_rotation().yaw), velocity=xyz(player.get_velocity()),
                source=float(ability.get_montage_position()) if ability else -1.,
                montage=str(ability.get_action_montage().get_path_name()) if ability and ability.get_action_montage() else '',
                attack_tier=int(just.attack_tier_snapshot), just_open=bool(just.is_just_window_open()),
                just_count=int(just.just_success_count), streak=int(just.consecutive_high_just),
                queued=en(just.get_queued_action()), finishers=int(just.finisher_activation_count),
                just_sound=int(player.combat_audio.just_play_count),
                finish_sound=int(player.combat_audio.just_finish_play_count),
                hitpause=bool(pause.hit_pause_active), pause_count=int(pause.hit_pause_count),
                pause_seconds=float(pause.last_hit_pause_seconds), pause_restores=int(pause.hit_pause_restore_count),
                pause_original=float(pause.last_original_play_rate), pause_rate=float(pause.last_applied_play_rate),
                full_stop=bool(pause.full_hit_stop_active), pause_remaining=float(pause.get_input_window_seconds_remaining()),
                victim_freezes=int(pause.victim_freeze_count), victim_restores=int(pause.victim_restore_count),
                enemy_anim_rate=float(enemy.mesh.global_anim_rate_scale), enemy_paused=bool(enemy.weapon_hit_paused),
                enemy_state_elapsed=float(enemy.state_elapsed), enemy_stunned=bool(enemy.just_stunned),
                armor=bool(combat.is_high_energy_hyper_armor_active()), armor_contacts=int(feedback.hyper_armor_contact_count),
                outgoing=int(combat.damage_application_count), contacts=int(enemy.attacks.contact_count),
                confirmed=int(enemy.attacks.confirmed_hit_count), enemy_source=float(enemy.attacks.get_source_time()),
                enemy_completed=int(enemy.attacks.completed_attack_count),
                lights=int(feedback.light_hit_reaction_count), recoils=int(feedback.light_hit_recoil_count),
                strong=int(feedback.strong_hit_reaction_count), knockdowns=int(feedback.knockdown_count),
                knockdown=en(feedback.knockdown_state), light_recoil=bool(feedback.is_light_hit_recoil_active()),
                incoming_fx=int(feedback.damage_feedback_count), incoming_pause=bool(feedback.hit_stop_active),
                dead=bool(player.playing_death), enemy_stuns=int(enemy.just_stun_count),
                selected=facing.get_attack_target() == enemy, selection=str(facing.selection_reason),
                selections=int(facing.target_selection_count), focus=player.samurai_camera.get_focus_target() == enemy,
                dilation=float(unreal.GameplayStatics.get_global_time_dilation(world)))


def validate_armor():
    rows, incoming = data['rows'], data['incoming']
    move, high = moves[spec['move']], spec['tier'] == 2
    check(len(incoming) >= 1, 'The authored enemy attack makes a real damaging contact')
    check(all(r['energy_tier'] == spec['tier'] for r in rows if r['health'] > 0.),
          'The living player stays in the intended armor tier')
    if spec.get('lethal'):
        check(hp() == 0. and player.playing_death, 'High-energy armor does not prevent lethal damage or death')
        check(not pause.hit_pause_active and en(just.get_queued_action()) == 'NONE', 'Death clears attack pause and Just continuation')
        return
    expected = float(move.damage) * (float(config.high_incoming_damage_multiplier) if high else 1.)
    check(incoming and all(abs(r['lost'] - expected) < .02 for r in incoming),
          'Real GAS damage retains the current tier multiplier', expected_per_contact=expected,
          observed=[r['lost'] for r in incoming])
    slam = spec['move'] == 'LeapSlam'
    if high and not slam:
        check(feedback.hyper_armor_contact_count == len(incoming), 'Each nonlethal real contact uses the high-energy armor response')
        check(feedback.light_hit_reaction_count == feedback.light_hit_recoil_count == feedback.strong_hit_reaction_count == feedback.knockdown_count == 0,
              'High energy suppresses light reaction, strong reaction, recoil and knockdown for this move')
        if spec.get('active'):
            check(incoming and incoming[0]['before']['action'] == 'LIGHT1', 'The damaging contact arrives during a mapped Light1')
            check(incoming and incoming[0]['after']['action'] == 'LIGHT1'
                  and incoming[0]['before']['serial'] == incoming[0]['after']['serial']
                  and incoming[0]['before']['montage'] == incoming[0]['after']['montage'],
                  'High energy preserves the live attack montage and activation serial through contact')
        elif spec['move'] == 'Probe':
            retreat = max(math.dist(r['player'][:2], data['origin'][:2]) for r in rows)
            check(retreat < 5., 'Standing armor has no forced retreat', maximum_displacement_cm=retreat)
    elif slam or spec['move'] == 'Pounce':
        check(feedback.hyper_armor_contact_count == 0, 'Unarmored contacts and the authored armor breaker bypass the armor response')
        check(feedback.knockdown_count == 1 and any(r['knockdown'] == 'AIRBORNE' for r in rows),
              'This unarmored or armor-breaking contact launches a real knockdown')
        check(max(r['player'][2] for r in rows) - data['origin'][2] > 50., 'Knockdown physically lifts the player off the floor')
        if spec.get('active'):
            check(incoming and incoming[0]['before']['action'] == 'LIGHT1' and incoming[0]['after']['action'] != 'LIGHT1',
                  'Ground slam interrupts the active player attack despite high energy')
    else:
        check(feedback.light_hit_reaction_count == 1 and feedback.light_hit_recoil_count == 1,
              'Medium energy retains the ordinary hit reaction and forced retreat')
        if spec.get('active'):
            check(incoming and incoming[0]['before']['action'] == 'LIGHT1' and incoming[0]['after']['action'] != 'LIGHT1',
                  'Medium energy does not inherit high-energy attack armor')
    if spec['move'] == 'MarchingFlurry':
        check(enemy.attacks.completed_attack_count == 1 and len(incoming) == 10,
              'All ten independent real flurry contacts complete without interrupting the armored player', contacts=len(incoming))
    check(feedback.damage_feedback_count == len(incoming), 'Each damaging contact retains its audiovisual feedback')


def validate_facing():
    rows = data['rows']
    attack = [r for r in rows if r['action'] == 'LIGHT1']
    selected = [r for r in attack if r['selected']]
    if spec['target']:
        check(bool(selected), 'The real attack selects the eligible Boris target')
        check(selected and all(r['selection'] == ('Locked' if spec.get('locked') else 'FrontAssist') for r in selected),
              'Selection uses the correct locked or forward-assist rule')
        active = [r for r in attack if r['phase'] == 'ACTIVE']
        check(active and min(yaw_error(r['yaw'], spec['angle']) for r in active) < 8.,
              'Attack heading faces Boris by the first damage phase')
        check(combat.damage_application_count == 1, 'Corrected facing produces one actual sword contact')
    else:
        check(not selected and facing.target_selection_count == 0, 'Unlocked assistance does not snap toward enemies outside its forward cone')
        check(attack and max(yaw_error(r['yaw'], 0.) for r in attack) < 3., 'An unselected side or rear enemy does not rotate the attack')
    check(not facing.get_attack_target(), 'Attack target ownership clears after the montage ends')


def validate_pause():
    rows, hits = data['rows'], data['outgoing']
    high = spec['tier'] == 2
    check(bool(hits), 'The pause is earned by an actual sword hit')
    for hit in hits:
        action = hit['action']
        expected = float(config.just_hit_pause_seconds) if not high else float(
            config.high_finisher_hit_stop_seconds if action == 'LIGHT4' else
            config.high_first_hit_stop_seconds if action == 'LIGHT1' else
            config.high_just_hit_stop_seconds if spec.get('chain') or spec.get('spam') else config.high_ordinary_hit_stop_seconds)
        check(abs(hit['pause_seconds'] - expected) < .002, 'Hitstop duration matches the intended action branch',
              action=action, expected=expected, actual=hit['pause_seconds'])
        check(abs(hit['pause_rate']) < .0001 if high else abs(hit['pause_rate'] / hit['pause_original'] - float(config.just_hit_pause_rate)) < .002,
              'High tier freezes the attack; medium tier retains its existing slower playback', action=action)
        during = [r for r in rows if r['serial'] == hit['serial'] and r['hitpause']]
        if high and during:
            check(max(r['source'] for r in during) - min(r['source'] for r in during) < .003,
                  'High-tier source montage stays stationary during real hitstop', action=action)
            check(all(r['full_stop'] and r['enemy_paused'] and abs(r['enemy_anim_rate']) < .001 for r in during),
                  'High-tier contact freezes the actual victim skeletal animation for the same pause', action=action)
            displacement = max(math.dist(r['enemy'], during[0]['enemy']) for r in during)
            state_advance = max(r['enemy_state_elapsed'] for r in during) - min(r['enemy_state_elapsed'] for r in during)
            check(displacement < 1., 'Frozen Boris does not drift physically between frozen frames',
                  action=action, displacement_cm=displacement)
            check(state_advance < .001, 'Frozen Boris does not advance the state presentation clock',
                  action=action, elapsed_seconds=state_advance)
        if not spec.get('cancel'):
            released = next((r for r in rows if r['real'] > hit['real'] and r['serial'] == hit['serial'] and not r['hitpause']), None)
            clock_key = 't' if high else 'real'
            check(released is not None and abs(released[clock_key] - hit[clock_key] - expected) <= 2. / FPS + .025,
                  'Observed pause lasts the authored world or real-time duration and restores', action=action,
                  clock=clock_key, actual=None if released is None else released[clock_key] - hit[clock_key])
    if spec.get('chain'):
        check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT2', 'LIGHT3', 'LIGHT4'], 'Late-window fresh presses earn all four real strikes')
        check(just.just_success_count == 3 and just.finisher_activation_count == 1 and enemy.just_stun_count == 1,
              'The three valid late presses grant exactly one real finisher and stun')
        check(player.combat_audio.just_play_count == 3 and player.combat_audio.just_finish_play_count == 1,
              'Each accepted Just plays once, including one final success cue')
        late = [i for i in data['inputs'] if i['kind'] == 'late_just']
        minimum_dispatch = .45 if FPS <= 30 else .6
        check(len(late) == 3 and all(i['fraction'] >= minimum_dispatch and i['just_open'] for i in late),
              'All three real keys are dispatched after the opening portion of their live hitstop window', presses=late)
        accepted = [i for i in data.get('accepted_inputs', []) if i['kind'] == 'late_just']
        check(len(accepted) == 3 and all(i['accepted_fraction'] >= .7 and i['after']['remaining'] > 0. for i in accepted),
              'Native input processing confirms all three Justs near the tail, strictly before expiry', accepted=accepted)
        released_stun = [r for r in rows if r['enemy_stunned'] and not r['enemy_paused']]
        ended = next((r for r in rows if released_stun and r['real'] > released_stun[0]['real'] and not r['enemy_stunned']), None)
        check(released_stun and ended is not None and ended['real'] - released_stun[0]['real'] >= 1.05,
              'Finisher victim thaw preserves the full approximately 1.1 second stun',
              observed=None if ended is None or not released_stun else ended['real'] - released_stun[0]['real'])
    elif spec.get('spam'):
        check(len(data.get('duplicate_presses', [])) >= 1 and just.just_success_count == player.combat_audio.just_play_count == 1,
              'A second fresh edge inside the same pause cannot replay Just or its sound')
        check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT2'] and just.finisher_activation_count == 0,
              'Repeated edges preserve exactly one earned continuation')
    elif spec.get('cancel'):
        check(just.just_success_count == 1 and any(r['action'] == 'DODGE' for r in rows),
              'Mapped roll can cancel the earned pause continuation')
        check(just.consecutive_high_just == 0 and en(just.get_queued_action()) == 'NONE', 'Cancellation clears the high Just chain and pending action')
        check(data.get('cancel_restore_delay', 99.) <= 2. / FPS + .06,
              'Cancelling the frozen montage promptly restores pause ownership', delay=data.get('cancel_restore_delay'))
    else:
        check(just.just_success_count == player.combat_audio.just_play_count == 0,
              'No input, ordinary recovery input or an expired-window input cannot earn Just')
        expected_count = 2 if spec.get('plain') or spec.get('expired') else 1
        check(len(hits) == expected_count, 'The expected ordinary attack sequence still hits', expected=expected_count, actual=len(hits))


def end_case():
    global stage, index
    for k in list(keys):
        key(k, False)
    if spec['kind'] == 'armor':
        validate_armor()
    elif spec['kind'] == 'face':
        validate_facing()
    else:
        validate_pause()
    check(not pause.hit_pause_active and not just.is_just_window_open(), 'No stale attack pause or Just window remains')
    check(not enemy.weapon_hit_paused and abs(enemy.mesh.global_anim_rate_scale - 1.) < .001
          and pause.victim_freeze_count == pause.victim_restore_count, 'Every frozen victim is restored to normal animation')
    check(en(just.get_queued_action()) == 'NONE', 'No pending earned action leaks beyond the scenario')
    check(abs(unreal.GameplayStatics.get_global_time_dilation(world) - 1.) < .001, 'World time remains normal')
    report['cases'].append(data)
    save()
    level.editor_request_end_play()
    index += 1
    stage = 'wait_stop'


def tick(delta):
    global stage, index, case, spec, data, keys, releases, previous_time
    global world, pc, player, enemy, combat, just, energy, pause, feedback, facing
    try:
        if time.monotonic() - started > 600:
            raise RuntimeError('Refinement validation timeout: ' + case + ' / ' + stage)
        if stage == 'wait_stop':
            if editor.get_game_world():
                return
            if index == len(CASES):
                finish()
            else:
                stage = 'begin'
            return
        if stage == 'begin':
            restore_assets()
            case, spec = CASES[index], SPECS[CASES[index]]
            initial = float(config.maximum) * (.8 if spec['tier'] == 2 else .4)
            config.set_editor_property('initial_energy', initial)
            if spec.get('move') == 'MarchingFlurry':
                moves['MarchingFlurry'].set_editor_property('damage', 4.)
            if spec.get('lethal'):
                moves['Probe'].set_editor_property('damage', 200.)
            data = dict(case=case, spec=spec, initial=initial, rows=[], inputs=[], incoming=[], outgoing=[], pause_starts={})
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
            combat, just, energy = player.combat, player.just_combat, player.energy
            pause, feedback, facing = player.attack_hit_pause, player.incoming_hit_feedback, player.attack_facing
            unreal.GameplayStatics.get_game_mode(world).set_editor_property('enable_battle_results', False)
            unreal.SystemLibrary.execute_console_command(world, 'au.DisableAppVolume 1', pc)
            angle, distance = spec.get('angle', 0.), spec.get('distance', 160. if spec['kind'] == 'armor' else 112.)
            e, p = enemy.get_actor_location(), player.get_actor_location()
            player.set_actor_location(unreal.Vector(e.x - math.cos(math.radians(angle)) * distance,
                                                   e.y - math.sin(math.radians(angle)) * distance, p.z), False, True)
            player.set_actor_rotation(unreal.Rotator(yaw=0), True)
            enemy.set_actor_rotation(unreal.Rotator(yaw=angle + 180.), True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8., yaw=angle if spec.get('locked') else 0.))
            if spec.get('locked'):
                # This camera owns its yaw after initialization; merely changing
                # the controller yaw cannot reposition its cached view. Reset
                # fixture framing, then use the real focus key after it settles.
                player.samurai_camera.reset_camera()
            data['setup'] = unreal.GameplayStatics.get_time_seconds(world)
            previous_time, stage = -1., 'settle'
            return
        now, real = unreal.GameplayStatics.get_time_seconds(world), unreal.GameplayStatics.get_real_time_seconds(world)
        if now <= previous_time:
            return
        step, previous_time = now - previous_time if previous_time >= 0 else 0., now
        if stage == 'settle':
            data['stable'] = data.get('stable', 0) + 1 if 0 < step < .08 else 0
            if spec.get('locked'):
                if now - data['setup'] >= .25 and 'focus_pressed_at' not in data:
                    key('MiddleMouseButton', True)
                    data['focus_pressed_at'] = now
                if 'focus_pressed_at' in data and now - data['focus_pressed_at'] > .08:
                    key('MiddleMouseButton', False)
            if now - data['setup'] < .8 or data['stable'] < 20:
                return
            check(abs(energy.get_energy() - data['initial']) < .01, 'Fresh PIE has the intended initial energy')
            if spec.get('locked'):
                check(player.samurai_camera.get_focus_target() == enemy, 'Mapped focus input acquires Boris')
                # Fixture starts each attack at the specified angular error. This
                # is setup before input; no pose or actor is moved during combat.
                player.set_actor_rotation(unreal.Rotator(yaw=0), True)
            data['origin'] = xyz(player.get_actor_location())
            data['start'], data['real_start'] = now, real
            data['baseline'] = snapshot()
            if spec['kind'] == 'armor':
                check(enemy.try_start_move(moves[spec['move']], player), 'Starts the authored enemy attack')
                if FPS <= 30 and spec.get('active'):
                    bounds = enemy.attacks.get_parry_window_bounds(False, 0)
                    assert bounds and len(bounds) >= 2, 'The active fixture needs the authored first contact window'
                    data['active_press_source'] = max(0., float(bounds[-2]) - float(moves[spec['move']].play_rate) * 3. / FPS)
            else:
                press('LeftMouseButton', real, 'start')
            stage = 'play'
            return
        for k, until in list(releases.items()):
            if real >= until:
                key(k, False)
                del releases[k]
        row = snapshot()
        row.update(t=now - data['start'], real=real - data['real_start'])
        previous = data['rows'][-1] if data['rows'] else data['baseline']
        data['rows'].append(row)
        # Console keys enter the native input pipeline two game ticks after
        # this Slate callback. Store both dispatch and observed native state;
        # a dispatch-time open window alone is never called a successful Just.
        if row['action'] != previous['action'] or row['serial'] != previous['serial']:
            data.setdefault('input_transitions', []).append(dict(
                t=row['t'], real=row['real'], before_action=previous['action'], before_serial=previous['serial'],
                after_action=row['action'], after_serial=row['serial'], just_open=row['just_open'],
                remaining=row['pause_remaining'], just_count=row['just_count']))
        if row['just_count'] > previous['just_count']:
            submitted = next((i for i in reversed(data['inputs'])
                              if i['serial'] == row['serial'] and i['kind'] in ('late_just', 'just')), None)
            if submitted:
                data.setdefault('accepted_inputs', []).append(dict(
                    kind=submitted['kind'], dispatch_real=submitted['real'], accepted_real=row['real'],
                    delay=row['real'] - submitted['real'],
                    accepted_fraction=1. - row['pause_remaining'] / row['pause_seconds'],
                    before=dict(action=previous['action'], serial=previous['serial'], just_open=previous['just_open'],
                                remaining=previous['pause_remaining'], just_count=previous['just_count']),
                    after=dict(action=row['action'], serial=row['serial'], just_open=row['just_open'],
                               remaining=row['pause_remaining'], just_count=row['just_count'])))
        if row['health'] < previous['health'] - .001:
            data['incoming'].append(dict(lost=previous['health'] - row['health'], before=previous, after=dict(row)))
            capture('IncomingContact')
        if row['outgoing'] > previous['outgoing']:
            data['outgoing'].append(dict(row))
            data['pause_starts'][str(row['serial'])] = row['real']
            capture('Hit_' + row['action'])
        active_due = (row['enemy_source'] >= data['active_press_source']) if 'active_press_source' in data else (
            enemy.attacks.last_contact_detected_at >= data['start'])
        if spec['kind'] == 'armor' and spec.get('active') and active_due and not data.get('attack_pressed'):
            press('LeftMouseButton', real, 'attack_before_resolution')
            data['attack_pressed'] = True
        if spec['kind'] == 'pause':
            start = data['pause_starts'].get(str(row['serial']))
            elapsed = row['real'] - start if start is not None else -1.
            if row['full_stop'] and start is not None:
                # Match the reference game's world-time freeze clock. Capturing
                # a viewport must not turn a still-live pause into a late press.
                elapsed = row['pause_seconds'] - row['pause_remaining']
            first = row['action'] == 'LIGHT1'
            wants = bool(spec.get('chain')) and row['action'] in ('LIGHT1', 'LIGHT2', 'LIGHT3') and row['action'] not in data.get('requested_stages', [])
            wants |= bool(spec.get('spam') or spec.get('cancel')) and first
            input_lead = 3. / FPS if FPS <= 30 else max(.055, 2. / FPS)
            threshold = max(0., row['pause_seconds'] - input_lead) if spec.get('chain') else .015
            if wants and row['just_open'] and elapsed >= threshold and not keys.get('LeftMouseButton') and row['serial'] not in data.get('earned', []):
                press('LeftMouseButton', real, 'late_just' if spec.get('chain') else 'just')
                data['inputs'][-1]['fraction'] = elapsed / row['pause_seconds']
                data.setdefault('earned', []).append(row['serial'])
                data.setdefault('requested_stages', []).append(row['action'])
                data['earned_real'] = row['real']
            if spec.get('spam') and first and data.get('earned') and elapsed >= .09 and row['hitpause'] and not data.get('duplicate_presses') and not keys.get('LeftMouseButton'):
                press('LeftMouseButton', real, 'duplicate')
                data['duplicate_presses'] = [row['real']]
            if spec.get('cancel') and data.get('earned') and row['real'] - data['earned_real'] >= .035 and not data.get('cancel_at'):
                press('LeftShift', real, 'cancel')
                data['cancel_at'] = row['real']
            if data.get('cancel_at') and not row['hitpause'] and 'cancel_restore_delay' not in data:
                data['cancel_restore_delay'] = row['real'] - data['cancel_at']
            if spec.get('expired') and first and start is not None and not row['hitpause'] and not data.get('expired_pressed'):
                press('LeftMouseButton', real, 'expired')
                data['expired_pressed'] = True
            if (spec.get('plain') or spec.get('expired')) and first and row['phase'] == 'RECOVERY' and not data.get('plain_pressed') and not keys.get('LeftMouseButton'):
                press('LeftMouseButton', real, 'recovery')
                data['plain_pressed'] = True
            if row['action'] == 'LIGHT4' and row['phase'] == 'WINDUP':
                capture('FinisherWindup')
            if row['enemy_stuns']:
                capture('FinisherStun')
        if row['knockdown'] == 'AIRBORNE':
            capture('Airborne')
        if spec['kind'] == 'face' and row['phase'] == 'ACTIVE':
            capture('FacingAtStrike')
        duration = 9. if spec.get('move') == 'MarchingFlurry' or spec.get('chain') else (
            7. if spec.get('move') in ('Pounce', 'LowGrab', 'LeapSlam') else 4.5)
        if row['t'] > duration:
            end_case()
    except Exception:
        finish(traceback.format_exc())


handle = unreal.register_slate_post_tick_callback(tick)
