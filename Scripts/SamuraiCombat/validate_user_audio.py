"""Sound-enabled PIE verification of the three user combat recordings.

Each case uses a fresh PIE world, actual input mappings, authored montages,
weapon traces and receiver-side contact resolution. Setup only positions actors
and disables autonomous AI/results; no audio playback or damage is synthesized.
"""
import json
import time
import traceback
from pathlib import Path
import unreal

FLAGS = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiuseraudiovalidate' in FLAGS
assert '-nosound' not in FLAGS, 'This fixture requires a real audio device.'
CASES = next((v.split('=', 1)[1].split('+') for v in FLAGS if v.startswith('-audiocases=')),
             ['light_combo', 'whiff', 'early_cancel', 'block', 'precision', 'skill', 'tap', 'shift_dodge', 'ctrl_toggle'])
SOURCE_FREE_CASES = ('early_cancel', 'shift_dodge', 'ctrl_toggle')
OUT = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir())) / 'CodexEnemy'
OUT.mkdir(exist_ok=True)
RESULT = OUT / 'user-audio-validation.json'
CAPTURES = OUT / 'AudioCaptures'
CAPTURES.mkdir(exist_ok=True)
ROOT = '/Game/SamuraiCombat/Feedback/Audio/User/'
EXPECTED = ['SW_GuardMetal', 'SW_LightSwing', 'SW_SwordCut']
A, P = unreal.SamuraiActionId, unreal.SamuraiActionPhase
level = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
editor = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem)
report = {'status': 'starting', 'method': 'Sound-enabled PIE / mapped input / actual contacts',
          'assets': [], 'cases': [], 'checks': [], 'audio_captures': []}
stage, index, case = 'begin', 0, ''
data, keys, releases = {}, {}, {}
world = pc = player = enemy = combat = audio = move = None
started, last = time.monotonic(), -1.
handle = None


def name(value):
    return str(value).split('.')[-1].split(':')[0].strip('<>').upper().replace('_', '')


def hp(actor):
    if isinstance(actor, unreal.SamuraiEnemyCharacter):
        return actor.get_health()
    return actor.combat_attributes.get_editor_property('health').get_editor_property('current_value')


def counts():
    return {'swing': int(audio.swing_play_count), 'block': int(audio.block_play_count),
            'precision': int(audio.precision_play_count), 'hit': int(audio.hit_play_count),
            'tap': int(audio.tap_play_count)}


def check(condition, label, **details):
    report['checks'].append(dict(case=case, passed=bool(condition), label=label, **details))


def key(key_name, down):
    if keys.get(key_name, False) == down:
        return
    keys[key_name] = down
    unreal.SystemLibrary.execute_console_command(world, 'Input.' + ('+' if down else '-') + 'key ' + key_name, pc)


def press(key_name, now):
    key(key_name, True)
    releases[key_name] = now + .10


def save():
    RESULT.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding='utf-8')


def stop_recording():
    if not data.get('recording'):
        return
    unreal.AudioMixerLibrary.stop_recording_output(
        world, unreal.AudioRecordingExportType.WAV_FILE, 'user_audio_' + case, str(CAPTURES))
    data['recording'] = False
    data['recording_stopped_real'] = time.monotonic()


def finish(error=None):
    global handle
    if handle is not None:
        unreal.unregister_slate_post_tick_callback(handle)
        handle = None
    if data.get('recording'):
        try:
            stop_recording()
        except Exception:
            report['recording_stop_error'] = traceback.format_exc()
    report['error'] = error
    report['failures'] = sum(not row['passed'] for row in report['checks'])
    report['status'] = 'failed' if error or report['failures'] else 'passed'
    if error:
        unreal.log_error(error)
    save()
    level.editor_request_end_play()
    unreal.SystemLibrary.quit_editor()


def end_case():
    global stage
    stop_recording()
    for key_name in list(keys):
        key(key_name, False)
    data['final_counts'] = counts()
    data['final_player_health'] = hp(player)
    data['final_enemy_health'] = hp(enemy)
    stage = 'flush_audio'


def finish_case():
    global index, stage
    capture = Path(data['audio_capture'])
    written = capture.is_file() and capture.stat().st_size > 44
    no_sources_expected = case in SOURCE_FREE_CASES and all(v == 0 for v in counts().values()) \
        and player.incoming_hit_feedback.sound_request_count == 0 \
        and all(row['voices'] == 0 and not row['incoming_audio_playing'] for row in data['rows'])
    if case in SOURCE_FREE_CASES:
        # With no active sources the mixer can return an empty recording buffer
        # rather than synthesize a silent WAV. This is correct only in this case.
        check(no_sources_expected, 'This input-only case has no new or incoming audio sources to export')
    else:
        check(written, 'AudioMixer exports the actual rendered master output', path=str(capture))
    report['audio_captures'].append({'case': case, 'path': str(capture),
                                     'bytes': capture.stat().st_size if capture.is_file() else 0,
                                     'status': 'exported' if written else (
                                         'not_exported_no_sources_expected' if no_sources_expected else 'missing')})
    report['cases'].append(data)
    save()
    level.editor_request_end_play()
    index += 1
    stage = 'wait_stop'


