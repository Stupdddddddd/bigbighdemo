"""Owned, versioned assets only. Run with -SamuraiApplyEnemyAssets -SamuraiApplyPlayerImpact."""
import datetime,json,shutil,traceback
from pathlib import Path
import unreal
flags=unreal.SystemLibrary.get_command_line().lower().split()
assert '-samuraiapplyenemyassets' in flags and '-samuraiapplyplayerimpact' in flags
root='/Game/SamuraiEnemy/Boris';tag='SamuraiPlayerImpact';version='light_cancel_track_guard_v2'
out=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_saved_dir()))/'CodexEnemy'
content=Path(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_content_dir()))
backup=out/'PlayerImpactBackups'/datetime.datetime.now().strftime('%Y%m%d-%H%M%S')
report={'status':'starting','backups':[],'changed':[]}
def save(a):
    unreal.EditorAssetLibrary.set_metadata_tag(a,tag,version)
    assert unreal.EditorAssetLibrary.save_loaded_asset(a,False)
    report['changed'].append(a.get_path_name())
def change(a,props):
    if unreal.EditorAssetLibrary.get_metadata_tag(a,tag)==version:return
    src=content/(a.get_path_name().split('.')[0].removeprefix('/Game/')+'.uasset')
    if src.exists():
        dst=backup/src.relative_to(content);dst.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(src,dst);report['backups'].append(str(dst))
    for k,v in props.items():a.set_editor_property(k,v)
    save(a)
try:
    path=root+'/Montages/AM_Player_BorisLightHit'
    if unreal.EditorAssetLibrary.does_asset_exist(path):light=unreal.load_asset(path)
    else:
        clip=unreal.load_asset('/Game/GhostSamurai_Bundle/GhostSamurai/Katana/Apose/Hit/Inplace/GhostSamurai_APose_Large_Hit_Inplace')
        factory=unreal.AnimMontageFactory();factory.source_animation=clip;factory.target_skeleton=clip.get_editor_property('skeleton')
        light=unreal.AssetToolsHelpers.get_asset_tools().create_asset('AM_Player_BorisLightHit',root+'/Montages',unreal.AnimMontage,factory)
        assert unreal.SamuraiEnemyAssetLibrary.configure_player_light_hit(light,clip);save(light)
    for name in ['Probe','DoubleClaw','MarchingFlurry']:
        change(unreal.load_asset(root+'/DA_Boris_'+name),{'player_light_hit_montage':light})
    slam=unreal.load_asset(root+'/DA_Boris_LeapSlam')
    change(slam,{'track_aerial_target':True,'aerial_tracking_start':.15,'aerial_target_lock_time':.95,
                 'aerial_tracking_end':1.15,'aerial_tracking_max_speed':500.,'aerial_tracking_stand_off':160.,
                 'aerial_tracking_max_distance':450.,'tracking_end_time':.95})
    combat=unreal.load_asset('/Game/SamuraiCombat/DA_SamuraiCombatConfig')
    change(combat,{'block_recoil_distance':55.,'block_recoil_duration':.18})
    assert slam.aerial_tracking_end<slam.root_motion_land_time
    report.update(status='complete',slam_land_time=slam.root_motion_land_time,light_clip_length=light.sequence_length,
                  recoil_cm=combat.block_recoil_distance,recoil_seconds=combat.block_recoil_duration)
except Exception:
    report.update(status='failed',error=traceback.format_exc());raise
finally:
    (out/'player-impact-tuning.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
