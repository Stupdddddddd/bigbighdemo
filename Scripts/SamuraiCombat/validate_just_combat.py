"""Real PIE inputs and contacts for energy-gated Just chains and guard exhaustion.

Only initial energy/maximum, actor placement, AI and the death-fixture attack
damage are configured. No success, reward, damage or stun callback is synthesized.
"""
import json
import math
import time
import traceback
from pathlib import Path
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraijustvalidate' in FLAGS
assert '-nosound' not in FLAGS
FPS = int(next((v.split('=', 1)[1] for v in FLAGS if v.startswith('-justfps=')), '60'))
CASES = next((v.split('=', 1)[1].split('+') for v in FLAGS if v.startswith('-justcases=')), [
    'low', 'mid_plain', 'mid_just', 'mid_early', 'mid_late', 'held', 'whiff',
    'high_complete', 'high_locked', 'high_spam', 'high_missed', 'mid_cancel', 'tier_cross',
    'zero_block', 'guard_deplete', 'tap_zero', 'tap_max300', 'precision_zero', 'death_restart'])
CAPTURE = '-justcapture' in FLAGS
FINISH_CASES = ('high_complete', 'high_locked', 'high_spam')
A, P = unreal.SamuraiActionId, unreal.SamuraiActionPhase
OUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CodexEnemy'
IMAGES, AUDIO = OUT / ('JustCombat' + str(FPS)), OUT / ('JustAudio' + str(FPS))
IMAGES.mkdir(exist_ok=True)
AUDIO.mkdir(exist_ok=True)
RESULT = OUT / ('just-combat-' + str(FPS) + '.json')
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
config = unreal.load_asset('/Game/SamuraiCombat/Energy/DA_SamuraiEnergy')
probe = unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_Probe')
original = {'initial': float(config.initial_energy), 'maximum': float(config.maximum), 'probe_damage': float(probe.damage)}
report = {'status': 'starting', 'fps': FPS, 'cases': [], 'checks': [], 'captures': [], 'audio_captures': [],
          'method': 'Fresh PIE / real mapped presses / real blade and enemy traces / authored montage timelines'}
stage, index, case = 'begin', 0, ''
data, keys, releases = {}, {}, {}
world = pc = player = enemy = combat = just = energy = pause = audio = mode = None
started, previous_time = time.monotonic(), -1.
handle = None


