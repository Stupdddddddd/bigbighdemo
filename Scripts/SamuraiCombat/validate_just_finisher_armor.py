"""Three real-contact armor cases layered on the existing launch fixture.

The shared fixture earns Light4 using real mapped Just inputs. This file changes
only enemy attack timing, adds receiver diagnostics and replaces case assertions.
The post-finisher control repositions Boris between completed actions, then uses
another native Probe trace. Lethal damage is a restored, in-memory move override.
"""
import json
import time
import traceback
from pathlib import Path
import unreal

flags = unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraijustarmorvalidate' in flags
base_path = Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir())) / 'Scripts/SamuraiCombat/validate_just_finisher_launch.py'
base = {'__file__': str(base_path), '__name__': 'just_finisher_launch_fixture'}
exec(compile(base_path.read_text(encoding='utf-8-sig'), str(base_path), 'exec'), base)
unreal.unregister_slate_post_tick_callback(base['handle'])
base['handle'] = None
base['CASES'] = next((s.split('=', 1)[1].split('+') for s in flags if s.startswith('-armorcases=')),
                     ['armor_windup_probe', 'armor_recovery_slam', 'armor_lethal_probe'])
assert all(c in ('armor_windup_probe', 'armor_recovery_slam', 'armor_lethal_probe') for c in base['CASES'])
base['RESULT'] = base['OUT'] / ('just-finisher-armor-' + str(base['FPS']) + '.json')
base['IMAGES'] = base['OUT'] / ('JustFinisherArmor' + str(base['FPS']))
base['IMAGES'].mkdir(parents=True, exist_ok=True)
base['report']['method'] = 'Existing real-input Just chain plus real enemy attacks during paid Light4; no forged damage or armor callbacks'
probe, slam = base['probe'], unreal.load_asset('/Game/SamuraiEnemy/Boris/DA_Boris_LeapSlam')
probe_damage = float(probe.damage)
base_restore, base_snapshot, base_tick = base['restore_assets'], base['snapshot'], base['tick']


def restore_assets():
    probe.set_editor_property('damage', probe_damage)
    base_restore()


def snapshot():
    row = base_snapshot()
    feedback = base['player'].incoming_hit_feedback
    row.update(incoming_armor=int(feedback.hyper_armor_contact_count),
               incoming_light=int(feedback.light_hit_reaction_count),
               incoming_recoil=int(feedback.light_hit_recoil_count),
               incoming_strong=int(feedback.strong_hit_reaction_count),
               incoming_knockdown=int(feedback.knockdown_count),
               incoming_state=base['en'](feedback.knockdown_state),
               enemy_contacts=int(base['enemy'].attacks.contact_count),
               enemy_source=float(base['enemy'].attacks.get_source_time()),
               player_dead=bool(base['player'].playing_death))
    return row


