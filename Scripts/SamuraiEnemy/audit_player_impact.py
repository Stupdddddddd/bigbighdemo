"""Read-only audit after runtime fixtures; no transient fixture values may reach disk."""
import json
from pathlib import Path
import unreal
root='/Game/SamuraiEnemy/Boris'
config=unreal.load_asset(root+'/DA_BorisEnemy');assert len(config.moves)==7
light=unreal.load_asset(root+'/Montages/AM_Player_BorisLightHit')
assert all(m.hit_radius_padding==20 for m in config.moves)
assert str(light.get_editor_property('slot_anim_tracks')[0].get_editor_property('slot_name'))=='FullBody'
assert abs(light.sequence_length-(35./30.)/1.35)<.001
for suffix in ['Probe','DoubleClaw','MarchingFlurry']:
    move=unreal.load_asset(root+'/DA_Boris_'+suffix)
    assert move.player_light_hit_montage==light and move.player_light_hit_recoil_distance==100 and abs(move.player_light_hit_recoil_seconds-.32)<.001
combo=unreal.load_asset(root+'/DA_Boris_MarchingFlurry')
assert combo.cooldown==10 and combo.min_range==480 and combo.max_range==650 and combo.continue_after_tap_parry
assert combo.combo_deflection_distance==20 and abs(combo.combo_deflection_seconds-.22)<.00001
slam=unreal.load_asset(root+'/DA_Boris_LeapSlam')
assert slam.track_aerial_target and abs(slam.aerial_target_lock_time-.95)<.00001
assert abs(slam.aerial_tracking_end-1.15)<.00001 and slam.aerial_tracking_stand_off==160
assert slam.aerial_tracking_max_distance==450 and slam.ground_impact_damage_radius==280 and str(slam.ground_impact_socket)=='hand_r'
assert all(not m.track_aerial_target for m in config.moves if m!=slam)
combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
assert combat.block_recoil_distance==55 and abs(combat.block_recoil_duration-.18)<.00001
assert abs(combat.guard_minimum_action_seconds-.12)<.00001 and abs(combat.defense_recovery_cancel_seconds-.045)<.00001
report=dict(status='passed',moves=7,light_montage=light.get_path_name(),light_duration=light.sequence_length,
    slam_tracking_start=slam.aerial_tracking_start,slam_lock=slam.aerial_target_lock_time,slam_tracking_end=slam.aerial_tracking_end,
    stand_off=slam.aerial_tracking_stand_off,block_recoil_cm=combat.block_recoil_distance,block_recoil_seconds=combat.block_recoil_duration)
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy/player-impact-asset-audit.json'
out.write_text(json.dumps(report,indent=2),encoding='utf-8')
unreal.log('PLAYER_IMPACT_SAVED_ASSET_AUDIT_PASS')