def name(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def hp(actor):
    if isinstance(actor, unreal.SamuraiEnemyCharacter):
        return float(actor.get_health())
    return float(actor.combat_attributes.get_editor_property('health').get_editor_property('current_value'))


def xyz(value):
    return [float(value.x), float(value.y), float(value.z)]


def check(condition, label, **details):
    report['checks'].append(dict(case=case, passed=bool(condition), label=label, **details))


def key(key_name, down):
    if keys.get(key_name, False) == down:
        return
    keys[key_name] = down
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+' if down else '-') + 'key ' + key_name, pc)


def press(key_name, real_now):
    key(key_name, True)
    releases[key_name] = real_now + .055


def position(distance):
    e, p = enemy.get_actor_location(), player.get_actor_location()
    player.set_actor_location(unreal.Vector(e.x - distance, e.y, p.z), False, True)
    player.set_actor_rotation(unreal.Rotator(yaw=0), True)
    enemy.set_actor_rotation(unreal.Rotator(yaw=180), True)
    pc.set_control_rotation(unreal.Rotator(pitch=-8, yaw=0))


def capture(label):
    if not CAPTURE:
        return
    full = case + '_' + label
    if any(row['label'] == full for row in report['captures']):
        return
    path = IMAGES / (full + '.png')
    if unreal.SamuraiEnemyAssetLibrary.capture_pie_viewport(pc, str(path)):
        report['captures'].append({'label': full, 'file': str(path)})


def save():
    RESULT.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')


def restore_assets():
    config.set_editor_property('initial_energy', original['initial'])
    config.set_editor_property('maximum', original['maximum'])
    probe.set_editor_property('damage', original['probe_damage'])


def stop_recording():
    if data.get('recording'):
        unreal.AudioMixerLibrary.stop_recording_output(
            world, unreal.AudioRecordingExportType.WAV_FILE, case, str(AUDIO))
        data['recording'] = False
        data['audio_stop_real'] = time.monotonic()


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    if data.get('recording'):
        try:
            stop_recording()
        except Exception:
            report['audio_stop_error'] = traceback.format_exc()
    restore_assets()
    report['error'] = error
    report['failures'] = sum(not row['passed'] for row in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else 'passed'
    save()
    if error:
        unreal.log_error(error)
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def end_case():
    global stage
    for key_name in list(keys):
        key(key_name, False)
    data['final'] = snapshot()
    stop_recording()
    if 'audio_capture' in data:
        stage = 'flush_audio'
    else:
        finish_case()


def finish_case():
    global index, stage
    if 'audio_capture' in data:
        path = Path(data['audio_capture'])
        valid = path.is_file() and path.stat().st_size > 44
        check(valid, 'Actual mixer output is exported for the Just chain', file=str(path))
        report['audio_captures'].append({'case': case, 'file': str(path), 'bytes': path.stat().st_size if valid else 0})
    report['cases'].append(data)
    save()
    level.editor_request_end_play()
    index += 1
    stage = 'wait_stop'


def snapshot():
    ability = combat.get_active_ability()
    return {'action': name(combat.current_action), 'phase': name(combat.current_phase),
            'serial': int(combat.action_serial), 'energy': float(energy.get_energy()),
            'energy_tier': int(energy.get_tier()), 'attack_tier': int(just.attack_tier_snapshot),
            'just_open': bool(just.is_just_window_open()), 'just_count': int(just.just_success_count),
            'streak': int(just.consecutive_high_just), 'queued': name(just.get_queued_action()),
            'gain_multiplier': float(just.current_hit_energy_multiplier),
            'unlocks': int(just.finisher_unlock_count), 'finishers': int(just.finisher_activation_count),
            'hitpause': bool(pause.hit_pause_active), 'pause_count': int(pause.hit_pause_count),
            'pause_seconds': float(pause.last_hit_pause_seconds),
            'original_rate': float(pause.last_original_play_rate), 'applied_rate': float(pause.last_applied_play_rate),
            'pause_restores': int(pause.hit_pause_restore_count),
            'full_stop': bool(pause.full_hit_stop_active), 'pause_remaining': float(pause.get_input_window_seconds_remaining()),
            'victim_freezes': int(pause.victim_freeze_count), 'victim_restores': int(pause.victim_restore_count),
            'enemy_anim_rate': float(enemy.mesh.global_anim_rate_scale), 'enemy_paused': bool(enemy.weapon_hit_paused),
            'just_sound': int(audio.just_play_count), 'finish_sound': int(audio.just_finish_play_count),
            'voices': int(audio.get_playing_voice_count()), 'last_sound': str(audio.last_played_asset),
            'damage_events': int(combat.damage_application_count), 'light_awards': int(energy.light_awards),
            'precision_count': int(combat.precision_defense_count),
            'player_health': hp(player), 'enemy_health': hp(enemy),
            'stunned': bool(enemy.just_stunned), 'stuns': int(enemy.just_stun_count),
            'guarding': bool(combat.is_guarding()), 'guard_defense': bool(combat.is_guard_defense_active()),
            'blocks': int(combat.block_hit_count), 'block_recoils': int(combat.block_recoil_count),
            'block_recoil_active': bool(combat.is_block_recoil_active()),
            'focus_locked': bool(player.samurai_camera.get_focus_target() == enemy),
            'speed': float(ability.get_energy_speed_multiplier()) if ability else 0.,
            'damage_multiplier': float(ability.get_energy_damage_multiplier()) if ability else 0.,
            'source': float(ability.get_montage_position()) if ability else -1.,
            'player': xyz(player.get_actor_location()), 'enemy': xyz(enemy.get_actor_location()),
            'player_yaw': float(player.get_actor_rotation().yaw), 'enemy_yaw': float(enemy.get_actor_rotation().yaw),
            'dilation': float(unreal.GameplayStatics.get_global_time_dilation(world))}


def validate():
    rows, hits = data['rows'], data['hits']
    check(all(-.001 <= r['energy'] <= data['maximum'] + .001 for r in rows), 'Energy remains within the configured GAS bounds')
    check(not pause.hit_pause_active and not just.is_just_window_open(), 'Attack hitpause and Just window finish cleanly')
    check(name(just.get_queued_action()) == 'NONE', 'No earned continuation remains queued after the sequence')
    check(all(r['voices'] <= 12 for r in rows), 'Feedback voices stay bounded')
    check(abs(unreal.GameplayStatics.get_global_time_dilation(world) - 1.) < .001, 'World time is restored')
    if case not in FINISH_CASES and case != 'death_restart':
        check(just.finisher_activation_count == 0 and enemy.just_stun_count == 0, 'This scenario cannot grant a fourth strike or its stun')
    if case in ('low', 'tier_cross'):
        check(len(hits) == 1 and hits[0]['action'] == 'LIGHT1', 'One actual ordinary first strike hits')
        check(just.just_success_count == 0 and audio.just_play_count == 0, 'A low-tier strike cannot earn Just or its sound')
        check(hits and abs(hits[0]['pause_seconds'] - .045) < .002,
              'Low-tier first strike retains the original 45ms pause')
        check(hits and abs(hits[0]['applied_rate'] / hits[0]['original_rate'] - .15) < .002,
              'Low-tier pause retains the original animation slowdown')
        check(abs(energy.get_energy() - (data['initial'] + 4.)) < .01, 'Ordinary hit retains its four-energy reward')
        if case == 'tier_cross':
            check(energy.get_tier() == 1 and all(r['attack_tier'] == 0 and r['speed'] == 1. for r in rows if r['action'] == 'LIGHT1'),
                  'Crossing one-third during damage does not retime or upgrade the current low-tier swing')
    elif case in ('mid_plain', 'mid_just', 'mid_early', 'mid_late'):
        expected_just = 1 if case == 'mid_just' else 0
        check(len(hits) == 2 and [h['action'] for h in hits] == ['LIGHT1', 'LIGHT2'], 'Real LMB inputs produce exactly two linked strikes')
        check(just.just_success_count == expected_just and audio.just_play_count == expected_just,
              'Only the fresh input inside the real pause earns one Just and one sound')
        check(all(abs(h['pause_seconds'] - float(config.just_hit_pause_seconds)) < .002 for h in hits),
              'Medium-tier actual contacts use the stronger authored hitpause')
        check(all(abs(h['applied_rate'] / h['original_rate'] - float(config.just_hit_pause_rate)) < .002 for h in hits),
              'Medium-tier montage slowdown uses the enhanced rate')
        expected_energy = data['initial'] + (12. if expected_just else 8.)
        check(abs(energy.get_energy() - expected_energy) < .01, 'Only an earned next strike receives doubled hit energy', expected=expected_energy, actual=energy.get_energy())
        if case == 'mid_just':
            check(hits and abs(hits[-1]['gain_multiplier'] - 2.) < .001, 'Just reward belongs to the next linked strike')
            check(any(r['queued'] == 'LIGHT2' for r in rows), 'An earned single press survives until the legal recovery handoff')
        if case == 'mid_early':
            early = [p for p in data['inputs'] if p['kind'] == 'early']
            check(len(early) == 1 and hits and early[0]['real'] < hits[0]['real'] and not early[0]['window_open'],
                  'The extra fresh LMB is pressed before actual contact and is never promoted retroactively to Just')
    elif case in ('held', 'whiff'):
        check(just.just_success_count == audio.just_play_count == 0, 'Holding or missing cannot manufacture Just presses')
        check(just.finisher_unlock_count == 0, 'No finisher entitlement is created')
        if case == 'whiff':
            check(not hits and combat.damage_application_count == 0 and pause.hit_pause_count == 0,
                  'An actual miss has no damage, hitpause or Just window')
            check(energy.get_energy() == data['initial'], 'A miss grants no energy')
        else:
            check(len(hits) == 1 and len({r['serial'] for r in rows if r['action'].startswith('LIGHT')}) == 1,
                  'Holding LMB across the pause does not generate a second discrete attack')
    elif case in FINISH_CASES:
        check(just.just_success_count == 3 and audio.just_play_count == 3, 'Three actual pause-time inputs produce exactly three Just successes and cues')
        check(just.finisher_unlock_count == 1 and just.finisher_activation_count == 1,
              'The complete high-tier sequence earns and consumes exactly one fourth strike')
        check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT2', 'LIGHT3', 'LIGHT4'],
              'All three ordinary blades and the new finisher produce real distinct damage')
        check(enemy.just_stun_count == 1 and any(r['stunned'] for r in rows), 'The fourth actual hit stuns Boris exactly once')
        check(not enemy.just_stunned and data.get('attack_rejected_during_stun', False), 'Stun blocks attacks and then releases normally')
        check(audio.just_finish_play_count == 1, 'The earned finisher plays its success accent once')
        check(all(h['attack_tier'] == 2 for h in hits[:3]), 'All three qualifying attacks started in the highest energy tier')
        expected_stops = [float(config.high_first_hit_stop_seconds), float(config.high_just_hit_stop_seconds),
                          float(config.high_just_hit_stop_seconds), float(config.high_finisher_hit_stop_seconds)]
        check(len(hits) == 4 and all(abs(h['pause_seconds'] - duration) < .002 for h, duration in zip(hits, expected_stops)),
              'High-tier contacts use first, Just-linked and finisher hitstop durations')
        check(all(h['full_stop'] and abs(h['applied_rate']) < .0001 and h['enemy_paused'] for h in hits),
              'Each high-tier contact fully pauses attacker and victim animation')
        check(abs(energy.get_energy() - data['maximum']) < .01, 'The complete chain reaches the energy cap without overflow')
        if case == 'high_spam':
            repeats = [p for p in data['inputs'] if p['kind'] == 'repeat']
            check(len(repeats) == 3 and all(p['pause_active'] for p in repeats),
                  'Each already-earned pause receives a second real release-and-press without duplicate Just, sound or finisher')
        if case == 'high_locked':
            check(all(r['focus_locked'] for r in rows if r['action'].startswith('LIGHT')),
                  'The real lock-on target stays selected throughout the entire four-strike chain')
    elif case == 'high_missed':
        check(just.just_success_count == 2 and audio.just_play_count == 2, 'The first and third timed presses succeed independently')
        check(just.finisher_unlock_count == 0 and all(r['action'] != 'LIGHT4' for r in rows),
              'Missing the middle Just prevents a fourth strike despite two other successes')
        check(len(hits) >= 3, 'The missed-Just sequence still performs an ordinary complete combo')
    elif case == 'mid_cancel':
        check(just.just_success_count == 1 and any(r['action'] == 'DODGE' for r in rows), 'A real Shift press interrupts a Just-armed strike')
        check([h['action'] for h in hits] == ['LIGHT1', 'LIGHT1'], 'After dodge, a fresh ordinary chain starts at Light1')
        check(abs(energy.get_energy() - (data['initial'] + 8.)) < .01 and hits[-1]['gain_multiplier'] == 1.,
              'The cancelled continuation does not transfer bonus energy into a fresh chain')
    elif case in ('zero_block', 'guard_deplete'):
        expected_blocks = 1 if case == 'guard_deplete' else 0
        check(combat.block_hit_count == expected_blocks and energy.block_costs == expected_blocks,
              'Only a contact with positive energy earns an ordinary block')
        check(combat.block_recoil_count == expected_blocks,
              'Only the positively defended contact starts one physical block recoil')
        check(hp(player) < 100. and not combat.is_guard_defense_active(), 'A real enemy contact damages exhausted guard')
        check(energy.get_energy() == 0 and combat.tap_parry_count == combat.precision_defense_count == 0,
              'An empty held guard neither underflows nor accidentally parries')
        if case == 'guard_deplete':
            check(data.get('second_attack_started', False), 'A second authored attack tests the exhausted guard')
            minimum_retreat = max(30., min(100., float(probe.block_recoil_distance)) * .65)
            check(any(r['block_recoil_active'] for r in rows) and data.get('recoil_peak_cm', 0.) >= minimum_retreat,
                  'Spending the last energy preserves a visibly displaced completed block recoil before the next attack',
                  actual_cm=data.get('recoil_peak_cm', 0.), minimum_cm=minimum_retreat)
        else:
            check(data.get('zero_guard_stance', False), 'Zero energy retains the guard stance for a timed LMB parry input')
    elif case in ('tap_zero', 'tap_max300'):
        check(combat.tap_parry_count == 1 and hp(player) == 100., 'A fresh contact-timed RMB still succeeds from zero energy')
        check(energy.tap_awards == 1 and energy.block_costs == 0, 'Successful RMB earns one reward without a block cost')
        expected = data['maximum'] / 3.
        check(abs(energy.get_energy() + energy.total_guard_drain - expected) < .05,
              'RMB grants one-third of the actual maximum, with held drain accounted for', expected=expected, actual=energy.get_energy(), drained=energy.total_guard_drain)
        check(audio.tap_play_count == 1, 'The real RMB success still plays its metal cue once')
    elif case == 'precision_zero':
        check(combat.precision_defense_count == 1 and hp(player) == 100., 'Guarded contact-timed LMB remains possible at zero energy')
        check(energy.precision_awards == 1 and any(r['precision_count'] == 1 and abs(r['energy'] - data['maximum']) < .01 for r in rows),
              'The observed successful LMB contact directly fills the energy bar')
        check(abs(energy.get_energy() + energy.total_guard_drain - data['maximum']) < .05,
              'Only subsequently held guard drain reduces the filled energy bar', final=energy.get_energy(), drained=energy.total_guard_drain)
        check(combat.counter_skill_count == 1 and any(r['action'] == 'COUNTER' and abs(r['damage_multiplier'] - 1.25) < .001 for r in rows),
              'The derived Counter snapshots the newly full-energy damage tier')
        check(hp(enemy) < 1500. and combat.damage_application_count > 0, 'The full-energy Counter still makes real damaging contacts')
    else:
        raise RuntimeError('Missing validation for ' + case)
    end_case()


def tick(delta):
    global world, pc, player, enemy, combat, just, energy, pause, audio, mode
    global stage, index, case, data, keys, releases, previous_time
    try:
        if time.monotonic() - started > 480:
            raise RuntimeError('Just validation timed out: ' + case + ' / ' + stage)
        if stage == 'flush_audio':
            elapsed = time.monotonic() - data['audio_stop_real']
            path = Path(data['audio_capture'])
            if elapsed >= .25 and ((path.is_file() and path.stat().st_size > 44) or elapsed >= 3.):
                finish_case()
            return
        if stage == 'wait_stop':
            if editor.get_game_world():
                return
            if index >= len(CASES):
                finish()
            else:
                stage = 'begin'
            return
        if stage == 'begin':
            case = CASES[index]
            maximum = 300. if case == 'tap_max300' else 100.
            initial = 80. if case in FINISH_CASES or case in ('high_missed', 'held', 'whiff', 'death_restart') else (
                40. if case.startswith('mid_') else (31. if case == 'tier_cross' else (13. if case == 'guard_deplete' else 0.)))
            config.set_editor_property('maximum', maximum)
            config.set_editor_property('initial_energy', initial)
            probe.set_editor_property('damage', 200. if case == 'death_restart' else original['probe_damage'])
            data = {'case': case, 'initial': initial, 'maximum': maximum, 'rows': [], 'hits': [], 'inputs': [], 'just_pressed': []}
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
            if not pc or not player or len(enemies) != 1:
                return
            enemy = enemies[0]
            enemy.set_ai_enabled(False)
            combat, just, energy = player.combat, player.just_combat, player.energy
            pause, audio = player.attack_hit_pause, player.combat_audio
            mode = unreal.GameplayStatics.get_game_mode(world)
            mode.set_editor_property('enable_battle_results', case == 'death_restart')
            unreal.SystemLibrary.execute_console_command(world, 'au.DisableAppVolume 1', pc)
            position(1000. if case == 'whiff' else (120. if case == 'precision_zero' else (
                160. if case in ('zero_block', 'guard_deplete', 'tap_zero', 'tap_max300') else 112.)))
            if case in ('zero_block', 'guard_deplete', 'precision_zero'):
                key('RightMouseButton', True)
            if case == 'high_locked':
                key('MiddleMouseButton', True)
            data['setup'] = unreal.GameplayStatics.get_time_seconds(world)
            data['previous_damage'] = int(combat.damage_application_count)
            check(just.just_success_count == just.finisher_activation_count == 0, 'A fresh PIE world starts with no Just entitlements')
            previous_time, stage = -1., 'settle'
            return
        if stage == 'reload':
            if time.monotonic() - data['reload_started'] > 8:
                raise RuntimeError('Replay did not create a fresh player')
            fresh_world = editor.get_game_world()
            if not fresh_world:
                return
            fresh = unreal.GameplayStatics.get_player_pawn(fresh_world, 0)
            fresh_mode = unreal.GameplayStatics.get_game_mode(fresh_world)
            if not fresh or fresh == player or not fresh_mode or fresh_mode.battle_resolved:
                return
            enemies = unreal.GameplayStatics.get_all_actors_of_class(fresh_world, unreal.SamuraiEnemyCharacter)
            if not enemies:
                return
            world, player, enemy, mode = fresh_world, fresh, enemies[0], fresh_mode
            pc = unreal.GameplayStatics.get_player_controller(world, 0)
            enemy.set_ai_enabled(False)
            combat, just, energy, pause, audio = player.combat, player.just_combat, player.energy, player.attack_hit_pause, player.combat_audio
            check(not player.playing_death and hp(player) == 100. and energy.get_energy() == original['initial'], 'Replay restores the actual default player health and energy')
            check(just.just_success_count == just.finisher_activation_count == 0 and name(just.get_queued_action()) == 'NONE', 'Replay has no prior Just sequence or fourth-strike entitlement')
            check(not pause.hit_pause_active and not enemy.just_stunned, 'Replay restores normal animation and enemy state')
            end_case()
            return
        now = unreal.GameplayStatics.get_time_seconds(world)
        real = unreal.GameplayStatics.get_real_time_seconds(world)
        if now <= previous_time:
            return
        step, previous_time = now - previous_time if previous_time >= 0 else 0., now
        if stage == 'settle':
            data['stable'] = data.get('stable', 0) + 1 if 0 < step < .08 else 0
            if case == 'high_locked' and now - data['setup'] > .12:
                key('MiddleMouseButton', False)
            if now - data['setup'] < .8 or data['stable'] < 20:
                return
            check(abs(energy.get_energy() - data['initial']) < .01 if case not in ('zero_block', 'guard_deplete', 'precision_zero') else True,
                  'Fixture begins with the intended energy')
            if case == 'high_locked':
                check(player.samurai_camera.get_focus_target() == enemy, 'Mapped MiddleMouseButton acquires Boris before the chain')
            if case == 'mid_just' or case in FINISH_CASES:
                path = AUDIO / (case + '.wav')
                if path.exists():
                    path.unlink()
                data['audio_capture'] = str(path)
                unreal.AudioMixerLibrary.start_recording_output(world, 12.)
                data['recording'] = True
            if case in ('zero_block', 'guard_deplete', 'tap_zero', 'tap_max300', 'precision_zero'):
                data['zero_guard_stance'] = combat.is_guarding() and not combat.is_guard_defense_active()
                check(enemy.try_start_move(probe, player), 'Starts an authored enemy attack for real defense contact')
            else:
                if case in FINISH_CASES:
                    check(not combat.request_action(A.LIGHT4), 'Light4 cannot be activated without the earned high-tier sequence')
                if case == 'death_restart':
                    check(enemy.try_start_move(probe, player), 'The death fixture uses a real lethal enemy attack')
                if case == 'held':
                    key('LeftMouseButton', True)
                else:
                    press('LeftMouseButton', real)
            data['start'], data['real_start'], stage = now, real, 'play'
            return
        t, rt = now - data['start'], real - data['real_start']
        for key_name, until in list(releases.items()):
            if real >= until:
                key(key_name, False)
                del releases[key_name]
        action, phase, serial = name(combat.current_action), combat.current_phase, int(combat.action_serial)
        row = snapshot()
        row.update(t=t, real=rt)
        data['rows'].append(row)
        if case == 'guard_deplete':
            if row['blocks'] == 1 and 'recoil_origin' not in data:
                data['recoil_origin'] = data['rows'][-2]['player'] if len(data['rows']) > 1 else row['player']
            if 'recoil_origin' in data and not data.get('second_attack_started'):
                data['recoil_peak_cm'] = max(data.get('recoil_peak_cm', 0.), math.dist(row['player'], data['recoil_origin']))
        if row['damage_events'] > data['previous_damage']:
            data['hits'].append(dict(row))
            data['previous_damage'] = row['damage_events']
        if just.is_just_window_open() and action not in data['just_pressed']:
            wants = (case in FINISH_CASES or case == 'high_missed') and action in ('LIGHT1', 'LIGHT2', 'LIGHT3')
            wants |= case in ('mid_just', 'mid_cancel', 'death_restart') and action == 'LIGHT1'
            wants &= not (case == 'high_missed' and action == 'LIGHT2')
            if wants and not keys.get('LeftMouseButton', False):
                press('LeftMouseButton', real)
                data['just_pressed'].append(action)
                data['inputs'].append({'kind': 'just', 'action': action, 'serial': serial, 'real': rt, 'window_open': True})
                if case == 'high_spam':
                    # At 30Hz this gives a real release frame before the second
                    # edge, and the second edge can still be processed inside
                    # the same 130ms montage pause.
                    releases['LeftMouseButton'] = real + .025
                    data['spam_armed'] = {'action': action, 'serial': serial, 'started': real}
                if case == 'mid_cancel':
                    data['armed_at_real'] = real
        spam = data.get('spam_armed')
        if case == 'high_spam' and spam and not spam.get('done') and real - spam['started'] >= .055 and serial == spam['serial'] and pause.hit_pause_active and not keys.get('LeftMouseButton', False):
            press('LeftMouseButton', real)
            releases['LeftMouseButton'] = real + .025
            spam['done'] = True
            data['inputs'].append({'kind': 'repeat', 'action': action, 'serial': serial, 'real': rt, 'pause_active': bool(pause.hit_pause_active)})
        if case in ('mid_plain', 'high_missed') and phase == P.RECOVERY:
            expected = 'LIGHT1' if case == 'mid_plain' else 'LIGHT2'
            if action == expected and not data.get('plain_pressed'):
                press('LeftMouseButton', real)
                data['plain_pressed'] = True
        if case == 'mid_late' and data['hits'] and action == 'LIGHT1' and not just.is_just_window_open() and not pause.hit_pause_active and not data.get('late_pressed'):
            press('LeftMouseButton', real)
            data['late_pressed'] = True
            data['inputs'].append({'kind': 'late', 'action': action, 'serial': serial, 'real': rt, 'window_open': False})
        if case == 'mid_early' and action == 'LIGHT1' and phase == P.WINDUP and row['source'] >= .10 and not data.get('early_pressed') and not keys.get('LeftMouseButton', False):
            press('LeftMouseButton', real)
            data['early_pressed'] = True
            data['inputs'].append({'kind': 'early', 'action': action, 'serial': serial, 'real': rt, 'window_open': bool(just.is_just_window_open())})
        if case == 'mid_early' and data.get('early_pressed') and action == 'LIGHT1' and phase == P.RECOVERY and not data.get('early_recovery_pressed') and not keys.get('LeftMouseButton', False):
            press('LeftMouseButton', real)
            data['early_recovery_pressed'] = True
        if case == 'mid_late' and data.get('late_pressed') and action == 'LIGHT1' and phase == P.RECOVERY and not data.get('late_recovery_pressed') and not keys.get('LeftMouseButton', False):
            # An unearned press has the ordinary short input buffer. If that
            # buffer expired, an explicit recovery press still advances the
            # normal combo; it must not turn the earlier late press into Just.
            press('LeftMouseButton', real)
            data['late_recovery_pressed'] = True
        if case == 'mid_cancel':
            if 'armed_at_real' in data and real - data['armed_at_real'] > .025 and not data.get('cancel_pressed'):
                press('LeftShift', real)
                data['cancel_pressed'] = real
            if data.get('cancel_pressed') and real - data['cancel_pressed'] > 1.05 and action in ('NONE', 'MOVE') and not data.get('fresh_pressed'):
                position(112.)
                press('LeftMouseButton', real)
                data['fresh_pressed'] = True
        if case in ('tap_zero', 'tap_max300', 'precision_zero') and enemy.attacks.last_contact_detected_at >= data['start'] and not data.get('defense_pressed'):
            press('LeftMouseButton' if case == 'precision_zero' else 'RightMouseButton', real)
            data['defense_pressed'] = now
            check(now - enemy.attacks.last_contact_detected_at <= .04, 'Mapped defense is pressed at the observed physical contact')
        if case == 'guard_deplete' and combat.block_hit_count == 1 and t > 1.65 and not data.get('second_attack_started') and not enemy.attacks.is_attacking() and not combat.is_block_recoil_active():
            position(160.)
            if enemy.try_start_move(probe, player):
                data['second_attack_started'] = True
        if case in FINISH_CASES:
            if action == 'LIGHT4' and phase == P.WINDUP:
                capture('FinisherWindup')
            if enemy.just_stunned:
                if 'stun_real' not in data:
                    data['stun_real'] = real
                    capture('FinisherImpact')
                if real - data['stun_real'] >= .20:
                    capture('StunHold')
                    if 'attack_rejected_during_stun' not in data:
                        data['attack_rejected_during_stun'] = not enemy.try_start_move(probe, player)
            if action == 'LIGHT4' and phase == P.RECOVERY:
                capture('FinisherRecovery')
            if 'stun_real' in data and not enemy.just_stunned:
                capture('StunRecovered')
        if case == 'death_restart':
            if player.playing_death and not data.get('death_checked'):
                check(just.just_success_count >= 1, 'The lethal contact occurs after a genuine earned Just')
                check(name(just.get_queued_action()) == 'NONE' and just.consecutive_high_just == 0 and not pause.hit_pause_active,
                      'Actual death clears queued Just, streak and montage slowdown')
                data['death_checked'] = real
            if data.get('death_checked') and mode.battle_resolved and real - data['death_checked'] >= 3.6:
                restore_assets()
                check(unreal.SamuraiEnemyAssetLibrary.click_pie_replay_button(pc), 'Actual replay UI accepts the Slate click')
                data['reload_started'], stage = time.monotonic(), 'reload'
            elif t > 8:
                raise RuntimeError('The death fixture did not resolve and reopen replay')
            return
        duration = 9. if case in FINISH_CASES or case == 'high_missed' else (7.5 if case == 'precision_zero' else (5.3 if case in ('mid_cancel', 'guard_deplete') else 4.5))
        if t > duration:
            validate()
    except Exception:
        finish(traceback.format_exc())


handle = unreal.register_slate_post_tick_callback(tick)