def validate():
    data, case = base['data'], base['case']
    check, combat, just, energy = base['check'], base['combat'], base['just'], base['energy']
    rows, incoming = data['rows'], data.get('incoming', [])
    fourth = [r for r in rows if r['action'] == 'LIGHT4']
    check(data.get('armor_attack_started', False), 'Boris begins the authored incoming attack after the earned fourth strike starts')
    check(just.just_success_count == 3 and just.finisher_activation_count == energy.finisher_spend_count == 1,
          'The fourth action is genuinely earned and paid once')
    check(fourth and all(r['energy'] == 0. and r['finisher_armor'] and not r['armor'] for r in fourth if r['player_health'] > 0.),
          'Every living fourth-strike frame owns independent armor while the real empty bar gives no high-energy armor')
    check(not combat.is_just_finisher_hyper_armor_active() and not base['pause'].hit_pause_active,
          'Finisher armor and attack pause are absent after the action or death')
    check(base['en'](just.get_queued_action()) == 'NONE', 'No earned action remains queued after resolution')
    check(bool(incoming), 'A native enemy trace actually removes player health')
    if case == 'armor_lethal_probe':
        check(base['hp']() == 0. and base['player'].playing_death, 'Independent finisher armor never prevents lethal damage or the death animation')
        check(incoming and incoming[0]['before']['action'] == 'LIGHT4' and incoming[0]['before']['finisher_armor'],
              'The real lethal Probe arrives during the paid armored action')
        check(incoming and not incoming[0]['after']['finisher_armor'] and incoming[0]['after']['player_dead'],
              'Actual death immediately removes independent armor')
        return
    first = incoming[0] if incoming else None
    expected_damage = float(slam.damage) if case == 'armor_recovery_slam' else probe_damage
    required_phase = 'RECOVERY' if case == 'armor_recovery_slam' else 'WINDUP'
    check(first and abs(first['lost'] - expected_damage) < .01,
          'The empty-energy finisher still takes the full ordinary incoming damage', expected=expected_damage,
          actual=None if first is None else first['lost'])
    check(first and first['before']['action'] == first['after']['action'] == 'LIGHT4'
          and first['before']['serial'] == first['after']['serial'] and first['before']['phase'] == required_phase,
          'Actual contact preserves the fourth-strike action and serial in the intended phase',
          required_phase=required_phase, observed=None if first is None else first['before']['phase'])
    check(first and first['after']['incoming_armor'] == first['before']['incoming_armor'] + 1
          and all(first['after'][field] == first['before'][field]
                  for field in ('incoming_light', 'incoming_recoil', 'incoming_strong', 'incoming_knockdown')),
          'Real finisher damage causes no hit animation, recoil or knockdown, including the slam exception')
    check({'WINDUP', 'ACTIVE', 'RECOVERY'}.issubset({r['phase'] for r in fourth}),
          'The same armored fourth action progresses through startup, damage and recovery')
    check(data.get('control_attack_started', False) and len(incoming) == 2,
          'A second real Probe tests normal response after the fourth action has completely ended')
    if len(incoming) >= 2:
        control = incoming[1]
        check(not control['before']['finisher_armor'] and not control['before']['armor']
              and control['after']['incoming_light'] == control['before']['incoming_light'] + 1
              and abs(control['lost'] - probe_damage) < .01,
              'The completed finisher leaves no armor: the next normal hit deals damage and plays its hit reaction')
    check(any(r['incoming_recoil'] > 0 for r in rows), 'The post-finisher control also restores actual physical recoil')


def tick(delta):
    try:
        previous_case = base['case']
        previous_rows = len(base['data'].get('rows', []))
        base_tick(delta)
        if base['handle'] is None or base['stage'] != 'play':
            return
        data, case = base['data'], base['case']
        if case != previous_case or len(data['rows']) <= previous_rows:
            return
        row = data['rows'][-1]
        prior = data['rows'][-2] if len(data['rows']) > 1 else data['baseline']
        if row['player_health'] < prior['player_health'] - .001:
            data.setdefault('incoming', []).append(dict(lost=prior['player_health'] - row['player_health'], before=prior, after=dict(row)))
            base['capture']('Incoming_' + str(len(data['incoming'])))
        if row['action'] == 'LIGHT4' and not data.get('armor_attack_attempted'):
            data['armor_attack_attempted'] = True
            move = slam if case == 'armor_recovery_slam' else probe
            if case == 'armor_lethal_probe':
                probe.set_editor_property('damage', 200.)
            data['armor_attack_started'] = bool(base['enemy'].try_start_move(move, base['player']))
            data['attack_start'] = dict(t=row['t'], player_source=row['source'], player_phase=row['phase'], move=move.get_path_name())
        if (case != 'armor_lethal_probe' and data.get('incoming') and row['action'] != 'LIGHT4'
                and row['finisher_count'] == 1 and not row['busy'] and not row['launch']
                and not base['enemy'].attacks.is_attacking() and not data.get('control_attack_started')):
            # A separate control encounter after both actions ended. This never
            # relocates an actor during the finisher or an incoming contact.
            p = base['player'].get_actor_location()
            forward = base['player'].get_actor_forward_vector()
            e = base['enemy'].get_actor_location()
            dest = unreal.Vector(p.x + forward.x * 160., p.y + forward.y * 160., e.z)
            base['enemy'].set_actor_location(dest, False, True)
            base['enemy'].set_actor_rotation(unreal.Rotator(yaw=base['player'].get_actor_rotation().yaw + 180.), True)
            data['control_setup'] = dict(t=row['t'], reason='New control encounter after both actions ended', enemy=base['xyz'](dest))
            data['control_attack_started'] = bool(base['enemy'].try_start_move(probe, base['player']))
    except Exception:
        base['finish'](traceback.format_exc())


base['restore_assets'] = restore_assets
base['snapshot'] = snapshot
base['validate'] = validate
base['handle'] = unreal.register_slate_post_tick_callback(tick)
