"""Read-only saved-asset audit, independent of transient PIE fixture changes."""
import json
from pathlib import Path
import unreal
root='/Game/SamuraiEnemy/Boris'
config=unreal.load_asset(root+'/DA_BorisEnemy')
report={'moves':[]}
for m in config.moves:
    report['moves'].append({'name':m.get_name(),'range':[m.min_range,m.max_range],'cooldown':m.cooldown,
        'damage':m.damage,'moving_upper_body':m.moving_upper_body_attack,'montage':m.montage.get_path_name(),
        'slots':[str(t.get_editor_property('slot_name')) for t in m.montage.get_editor_property('slot_anim_tracks')]})
combo=unreal.load_asset(root+'/DA_Boris_MarchingFlurry')
assert len(config.moves)==7 and combo in list(config.moves)
assert combo.cooldown==10 and combo.min_range==480 and combo.max_range==650
assert combo.moving_upper_body_attack and combo.moving_attack_stand_off==110
assert combo.continue_after_tap_parry and combo.combo_deflection_distance==20 and combo.combo_deflection_lean_degrees==14
assert abs(combo.combo_deflection_seconds-.22)<.00001 and len(combo.tap_continuation_times)==10
assert all(abs(t-.6*(i+1))<.00001 for i,t in enumerate(combo.tap_continuation_times))
assert all(not m.continue_after_tap_parry for m in config.moves if m!=combo)
assert str(combo.combo_deflection_montage.get_editor_property('slot_anim_tracks')[0].get_editor_property('slot_name'))=='ComboDeflection'
events=unreal.AnimationLibrary.get_animation_notify_events(combo.montage)
groups=set();parries=0
for e in events:
    n=e.notify_state_class
    if isinstance(n,unreal.SamuraiEnemyHitWindow):groups.add(str(n.hit_group))
    if isinstance(n,unreal.SamuraiEnemyPrecisionParryWindow):parries+=1
assert len(groups)==parries==10
seq=unreal.load_asset(root+'/RootMotion/AS_Boris_MarchingFlurry')
assert not seq.get_editor_property('enable_root_motion')
assert abs(float(seq.sequence_length)-6.2)<.001
slam=unreal.load_asset(root+'/DA_Boris_LeapSlam');pounce=unreal.load_asset(root+'/DA_Boris_Pounce')
assert str(slam.ground_impact_socket)=='hand_r' and slam.ground_impact_damage_radius==280
assert abs(slam.knockdown_air_braking_scale-.22)<.00001
assert pounce.min_range==650 and pounce.max_range==850 and 650<pounce.root_motion_end_forward<653
combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
assert abs(combat.guard_minimum_action_seconds-.12)<.00001
assert abs(combat.defense_recovery_cancel_seconds-.045)<.00001
report.update(status='passed',combo_groups=sorted(groups),precision_windows=parries,
              guard_protection=combat.guard_minimum_action_seconds,precision_recovery=combat.defense_recovery_cancel_seconds,
              slam_air_braking=slam.knockdown_air_braking_scale,combo_deflection_seconds=combo.combo_deflection_seconds,
              combo_deflection_distance=combo.combo_deflection_distance,combo_deflection_lean_degrees=combo.combo_deflection_lean_degrees)
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy/boris-exchange-asset-audit.json'
out.write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
unreal.log('EXCHANGE_SAVED_ASSET_AUDIT_PASS')