def validate():
    c, rows, events = counts(), data['rows'], data['events']
    actions = {row['action'] for row in rows}
    check(bool(audio.assets_ready), 'All three configured SoundWave assets are loaded')
    check(audio.get_playing_voice_count() == 0, 'New one-shot voices finish instead of looping')
    check(all(row['voices'] <= 12 for row in rows), 'Voice count remains bounded during combat')
    if case not in SOURCE_FREE_CASES:
        check(any(row['voices'] > 0 for row in rows), 'Real audio components report active playback')
    if case != 'tap':
        check(c['tap'] == 0, 'Other actions do not play the RMB tap success cue')
    if case == 'light_combo':
        check({'LIGHT1', 'LIGHT2', 'LIGHT3'}.issubset(actions), 'Mapped LMB presses execute all three ordinary attacks')
        check(c['swing'] == 3, 'Each ordinary strike plays one swing recording', actual=c['swing'])
        check(c['hit'] == combat.damage_application_count and c['hit'] >= 3,
              'Real combo contacts each play one cut recording', hits=c['hit'], damage_events=combat.damage_application_count)
        check(hp(enemy) < 1500, 'Combo recording is earned by positive enemy health damage')
        check(c['block'] == c['precision'] == 0, 'Normal attacks do not play guard metal')
    elif case == 'whiff':
        check(c == {'swing': 1, 'block': 0, 'precision': 0, 'hit': 0, 'tap': 0}, 'A missed attack plays only its swing')
        check(any(e['asset'] == 'SW_LightSwing' for e in events), 'Whiff uses the supplied air-swing recording')
        check(hp(enemy) == 1500 and combat.damage_application_count == 0, 'Whiff has no confirmed contact')
    elif case == 'early_cancel':
        check('LIGHT1' in actions and 'DODGE' in actions, 'Mapped dodge cancels a real light-attack windup')
        check(all(v == 0 for v in c.values()), 'Cancelling before the strike does not play a phantom swing or cut')
        check(player.incoming_hit_feedback.sound_request_count == 0,
              'Cancelled windup does not request an incoming-contact sound')
    elif case == 'block':
        check(combat.block_hit_count == 1 and combat.tap_parry_count == combat.precision_defense_count == 0,
              'Early held RMB produces an ordinary confirmed block')
        check(c == {'swing': 0, 'block': 1, 'precision': 0, 'hit': 0, 'tap': 0}, 'One block plays exactly one new metal cue')
        check(any(e['asset'] == 'SW_GuardMetal' for e in events), 'Block uses the supplied metal recording')
        check(any(abs(e['volume'] - float(audio.guard_volume)) < .001 for e in events),
              'Ordinary block uses its configured guard volume', configured=float(audio.guard_volume))
        check(hp(player) == 100, 'The tested contact is blocked rather than a damage sound')
    elif case == 'precision':
        check(combat.precision_defense_count == 1 and combat.counter_skill_count == 1,
              'Contact-timed LMB produces precision defense and its Counter')
        check(c['precision'] == 1 and c['block'] == c['swing'] == 0,
              'Precision success plays one metal cue without a duplicate block cue')
        check(any(e['counts']['precision'] == 1 and e['asset'] == 'SW_GuardMetal' for e in events),
              'Precision success uses the supplied metal recording')
        check(c['hit'] > 0 and c['hit'] == combat.damage_application_count and hp(enemy) < 1500,
              'Counter real contacts use the supplied cut recording')
        check(player.combat_feedback.impact_sound_count == 0,
              'Counter contact does not layer the obsolete metallic impact sound')
        check(hp(player) == 100 and combat.tap_parry_count == 0, 'Precision case does not accidentally use RMB tap')
    elif case == 'skill':
        check('SKILL' in actions and hp(enemy) < 1500, 'Mapped F performs a real damaging skill')
        check(c['swing'] == c['block'] == c['precision'] == 0 and c['hit'] > 0,
              'Skill contact uses cut audio without an ordinary-attack swing')
        check(c['hit'] == combat.damage_application_count, 'Skill contact sound is not repeated by trace samples')
        check(any(e['asset'] == 'SW_SwordCut' for e in events), 'Skill uses the supplied instant-cut recording')
    elif case == 'tap':
        check(combat.tap_parry_count == 1 and hp(player) == 100, 'Contact-timed RMB performs its existing tap parry')
        check(player.incoming_hit_feedback.tap_feedback_count == 1 and player.incoming_hit_feedback.sound_request_count == 1,
              'Existing RMB tap feedback still requests its one owned cue')
        check(c == {'swing': 0, 'block': 0, 'precision': 0, 'hit': 0, 'tap': 1},
              'RMB tap plays exactly one dedicated metal cue without Block or LMB precision duplicates')
        tap_events = [e for e in events if e['counts']['tap'] == 1]
        check(len(tap_events) == 1 and tap_events[0]['asset'] == 'SW_GuardMetal' and tap_events[0]['cue'] == 'Tap',
              'RMB success uses the same supplied metal recording with its Tap cue')
        check(float(audio.tap_volume) > float(audio.guard_volume) and
              any(abs(e['volume'] - 1.) < .001 and abs(e['volume'] - float(audio.tap_volume)) < .001 for e in tap_events),
              'RMB success is slightly louder than ordinary block', tap_volume=float(audio.tap_volume), guard_volume=float(audio.guard_volume))
    elif case == 'shift_dodge':
        held = [row for row in rows if row['t'] < 1.3]
        first = {row['serial'] for row in held if row['action'] == 'DODGE'}
        second = {row['serial'] for row in rows if row['t'] > 1.5 and row['action'] == 'DODGE'}
        check(len(first) == 1, 'Holding mapped LeftShift beyond one dodge starts exactly one dodge', serials=sorted(first))
        check(any(row['t'] > 1.05 and row['action'] != 'DODGE' for row in held),
              'Held LeftShift does not repeatedly restart the finished dodge')
        check(len(second) == 1 and first.isdisjoint(second),
              'Releasing then pressing LeftShift starts a second fresh dodge', serials=sorted(second))
        check(all(not row['sprint_held'] for row in rows), 'LeftShift no longer engages sprint')
        check(all(v == 0 for v in c.values()), 'Shift dodges do not trigger combat audio')
    elif case == 'ctrl_toggle':
        running = [row for row in rows if .25 < row['t'] < .9]
        walking = [row for row in rows if row['t'] > 1.25]
        check(running and all(row['sprint_held'] and not row['walk_toggled'] and not row['ctrl_held'] for row in running),
              'First mapped LeftCtrl press keeps running enabled after key release')
        check(running and all(abs(row['max_speed'] - float(player.sprint_speed)) < 1. for row in running),
              'Persistent run retains the configured sprint speed', expected=float(player.sprint_speed))
        check(walking and all(not row['sprint_held'] and row['walk_toggled'] and not row['ctrl_held'] for row in walking),
              'Second mapped LeftCtrl press keeps walking enabled after key release')
        check(walking and all(row['max_speed'] <= float(player.walk_speed) + 1. for row in walking),
              'Walking speed is restored after the second toggle', walk_speed=float(player.walk_speed))
        check('DODGE' not in actions and all(v == 0 for v in c.values()),
              'Ctrl toggles do not accidentally dodge or trigger combat audio')
    else:
        raise RuntimeError('Unknown case: ' + case)
    end_case()


def tick(dt):
    global world, pc, player, enemy, combat, audio, move, stage, index, case, data, keys, releases, last
    try:
        if time.monotonic() - started > 260:
            raise RuntimeError('User audio fixture timeout: ' + case + ' / ' + stage)
        if stage == 'flush_audio':
            # AudioMixer's WAV writer completes asynchronously. Keep this PIE
            # audio device alive briefly, and wait longer if the file is pending.
            elapsed = time.monotonic() - data['recording_stopped_real']
            capture = Path(data['audio_capture'])
            if elapsed >= .25 and ((capture.is_file() and capture.stat().st_size > 44) or elapsed >= 3.):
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
            data = {'case': case, 'rows': [], 'events': [], 'queued_next': []}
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
            unreal.GameplayStatics.get_game_mode(world).set_editor_property('enable_battle_results', False)
            # EditorEngine resets FApp volume to zero every unfocused editor
            # tick, independently of UnfocusedVolumeMultiplier. This existing
            # process-only CVar keeps offscreen mixer recordings audible while
            # preserving actual sound volume, attenuation and effects.
            unreal.SystemLibrary.execute_console_command(world, 'au.DisableAppVolume 1', pc)
            data['offscreen_app_volume_bypass'] = True
            data['offscreen_audio_reason'] = 'Process-only au.DisableAppVolume bypasses EditorEngine focus muting; sound gains and attenuation remain active.'
            combat, audio = player.combat, player.combat_audio
            move = unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_Probe')
            e, p = enemy.get_actor_location(), player.get_actor_location()
            distance = 120 if case == 'precision' else (112 if case == 'light_combo' else 160)
            if case == 'whiff' or case in SOURCE_FREE_CASES:
                distance = 1000
            player.set_actor_location(unreal.Vector(e.x - distance, e.y, p.z), False, True)
            player.set_actor_rotation(unreal.Rotator(yaw=0), True)
            enemy.set_actor_rotation(unreal.Rotator(yaw=180), True)
            pc.set_control_rotation(unreal.Rotator(pitch=-8, yaw=0))
            if case in ('block', 'precision'):
                key('RightMouseButton', True)
            data['setup'] = unreal.GameplayStatics.get_time_seconds(world)
            data['previous_counts'] = counts()
            check(all(v == 0 for v in counts().values()), 'Fresh PIE begins with zero new audio events')
            last, stage = -1., 'settle'
            return
        now = unreal.GameplayStatics.get_time_seconds(world)
        if now <= last:
            return
        step, last = now - last if last >= 0 else 0, now
        if stage == 'settle':
            data['stable'] = data.get('stable', 0) + 1 if 0 < step < .08 else 0
            if now - data['setup'] < .8 or data['stable'] < 20:
                return
            capture = CAPTURES / ('user_audio_' + case + '.wav')
            if capture.is_file():
                capture.unlink()
            data['audio_capture'] = str(capture)
            unreal.AudioMixerLibrary.start_recording_output(world, 10.)
            data['recording'] = True
            if case in ('light_combo', 'whiff', 'early_cancel'):
                press('LeftMouseButton', now)
            elif case == 'skill':
                press('F', now)
            elif case == 'shift_dodge':
                key('LeftShift', True)
            elif case == 'ctrl_toggle':
                press('LeftControl', now)
            else:
                check(enemy.try_start_move(move, player), 'Starts an authored Boris attack for a real contact')
            data['start'], stage = now, 'play'
            return
        t = now - data['start']
        for key_name, expires in list(releases.items()):
            if now >= expires:
                key(key_name, False)
                del releases[key_name]
        attack = enemy.attacks
        if case in ('precision', 'tap') and attack.last_contact_detected_at >= data['start'] and not data.get('defense_pressed'):
            data['defense_pressed'] = now
            press('LeftMouseButton' if case == 'precision' else 'RightMouseButton', now)
            check(now - attack.last_contact_detected_at <= .04, 'Mapped defense is submitted on observed physical contact')
        action, phase = combat.current_action, combat.current_phase
        if case == 'shift_dodge':
            if t >= 1.3 and not data.get('shift_released'):
                key('LeftShift', False)
                data['shift_released'] = now
            if t >= 1.5 and not data.get('shift_repressed'):
                press('LeftShift', now)
                data['shift_repressed'] = now
        if case == 'ctrl_toggle' and t >= 1.0 and not data.get('ctrl_repressed'):
            press('LeftControl', now)
            data['ctrl_repressed'] = now
        if case == 'light_combo' and phase == P.RECOVERY and action in (A.LIGHT1, A.LIGHT2):
            action_name = name(action)
            if action_name not in data['queued_next'] and not keys.get('LeftMouseButton', False):
                data['queued_next'].append(action_name)
                press('LeftMouseButton', now)
        if case == 'early_cancel' and t >= .045 and action == A.LIGHT1 and phase == P.WINDUP and not data.get('cancel_pressed'):
            data['cancel_pressed'] = now
            press('LeftAlt', now)
        c = counts()
        row = {'t': t, 'action': name(action), 'phase': name(phase), 'counts': c,
               'voices': int(audio.get_playing_voice_count()), 'asset': str(audio.last_played_asset),
               'cue': str(audio.last_played_cue), 'damage_events': combat.damage_application_count,
               'volume': float(audio.last_played_volume), 'serial': int(combat.action_serial),
               'sprint_held': bool(player.sprint_held), 'walk_toggled': bool(player.walk_toggled),
               'ctrl_held': bool(keys.get('LeftControl', False)), 'max_speed': float(player.get_desired_max_speed()),
               'incoming_audio_playing': bool(player.incoming_hit_feedback.audio_playing),
               'player_health': hp(player), 'enemy_health': hp(enemy)}
        data['rows'].append(row)
        if c != data['previous_counts']:
            data['events'].append(row)
            data['previous_counts'] = c
        duration = 6.5 if case == 'precision' else (5.0 if case == 'light_combo' else 3.2)
        if t > duration:
            validate()
    except Exception:
        finish(traceback.format_exc())


try:
    for asset_name in EXPECTED:
        asset = unreal.load_asset(ROOT + asset_name)
        assert isinstance(asset, unreal.SoundWave), 'Missing SoundWave: ' + asset_name
        duration = float(asset.get_editor_property('duration'))
        assert duration > .1 and not asset.get_editor_property('looping'), 'Invalid one-shot: ' + asset_name
        report['assets'].append({'path': asset.get_path_name(), 'duration_seconds': duration,
                                 'channels': asset.get_editor_property('num_channels')})
    handle = unreal.register_slate_post_tick_callback(tick)
except Exception:
    finish(traceback.format_exc())
